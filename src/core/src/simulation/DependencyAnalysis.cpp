#include "DependencyAnalysis.h"

#include <core/formula/Function.h>

#include <algorithm>

namespace qds::core {
namespace {

enum class ReadPhase {
    Initialization,
    Evaluation,
    Rate,
    Commit
};

std::size_t boundStateIndex(const BoundCallNode &call)
{
    if (call.stateKind() == FunctionStateKind::ConveyorState)
        return static_cast<const ConveyorStateNode &>(call).state();
    return static_cast<const DelayNode &>(call).state();
}

SimulationDependencyMap &dependenciesFor(SimulationDependencyAnalysis &analysis, ReadPhase phase)
{
    switch (phase) {
    case ReadPhase::Initialization:
        return analysis.initialization;
    case ReadPhase::Evaluation:
        return analysis.evaluation;
    case ReadPhase::Rate:
        return analysis.rate;
    case ReadPhase::Commit:
        return analysis.commit;
    }
    return analysis.evaluation;
}

class DependencyCollector
{
public:
    DependencyCollector(const SimulationBindingView &binding, SimulationDependencyAnalysis &analysis, EntityId owner)
        : m_binding(binding)
        , m_analysis(analysis)
        , m_owner(owner)
    {
    }

    void collect(const FormulaNode *node, ReadPhase phase)
    {
        if (!node)
            return;
        switch (node->kind()) {
        case FormulaNodeKind::Reference:
            collectReference(*static_cast<const ReferenceNode *>(node), phase);
            return;
        case FormulaNodeKind::Call:
            collectCall(*static_cast<const CallNode *>(node), phase);
            return;
        case FormulaNodeKind::Unary:
            collect(static_cast<const UnaryNode *>(node)->operand(), phase);
            return;
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            collect(binary->left(), phase);
            collect(binary->right(), phase);
            return;
        }
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            collect(conditional->condition(), phase);
            collect(conditional->thenExpression(), phase);
            collect(conditional->elseExpression(), phase);
            return;
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            collect(subscript->target(), phase);
            for (std::size_t index = 0; index < subscript->indexCount(); ++index)
                collect(subscript->index(index), phase);
            return;
        }
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            collect(range->begin(), phase);
            collect(range->end(), phase);
            return;
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            for (std::size_t index = 0; index < literal->valueCount(); ++index)
                collect(literal->value(index), phase);
            return;
        }
        case FormulaNodeKind::Number:
        case FormulaNodeKind::StringLiteral:
        case FormulaNodeKind::Wildcard:
        case FormulaNodeKind::DimensionPosition:
            return;
        }
    }

private:
    void collectReference(const ReferenceNode &reference, ReadPhase phase)
    {
        if (reference.targetKind() == ReferenceTargetKind::DataVariable) {
            const auto &bound = static_cast<const BoundReferenceNode &>(reference);
            m_analysis.exogenous[m_owner].insert(bound.entityId());
            return;
        }
        if (reference.targetKind() != ReferenceTargetKind::ModelVariable)
            return;
        const auto &bound = static_cast<const BoundReferenceNode &>(reference);
        EntityId dependency = bound.entityId();
        if (m_binding.outputProducers)
            dependency = m_binding.outputProducers->value(dependency, dependency);
        dependenciesFor(m_analysis, phase)[m_owner].insert(dependency);
        if (phase == ReadPhase::Rate && m_samplingDependencies)
            m_samplingDependencies->insert(dependency);
        if (phase == ReadPhase::Initialization && m_delayInitializationDependencies)
            m_delayInitializationDependencies->insert(dependency);
    }

    void collectCall(const CallNode &call, ReadPhase phase)
    {
        if (call.targetKind() == CallTargetKind::DataQuery) {
            const EntityId data = static_cast<const DataQueryNode &>(call).data();
            if (data)
                m_analysis.exogenous[m_owner].insert(data);
        }
        const FunctionSignature *signature = findFunctionSignature(call.nameKey());
        const BoundCallNode *delay = signature && signature->dependency.requiresSplitScheduling
            && call.targetKind() == CallTargetKind::Builtin ? static_cast<const BoundCallNode *>(&call) : nullptr;
        if (delay && phase == ReadPhase::Initialization)
            m_initializedDelays.insert(delay);
        const bool registerTask = delay && phase != ReadPhase::Initialization && !m_registeredDelays.contains(delay);
        QSet<EntityId> *previousSamplingDependencies = m_samplingDependencies;
        QSet<EntityId> *previousDelayInitializationDependencies = m_delayInitializationDependencies;
        DelaySamplingAnalysis task;
        if (registerTask) {
            m_registeredDelays.insert(delay);
            task.owner = m_owner;
            task.call = delay;
            task.state = boundStateIndex(*delay);
            m_samplingDependencies = &task.dependencies;
            m_delayInitializationDependencies = &task.initializationDependencies;
            if (call.argumentCount() > 1)
                collect(call.argument(1), ReadPhase::Initialization);
        }
        for (std::size_t position = 0; position < call.argumentCount(); ++position) {
            FunctionArgumentDependency dependency;
            if (signature && signature->dependency.arguments)
                dependency = signature->dependency.arguments[position];
            switch (dependency.phase) {
            case FunctionArgumentPhase::Caller:
                collect(call.argument(position), phase);
                break;
            case FunctionArgumentPhase::Initialization:
                collect(call.argument(position), ReadPhase::Initialization);
                break;
            case FunctionArgumentPhase::Rate:
                collect(call.argument(position), ReadPhase::Rate);
                break;
            case FunctionArgumentPhase::Commit:
                collect(call.argument(position), ReadPhase::Commit);
                break;
            case FunctionArgumentPhase::RuntimeCaller:
                if (phase != ReadPhase::Initialization)
                    collect(call.argument(position), phase);
                break;
            }
            if (dependency.alsoRate && phase != ReadPhase::Initialization)
                collect(call.argument(position), ReadPhase::Rate);
            if (dependency.initializationFallback && phase != ReadPhase::Initialization && call.argumentCount() < 3)
                collect(call.argument(position), ReadPhase::Initialization);
        }
        m_samplingDependencies = previousSamplingDependencies;
        m_delayInitializationDependencies = previousDelayInitializationDependencies;
        if (registerTask) {
            if (!m_initializedDelays.contains(delay))
                m_analysis.delayInitialization.push_back(task);
            m_analysis.delaySampling.push_back(std::move(task));
        }
    }

    const SimulationBindingView &m_binding;
    SimulationDependencyAnalysis &m_analysis;
    EntityId m_owner = 0;
    QSet<const BoundCallNode *> m_registeredDelays;
    QSet<const BoundCallNode *> m_initializedDelays;
    QSet<EntityId> *m_samplingDependencies = nullptr;
    QSet<EntityId> *m_delayInitializationDependencies = nullptr;
};

} // namespace

SimulationDependencyAnalysis analyzeSimulationDependencies(const SimulationBindingView &binding)
{
    SimulationDependencyAnalysis analysis;
    if (!binding.formulas)
        return analysis;
    for (const auto &entry : *binding.formulas) {
        const EntityId owner = entry.first;
        DependencyCollector collector(binding, analysis, owner);
        const CompiledFormula &formula = entry.second.formula;
        collector.collect(formula.root(), ReadPhase::Initialization);
        collector.collect(formula.root(), ReadPhase::Evaluation);
        for (const CompiledArrayElementFormula &element : entry.second.elements) {
            collector.collect(element.formula.root(), ReadPhase::Initialization);
            collector.collect(element.formula.root(), ReadPhase::Evaluation);
        }
    }
    analysis.scheduling = analysis.evaluation;
    for (auto it = analysis.rate.constBegin(); it != analysis.rate.constEnd(); ++it)
        analysis.scheduling[it.key()].unite(it.value());
    analysis.runtime = analysis.scheduling;
    for (auto it = analysis.commit.constBegin(); it != analysis.commit.constEnd(); ++it)
        analysis.runtime[it.key()].unite(it.value());
    for (auto it = analysis.exogenous.constBegin(); it != analysis.exogenous.constEnd(); ++it)
        analysis.runtime[it.key()].unite(it.value());
    const auto taskOrder = [](const DelaySamplingAnalysis &left, const DelaySamplingAnalysis &right) {
        if (left.owner != right.owner)
            return left.owner < right.owner;
        return left.state < right.state;
    };
    std::sort(analysis.delaySampling.begin(), analysis.delaySampling.end(), taskOrder);
    std::sort(analysis.delayInitialization.begin(), analysis.delayInitialization.end(), taskOrder);
    return analysis;
}

} // namespace qds::core
