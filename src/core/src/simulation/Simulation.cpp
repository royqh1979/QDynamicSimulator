#include <core/simulation/Simulation.h>

#include <core/formula/Function.h>

#include <QMap>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>
#ifdef QDS_PROFILE_SIMULATION_TIMING
#include <array>
#include <x86intrin.h>
#endif

namespace qds::core {

#ifdef QDS_PROFILE_SIMULATION_TIMING
std::array<quint64, static_cast<std::size_t>(SimulationProfilePhase::Count)> simulationTimes {};

void resetSimulationProfileTimes()
{
    simulationTimes.fill(0);
}

QVector<quint64> simulationProfileTimes()
{
    return QVector<quint64>(simulationTimes.begin(), simulationTimes.end());
}

class SimulationProfileTimer
{
public:
    explicit SimulationProfileTimer(SimulationProfilePhase phase)
        : m_phase(phase)
        , m_start(__rdtsc())
    {
    }

    ~SimulationProfileTimer()
    {
        simulationTimes[static_cast<std::size_t>(m_phase)] += __rdtsc() - m_start;
    }

private:
    SimulationProfilePhase m_phase;
    quint64 m_start;
};
#endif

namespace {

void addIssue(SimulationCompileResult &result, EntityId id, const QString &message, const QString &code,
    SourceSpan span = {})
{
    result.issues.push_back({id, IssueSeverity::Error, message, code, span});
}

struct SimulationMacroCall {
    MacroSignature signature;
    int argumentCount = 0;

    bool operator==(const SimulationMacroCall &other) const
    {
        return signature == other.signature && argumentCount == other.argumentCount;
    }
};

uint qHash(const SimulationMacroCall &call, uint seed = 0) noexcept
{
    return ::qHash(call.signature.nameKey, seed) ^ ::qHash(call.signature.parameterCount, seed)
        ^ ::qHash(call.signature.outputCount, seed) ^ ::qHash(call.argumentCount, seed);
}

struct SimulationMacroDependencies {
    QSet<EntityId> references;
    QSet<SimulationMacroCall> calls;
    QVector<QSet<EntityId>> defaultReferences;
    QVector<QSet<SimulationMacroCall>> defaultCalls;
};

using SimulationDependencyMap = QHash<EntityId, QSet<EntityId>>;

void appendFormulaIssues(SimulationCompileResult &result, EntityId owner, const Formula &formula)
{
    for (const FormulaIssue &issue : formula.issues())
        addIssue(result, owner, issue.message, "parse", issue.span);
}

bool genericDelayFunction(FunctionId id)
{
    return id == FunctionId::DelayN || id == FunctionId::SmoothN;
}

bool genericDelayName(const QString &nameKey)
{
    const FunctionSignature *signature = findFunctionSignature(nameKey);
    return signature && genericDelayFunction(signature->id);
}

bool hasCallNamed(const FormulaNode *node, const QString &nameKey)
{
    if (!node)
        return false;
    switch (node->kind()) {
    case FormulaNodeKind::Call: {
        const auto *call = static_cast<const CallNode *>(node);
        if (call->nameKey() == nameKey)
            return true;
        for (std::size_t index = 0; index < call->argumentCount(); ++index) {
            if (hasCallNamed(call->argument(index), nameKey))
                return true;
        }
        return false;
    }
    case FormulaNodeKind::Unary:
        return hasCallNamed(static_cast<const UnaryNode *>(node)->operand(), nameKey);
    case FormulaNodeKind::Binary: {
        const auto *binary = static_cast<const BinaryNode *>(node);
        return hasCallNamed(binary->left(), nameKey) || hasCallNamed(binary->right(), nameKey);
    }
    case FormulaNodeKind::Conditional: {
        const auto *conditional = static_cast<const ConditionalNode *>(node);
        return hasCallNamed(conditional->condition(), nameKey)
            || hasCallNamed(conditional->thenExpression(), nameKey)
            || hasCallNamed(conditional->elseExpression(), nameKey);
    }
    case FormulaNodeKind::Subscript: {
        const auto *subscript = static_cast<const SubscriptNode *>(node);
        if (hasCallNamed(subscript->target(), nameKey))
            return true;
        for (std::size_t index = 0; index < subscript->indexCount(); ++index) {
            if (hasCallNamed(subscript->index(index), nameKey))
                return true;
        }
        return false;
    }
    case FormulaNodeKind::Range: {
        const auto *range = static_cast<const RangeNode *>(node);
        return hasCallNamed(range->begin(), nameKey) || hasCallNamed(range->end(), nameKey);
    }
    case FormulaNodeKind::ArrayLiteral: {
        const auto *literal = static_cast<const ArrayLiteralNode *>(node);
        for (std::size_t index = 0; index < literal->valueCount(); ++index) {
            if (hasCallNamed(literal->value(index), nameKey))
                return true;
        }
        return false;
    }
    case FormulaNodeKind::Number:
    case FormulaNodeKind::Reference:
    case FormulaNodeKind::Wildcard:
    case FormulaNodeKind::DimensionPosition:
        return false;
    }
    return false;
}

void collectOutputProducers(const Document &document, const FormulaNode *node, EntityId owner,
    QHash<EntityId, EntityId> &producers, SimulationCompileResult &result)
{
    if (!node)
        return;
    if (node->kind() == FormulaNodeKind::Call) {
        const auto *call = static_cast<const CallNode *>(node);
        for (std::size_t index = 0; index < call->outputCount(); ++index) {
            const FormulaNode *output = call->output(index);
            if (output->kind() != FormulaNodeKind::Reference)
                continue;
            const auto *reference = static_cast<const ReferenceNode *>(output);
            const ModelElement *model = document.findByName(reference->nameKey());
            if (!model)
                continue;
            const auto existing = producers.constFind(model->id());
            if (existing != producers.constEnd() && existing.value() != owner) {
                addIssue(result, model->id(), "Output variable has multiple producers",
                    "duplicate-output-producer", reference->span());
                continue;
            }
            producers.insert(model->id(), owner);
        }
        for (std::size_t index = 0; index < call->argumentCount(); ++index)
            collectOutputProducers(document, call->argument(index), owner, producers, result);
        return;
    }
    switch (node->kind()) {
    case FormulaNodeKind::Unary:
        collectOutputProducers(document, static_cast<const UnaryNode *>(node)->operand(), owner, producers, result);
        return;
    case FormulaNodeKind::Binary: {
        const auto *binary = static_cast<const BinaryNode *>(node);
        collectOutputProducers(document, binary->left(), owner, producers, result);
        collectOutputProducers(document, binary->right(), owner, producers, result);
        return;
    }
    case FormulaNodeKind::Conditional: {
        const auto *conditional = static_cast<const ConditionalNode *>(node);
        collectOutputProducers(document, conditional->condition(), owner, producers, result);
        collectOutputProducers(document, conditional->thenExpression(), owner, producers, result);
        collectOutputProducers(document, conditional->elseExpression(), owner, producers, result);
        return;
    }
    case FormulaNodeKind::Subscript: {
        const auto *subscript = static_cast<const SubscriptNode *>(node);
        collectOutputProducers(document, subscript->target(), owner, producers, result);
        for (std::size_t index = 0; index < subscript->indexCount(); ++index)
            collectOutputProducers(document, subscript->index(index), owner, producers, result);
        return;
    }
    case FormulaNodeKind::Range: {
        const auto *range = static_cast<const RangeNode *>(node);
        collectOutputProducers(document, range->begin(), owner, producers, result);
        collectOutputProducers(document, range->end(), owner, producers, result);
        return;
    }
    case FormulaNodeKind::ArrayLiteral: {
        const auto *literal = static_cast<const ArrayLiteralNode *>(node);
        for (std::size_t index = 0; index < literal->valueCount(); ++index)
            collectOutputProducers(document, literal->value(index), owner, producers, result);
        return;
    }
    default:
        return;
    }
}

bool hasNestedOutputTarget(const FormulaNode *node, const QString &nameKey)
{
    if (!node)
        return false;
    if (node->kind() == FormulaNodeKind::Call) {
        const auto *call = static_cast<const CallNode *>(node);
        for (std::size_t index = 0; index < call->outputCount(); ++index) {
            const FormulaNode *output = call->output(index);
            if (output->kind() == FormulaNodeKind::Reference
                && static_cast<const ReferenceNode *>(output)->nameKey() == nameKey)
                return true;
        }
        for (std::size_t index = 0; index < call->argumentCount(); ++index) {
            if (hasNestedOutputTarget(call->argument(index), nameKey))
                return true;
        }
        return false;
    }
    switch (node->kind()) {
    case FormulaNodeKind::Unary:
        return hasNestedOutputTarget(static_cast<const UnaryNode *>(node)->operand(), nameKey);
    case FormulaNodeKind::Binary: {
        const auto *binary = static_cast<const BinaryNode *>(node);
        return hasNestedOutputTarget(binary->left(), nameKey) || hasNestedOutputTarget(binary->right(), nameKey);
    }
    case FormulaNodeKind::Conditional: {
        const auto *conditional = static_cast<const ConditionalNode *>(node);
        return hasNestedOutputTarget(conditional->condition(), nameKey)
            || hasNestedOutputTarget(conditional->thenExpression(), nameKey)
            || hasNestedOutputTarget(conditional->elseExpression(), nameKey);
    }
    case FormulaNodeKind::Subscript: {
        const auto *subscript = static_cast<const SubscriptNode *>(node);
        if (hasNestedOutputTarget(subscript->target(), nameKey))
            return true;
        for (std::size_t index = 0; index < subscript->indexCount(); ++index) {
            if (hasNestedOutputTarget(subscript->index(index), nameKey))
                return true;
        }
        return false;
    }
    case FormulaNodeKind::Range: {
        const auto *range = static_cast<const RangeNode *>(node);
        return hasNestedOutputTarget(range->begin(), nameKey) || hasNestedOutputTarget(range->end(), nameKey);
    }
    case FormulaNodeKind::ArrayLiteral: {
        const auto *literal = static_cast<const ArrayLiteralNode *>(node);
        for (std::size_t index = 0; index < literal->valueCount(); ++index) {
            if (hasNestedOutputTarget(literal->value(index), nameKey))
                return true;
        }
        return false;
    }
    default:
        return false;
    }
}

bool hasGenericDelay(const FormulaNode *node)
{
    return hasCallNamed(node, QStringLiteral("delayn")) || hasCallNamed(node, QStringLiteral("smthn"));
}

bool supportedCall(const CallNode &call)
{
    const FunctionSignature *signature = findFunctionSignature(call.nameKey());
    return !signature || signature->simulationSupported;
}

bool checkStatefulPlacement(const Formula &formula, EntityId owner, SimulationCompileResult &result)
{
    const FormulaNode *root = formula.root();
    if (!root)
        return true;
    const auto *call = root->kind() == FormulaNodeKind::Call ? static_cast<const CallNode *>(root) : nullptr;
    if (hasGenericDelay(root)) {
        if (!call || !genericDelayName(call->nameKey())) {
            addIssue(result, owner, "DELAY N and SMOOTH N must be the whole equation",
                "invalid-delayn-placement", root->span());
            return false;
        }
    }
    if (hasCallNamed(root, QStringLiteral("sample_if_true"))) {
        if (!call || call->nameKey() != "sample_if_true") {
            addIssue(result, owner, "SAMPLE IF TRUE must be the whole equation",
                "invalid-sample-if-true-placement", root->span());
            return false;
        }
    }
    if (hasCallNamed(root, QStringLiteral("delay_fixed"))) {
        if (!call || call->nameKey() != "delay_fixed") {
            addIssue(result, owner, "DELAY FIXED must be the whole equation",
                "invalid-delay-fixed-placement", root->span());
            return false;
        }
    }
    if (hasCallNamed(root, QStringLiteral("integ")) || hasCallNamed(root, QStringLiteral("integr"))) {
        const FunctionSignature *signature = call ? findFunctionSignature(call->nameKey()) : nullptr;
        if (!signature || signature->id != FunctionId::Integ) {
            addIssue(result, owner, "INTEG must be the whole equation", "invalid-integ-placement", root->span());
            return false;
        }
    }
    return true;
}

void scanSupportedCalls(const Document &document, const FormulaNode *node, EntityId owner,
    SimulationCompileResult &result, QSet<QString> &visitedMacros)
{
    if (!node)
        return;
    switch (node->kind()) {
    case FormulaNodeKind::Reference: {
        const auto *reference = static_cast<const ReferenceNode *>(node);
        const FunctionSignature *signature = findFunctionSignature(reference->nameKey());
        if (signature && signature->id == FunctionId::Self) {
            addIssue(result, owner, "SELF is not supported by the simulator", "unsupported-simulation-function",
                reference->span());
        }
        return;
    }
    case FormulaNodeKind::Call: {
        const auto *call = static_cast<const CallNode *>(node);
        const FunctionSignature *callSignature = findFunctionSignature(call->nameKey());
        if (callSignature && call->outputCount() != callSignature->outputCount) {
            addIssue(result, owner, "Invalid output count for function: " + call->nameKey(),
                "invalid-output-count", call->span());
        } else if (!supportedCall(*call)) {
            addIssue(result, owner, "Function is not supported by the simulator: " + call->nameKey(),
                "unsupported-simulation-function", call->span());
        } else if (!findFunctionSignature(call->nameKey())) {
            const MacroDefinition *macro = document.findMacro(call->nameKey(), int(call->argumentCount()), 1 + int(call->outputCount()));
            const QString key = call->nameKey() + "/" + QString::number(call->argumentCount());
            if (macro && !visitedMacros.contains(key)) {
                visitedMacros.insert(key);
                for (const MacroEquation &equation : macro->equations())
                    scanSupportedCalls(document, equation.formula().root(), owner, result, visitedMacros);
                for (int index = int(call->argumentCount()); index < macro->parameters().size(); ++index) {
                    scanSupportedCalls(document, macro->parameters()[index].defaultFormula().root(), owner, result,
                        visitedMacros);
                }
            }
        }
        for (std::size_t index = 0; index < call->argumentCount(); ++index)
            scanSupportedCalls(document, call->argument(index), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::Unary:
        scanSupportedCalls(document, static_cast<const UnaryNode *>(node)->operand(), owner, result, visitedMacros);
        return;
    case FormulaNodeKind::Binary: {
        const auto *binary = static_cast<const BinaryNode *>(node);
        scanSupportedCalls(document, binary->left(), owner, result, visitedMacros);
        scanSupportedCalls(document, binary->right(), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::Conditional: {
        const auto *conditional = static_cast<const ConditionalNode *>(node);
        scanSupportedCalls(document, conditional->condition(), owner, result, visitedMacros);
        scanSupportedCalls(document, conditional->thenExpression(), owner, result, visitedMacros);
        scanSupportedCalls(document, conditional->elseExpression(), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::Subscript: {
        const auto *subscript = static_cast<const SubscriptNode *>(node);
        scanSupportedCalls(document, subscript->target(), owner, result, visitedMacros);
        for (std::size_t index = 0; index < subscript->indexCount(); ++index)
            scanSupportedCalls(document, subscript->index(index), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::Range: {
        const auto *range = static_cast<const RangeNode *>(node);
        scanSupportedCalls(document, range->begin(), owner, result, visitedMacros);
        scanSupportedCalls(document, range->end(), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::ArrayLiteral: {
        const auto *literal = static_cast<const ArrayLiteralNode *>(node);
        for (std::size_t index = 0; index < literal->valueCount(); ++index)
            scanSupportedCalls(document, literal->value(index), owner, result, visitedMacros);
        return;
    }
    case FormulaNodeKind::Number:
    case FormulaNodeKind::Wildcard:
    case FormulaNodeKind::DimensionPosition:
        return;
    }
}

void scanSupportedCalls(const Document &document, const Formula &formula, EntityId owner,
    SimulationCompileResult &result)
{
    QSet<QString> visitedMacros;
    scanSupportedCalls(document, formula.root(), owner, result, visitedMacros);
}

QVector<EntityId> sortedIds(const QSet<EntityId> &ids)
{
    QVector<EntityId> result(ids.begin(), ids.end());
    std::sort(result.begin(), result.end());
    return result;
}

QVector<EntityId> dependencies(const SimulationDependencyMap &analysis, EntityId id)
{
    return sortedIds(analysis.value(id));
}

QVector<EntityId> topologicalOrder(const QVector<EntityId> &roots, const Document &document,
    const QSet<EntityId> &integratedStates, const SimulationDependencyMap &analysis, bool initialization,
    SimulationCompileResult &result)
{
    QVector<EntityId> order;
    QHash<EntityId, int> state;
    std::function<void(EntityId)> visit = [&](EntityId id) {
        if (state.value(id) == 2)
            return;
        if (state.value(id) == 1)
            return;
        state[id] = 1;
        for (EntityId dependency : dependencies(analysis, id)) {
            const DocumentElement *element = document.find(dependency);
            if (element && element->kind() == ElementKind::Lookup) {
                state[dependency] = 2;
                continue;
            }
            const bool currentState = element && (element->kind() == ElementKind::Stock
                || integratedStates.contains(dependency));
            if (!initialization && currentState)
                continue;
            if (state.value(dependency) == 1) {
                addIssue(result, id,
                    initialization ? "Simultaneous initial equations" : "Simultaneous equations",
                    initialization ? "simultaneous-initial-equations" : "simultaneous-equations");
                continue;
            }
            visit(dependency);
        }
        state[id] = 2;
        order.push_back(id);
    };
    for (EntityId id : roots)
        visit(id);
    return order;
}

std::size_t elementCount(const QVector<std::size_t> &shape)
{
    std::size_t count = 1;
    for (const std::size_t size : shape) {
        if (size == 0 || count > std::numeric_limits<std::size_t>::max() / size)
            return 0;
        count *= size;
    }
    return count;
}

void advanceIndices(QVector<std::size_t> &indices, const QVector<std::size_t> &shape)
{
    for (std::size_t position = indices.size(); position-- > 0;) {
        ++indices[position];
        if (indices[position] < shape[position])
            return;
        indices[position] = 0;
    }
}

std::optional<std::size_t> flatIndex(const ArrayValue &array, const QVector<QString> &dimensions,
    const QVector<std::size_t> &indices)
{
    if (array.dimensions().size() != dimensions.size() || array.shape().size() != dimensions.size()
        || indices.size() != dimensions.size() || elementCount(array.shape()) != array.values().size())
        return std::nullopt;
    const QVector<std::size_t> steps = ArrayStorage::storageStrides(
        array.dimensions(), array.shape(), ArrayStorage::Order::Canonical);
    std::size_t flat = 0;
    for (std::size_t position = 0; position < dimensions.size(); ++position) {
        const auto found = std::find(array.dimensions().begin(), array.dimensions().end(), dimensions[position]);
        if (found == array.dimensions().end())
            return std::nullopt;
        const std::size_t dimensionIndex = static_cast<std::size_t>(found - array.dimensions().begin());
        if (indices[position] >= array.shape()[dimensionIndex])
            return std::nullopt;
        flat += indices[position] * steps[dimensionIndex];
    }
    return flat;
}

bool finiteValue(const Value &value)
{
    if (const auto *scalar = std::get_if<double>(&value))
        return std::isfinite(*scalar);
    const ArrayValue &array = std::get<ArrayValue>(value);
    return std::all_of(array.values().begin(), array.values().end(), [](double item) { return std::isfinite(item); });
}

std::optional<double> evaluatedScalar(const EvaluationResult &evaluated, const QVector<QString> &dimensions,
    const QVector<std::size_t> &indices, EntityId owner, ModelIssue &issue)
{
    if (!evaluated.value) {
        issue = {owner, IssueSeverity::Error, evaluated.error, "simulation-evaluation", evaluated.errorSpan};
        return std::nullopt;
    }
    if (const auto *scalar = std::get_if<double>(&*evaluated.value))
        return *scalar;
    const ArrayValue &array = std::get<ArrayValue>(*evaluated.value);
    const auto flat = flatIndex(array, dimensions, indices);
    if (!flat) {
        issue = {owner, IssueSeverity::Error, "Array value has incompatible dimensions", "incompatible-array-value", {}};
        return std::nullopt;
    }
    return array.values()[*flat];
}

Value integratedValue(const Value &stock, const Value &rate, double factor)
{
    if (const auto *scalar = std::get_if<double>(&stock))
        return *scalar + factor * std::get<double>(rate);
    const ArrayValue &current = std::get<ArrayValue>(stock);
    const ArrayValue &change = std::get<ArrayValue>(rate);
    ArrayValue result {current.dimensions(), current.shape(), current.values()};
    for (std::size_t index = 0; index < result.values().size(); ++index)
        result.values()[index] += factor * change.values()[index];
    return result;
}

Value weightedRate(const Value &stock, const Value &k1, const Value &k2, const Value &k3, const Value &k4, double dt)
{
    if (std::get_if<double>(&stock))
        return dt * (std::get<double>(k1) + 2.0 * std::get<double>(k2)
            + 2.0 * std::get<double>(k3) + std::get<double>(k4)) / 6.0;
    const ArrayValue &first = std::get<ArrayValue>(k1);
    ArrayValue result {first.dimensions(), first.shape(), first.values()};
    const ArrayValue &second = std::get<ArrayValue>(k2);
    const ArrayValue &third = std::get<ArrayValue>(k3);
    const ArrayValue &fourth = std::get<ArrayValue>(k4);
    for (std::size_t index = 0; index < result.values().size(); ++index) {
        result.values()[index] = dt * (result.values()[index] + 2.0 * second.values()[index]
            + 2.0 * third.values()[index] + fourth.values()[index]) / 6.0;
    }
    return result;
}

struct VariableState {
    ValueArena *arena = nullptr;
    StateSlot base = 0;

    Value &value(StateSlot slot) { return arena->value(base + slot); }
    const Value &value(StateSlot slot) const { return arena->value(base + slot); }
#ifdef QT_DEBUG
    QVector<bool> initialized;
#endif
};

struct NetRateResult {
    QVector<Value> values;
    std::optional<ModelIssue> issue;
};

struct DelayState {
    QVector<double> levels;
    QVector<double> inputs;
    QVector<double> times;
    QVector<double> currentTimes;
    QVector<double> outputs;
    QVector<int> orders;
    QVector<int> pointers;
    QVector<bool> initialized;
    QVector<bool> touched;
    QVector<bool> outputValid;
};

struct CachedValueState {
    QVector<double> values;
    QVector<bool> initialized;
};

struct IntegratedStateState {
    QVector<double> values;
    QVector<double> inputs;
    QVector<double> averageTimes;
    QVector<bool> initialized;
};

struct IntegratedRateResult {
    QVector<double> values;
    std::optional<ModelIssue> issue;
};

struct DelayRateResult {
    QVector<double> values;
    std::optional<ModelIssue> issue;
};

enum class DelayRateStage {
    ActualStep,
    Intermediate
};

bool hasDifferentialState(DelayKind kind)
{
    return kind == DelayKind::Material || kind == DelayKind::Information;
}

bool hasDelayRates(const QVector<DelayPlan> &plans, DelayRateStage stage)
{
    return std::any_of(plans.begin(), plans.end(), [stage](const DelayPlan &plan) {
        return hasDifferentialState(plan.kind) && (stage == DelayRateStage::ActualStep || !plan.discrete);
    });
}

DelayRateResult delayRates(const QVector<DelayPlan> &plans, DelayState &state, DelayRateStage stage)
{
    DelayRateResult result;
    if (!hasDelayRates(plans, stage))
        return result;
    result.values.resize(state.levels.size());
    for (const DelayPlan &plan : plans) {
        if (!hasDifferentialState(plan.kind) || (plan.discrete && stage == DelayRateStage::Intermediate))
            continue;
        for (std::size_t element = 0; element < plan.count; ++element) {
            const int order = state.orders[plan.base + element];
            if (order <= 0)
                continue;
            const std::size_t slot = plan.base + (order - 1) * plan.count + element;
            if (!state.touched[slot])
                continue;
            const double currentTime = state.currentTimes[slot];
            if (!std::isfinite(currentTime) || currentTime <= 0.0) {
                result.issue = ModelIssue {0, IssueSeverity::Error, "Delay time must be positive", "invalid-delay-time", {}};
                return result;
            }
            if (plan.kind == DelayKind::Material && plan.discrete && stage == DelayRateStage::ActualStep) {
                for (int level = order - 1; level > 0; --level) {
                    const std::size_t target = plan.base + level * plan.count + element;
                    const std::size_t source = plan.base + (level - 1) * plan.count + element;
                    state.times[target] = state.times[source];
                }
                state.times[plan.base + element] = currentTime;
            }
            double inflow = state.inputs[slot];
            for (int level = 0; level < order; ++level) {
                const std::size_t index = plan.base + level * plan.count + element;
                const double time = plan.kind == DelayKind::Material && plan.discrete ? state.times[index] : currentTime;
                double outflow = plan.kind == DelayKind::Material ? state.levels[index] / time : state.levels[index];
                if (plan.pipeline)
                    outflow *= order;
                result.values[index] = plan.pipeline ? inflow - outflow
                    : (inflow - outflow) * order / (plan.kind == DelayKind::Material ? 1.0 : time);
                inflow = outflow;
            }
        }
    }
    return result;
}

void advanceContinuousDelayStages(const QVector<DelayPlan> &plans, DelayState &state,
    const QVector<double> &rates, double factor)
{
    for (const DelayPlan &plan : plans) {
        if (!hasDifferentialState(plan.kind) || plan.discrete)
            continue;
        for (std::size_t element = 0; element < plan.count; ++element) {
            const int order = state.orders[plan.base + element];
            for (int level = 0; level < order; ++level) {
                const std::size_t slot = plan.base + level * plan.count + element;
                state.levels[slot] += rates[slot] * factor;
            }
        }
    }
}

void advanceDelayOutputs(const QVector<DelayPlan> &plans, DelayState &state)
{
    for (const DelayPlan &plan : plans) {
        if (!plan.discrete)
            continue;
        if (plan.kind == DelayKind::Fixed) {
            for (std::size_t element = 0; element < plan.count; ++element) {
                const std::size_t orderSlot = plan.base + element;
                const int order = state.orders[orderSlot];
                if (order <= 0)
                    continue;
                const std::size_t slot = plan.base + (order - 1) * plan.count + element;
                if (!state.touched[slot])
                    continue;
                const int pointer = state.pointers[orderSlot];
                state.levels[plan.base + pointer * plan.count + element] = state.inputs[slot];
                const int next = (pointer + 1) % order;
                state.outputs[slot] = state.levels[plan.base + next * plan.count + element];
                state.outputValid[slot] = true;
                state.pointers[orderSlot] = next;
            }
            continue;
        }
        for (std::size_t element = 0; element < plan.count; ++element) {
            const int order = state.orders[plan.base + element];
            if (order <= 0)
                continue;
            const std::size_t slot = plan.base + (order - 1) * plan.count + element;
            if (!state.touched[slot])
                continue;
            const double level = state.levels[slot];
            state.outputs[slot] = plan.kind == DelayKind::Material
                ? level / state.times[plan.base + element] : level;
            state.outputValid[slot] = true;
        }
    }
}

NetRateResult netRates(const QVector<StockFlows> &bindings, const VariableState &state)
{
    NetRateResult result;
    if (bindings.empty())
        return result;
    result.values.resize(state.arena->globalCount());
    for (const StockFlows &binding : bindings) {
        const Value &stock = state.value(binding.stockSlot);
        if (const auto *stockArray = std::get_if<ArrayValue>(&stock))
            result.values[binding.stockSlot] = ArrayValue {stockArray->dimensions(), stockArray->shape(),
                QVector<double>(stockArray->values().size(), 0.0)};
        else
            result.values[binding.stockSlot] = 0.0;
        const auto accumulate = [&](const FlowRatePlan &alignment) -> std::optional<ModelIssue> {
            const Value &flow = state.value(alignment.flow);
            Value &rate = result.values[binding.stockSlot];
            const double sign = alignment.subtract ? -1.0 : 1.0;
            if (!alignment.compatible) {
                return ModelIssue {binding.stock, IssueSeverity::Error,
                    std::get_if<double>(&rate) ? "Array flow is incompatible with scalar stock"
                        : "Flow dimensions are incompatible with stock", "incompatible-stock-flow", {}};
            }
            if (auto *scalar = std::get_if<double>(&rate)) {
                const auto *flowScalar = std::get_if<double>(&flow);
                if (!flowScalar)
                    return ModelIssue {binding.stock, IssueSeverity::Error,
                        "Array flow is incompatible with scalar stock", "incompatible-stock-flow", {}};
                *scalar += sign * *flowScalar;
                return std::nullopt;
            }
            ArrayValue &rateArray = std::get<ArrayValue>(rate);
            if (const auto *flowScalar = std::get_if<double>(&flow)) {
                for (double &item : rateArray.values())
                    item += sign * *flowScalar;
                return std::nullopt;
            }
            const ArrayValue &flowArray = std::get<ArrayValue>(flow);
            for (std::size_t flat = 0; flat < rateArray.values().size(); ++flat)
                rateArray.values()[flat] += sign * flowArray.values()[flat];
            return std::nullopt;
        };
        for (const FlowRatePlan &flow : binding.flows) {
            if (const auto issue = accumulate(flow)) {
                result.issue = *issue;
                return result;
            }
        }
    }
    return result;
}

} // namespace

class SimulationCompiler
{
public:
    SimulationCompiler(const Document &document, SimulationPlan &plan,
        QHash<EntityId, EntityId> outputProducers)
        : m_document(document)
        , m_plan(plan)
        , m_outputProducers(std::move(outputProducers))
    {
    }

    const SimulationDependencyMap &dependencies() const { return m_dependencies; }
    const SimulationDependencyMap &initializationDependencies() const { return m_initializationDependencies; }
    const QSet<EntityId> &integralOwners() const { return m_integralOwners; }

    bool compile(SimulationCompileResult &result)
    {
        m_result = &result;
        for (const MacroDefinition &macro : m_document.macros())
            m_plan.m_macros.emplace(macro.signature(), std::make_unique<CompiledMacroDefinition>());
        m_inMacro = true;
        m_owner = 0;
        for (const MacroDefinition &macro : m_document.macros()) {
            CompiledMacroDefinition *compiled = m_plan.m_macros.find(macro.signature())->second.get();
            SimulationMacroDependencies dependencies;
            m_parameters.clear();
            m_locals.clear();
            m_mainName = macro.nameKey();
            for (int index = 0; index < macro.parameters().size(); ++index)
                m_parameters.insert(macro.parameters()[index].nameKey(), index);
            std::size_t mainIndex = 0;
            for (std::size_t index = 0; index < macro.equations().size(); ++index) {
                if (macro.equations()[index].nameKey() == macro.nameKey())
                    mainIndex = index;
            }
            compiled->m_mainEquation = mainIndex;
            for (int index = 0; index < macro.equations().size(); ++index) {
                const MacroEquation &equation = macro.equations()[index];
                const std::size_t slot = macro.parameters().size() + index - (index > mainIndex ? 1 : 0);
                if (index != mainIndex)
                    m_locals.insert(equation.nameKey(), slot);
            }
            for (const MacroOutput &output : macro.outputs()) {
                for (const MacroEquation &equation : macro.equations()) {
                    if (hasNestedOutputTarget(equation.formula().root(), output.nameKey())) {
                        addIssue(result, 0, "Macro output is written more than once: " + output.displayName(),
                            "duplicate-output-write", equation.formula().root()->span());
                        return false;
                    }
                }
            }
            for (const MacroParameter &parameter : macro.parameters()) {
                CompiledMacroParameter compiledParameter;
                compiledParameter.m_nameKey = parameter.nameKey();
                compiledParameter.m_defaultFormula = compileFormula(parameter.defaultFormula());
                if (!checkFormula(parameter.defaultFormula(), compiledParameter.m_defaultFormula, 0, result))
                    return false;
                dependencies.defaultReferences.push_back(m_lastReferences);
                dependencies.defaultCalls.push_back(m_lastMacroCalls);
                compiled->m_parameters.push_back(std::move(compiledParameter));
            }
            for (const MacroEquation &equation : macro.equations()) {
                CompiledFormula compiledEquation = compileFormula(equation.formula());
                if (!checkFormula(equation.formula(), compiledEquation, 0, result))
                    return false;
                dependencies.references.unite(m_lastReferences);
                dependencies.calls.unite(m_lastMacroCalls);
                compiled->m_equations.push_back(std::move(compiledEquation));
            }
            compiled->m_outputCount = macro.outputs().size();
            compiled->m_outputPositions.fill(CompiledMacroDefinition::noOutput, macro.equations().size());
            for (std::size_t position = 0; position < macro.outputs().size(); ++position) {
                const MacroOutput &output = macro.outputs()[position];
                for (std::size_t index = 0; index < macro.equations().size(); ++index) {
                    if (macro.equations()[index].nameKey() == output.nameKey()) {
                        compiled->m_outputPositions[index] = position;
                        break;
                    }
                }
            }
            const MacroExecutionOrder order = macroExecutionOrder(macro);
            if (!order.acyclic) {
                addIssue(result, 0, "Macro contains an algebraic dependency cycle: " + macro.displayName(),
                    "macro-algebraic-cycle", {});
                return false;
            }
            compiled->m_evaluationOrder = order.equations;
            for (const MacroEquation &equation : macro.equations()) {
                const bool output = std::any_of(macro.outputs().begin(), macro.outputs().end(),
                    [&equation](const MacroOutput &candidate) { return candidate.nameKey() == equation.nameKey(); });
                if (equation.nameKey() != macro.nameKey() && !output) {
                    m_plan.m_localValueCapacity = ValueArena::defaultLocalValueCapacity;
                    break;
                }
            }
            m_macroDependencies.insert(macro.signature(), std::move(dependencies));
        }
        m_inMacro = false;
        m_parameters.clear();
        m_locals.clear();
        m_mainName.clear();
        for (const ModelElement &element : m_document.model().elements()) {
            if (element.kind() == ElementKind::Lookup)
                continue;
            m_owner = element.id();
            m_arrayCount = 1;
            m_dimensions = element.dimensions();
            m_shape.clear();
            for (const QString &name : element.dimensions()) {
                const Dimension *dimension = m_document.findDimension(name);
                const std::size_t count = dimension->elements.size();
                m_shape.push_back(count);
                if (count > std::numeric_limits<std::size_t>::max() / m_arrayCount) {
                    addIssue(result, element.id(), "Simulation array size overflows state storage",
                        "invalid-simulation-array-shape", {});
                    return false;
                }
                m_arrayCount *= count;
            }
            CompiledElementFormula compiled;
            const Formula &definition = element.kind() == ElementKind::Stock
                ? static_cast<const Stock &>(element).initialFormula() : element.formula();
            if (!checkStatefulPlacement(definition, element.id(), result))
                return false;
            compiled.formula = compileFormula(definition);
            if (!checkFormula(definition, compiled.formula, element.id(), result))
                return false;
            commitDependencies(element.id());
            for (const ArrayElementFormula &entry : element.elementEquations()) {
                if (!checkStatefulPlacement(entry.formula(), element.id(), result))
                    return false;
                CompiledArrayElementFormula compiledEntry;
                compiledEntry.indices = entry.indices();
                compiledEntry.formula = compileFormula(entry.formula());
                if (!checkFormula(entry.formula(), compiledEntry.formula, element.id(), result))
                    return false;
                commitDependencies(element.id());
                compiled.elements.push_back(std::move(compiledEntry));
            }
            m_plan.m_formulas.emplace(element.id(), std::move(compiled));
        }
        m_plan.m_delaySlots = m_delaySlots;
        m_plan.m_cachedValueSlots = m_cachedValueSlots;
        m_plan.m_integratedStateSlots = m_integratedStateSlots;
        return true;
    }

private:
    void collectMacroDependencies(const SimulationMacroCall &call, QSet<SimulationMacroCall> &visited,
        QSet<EntityId> &references) const
    {
        if (visited.contains(call))
            return;
        visited.insert(call);
        const auto found = m_macroDependencies.constFind(call.signature);
        if (found == m_macroDependencies.constEnd())
            return;
        const SimulationMacroDependencies &macro = found.value();
        references.unite(macro.references);
        for (const SimulationMacroCall &nested : macro.calls)
            collectMacroDependencies(nested, visited, references);
        for (int index = call.argumentCount; index < macro.defaultReferences.size(); ++index) {
            references.unite(macro.defaultReferences[index]);
            for (const SimulationMacroCall &nested : macro.defaultCalls[index])
                collectMacroDependencies(nested, visited, references);
        }
    }

    void commitDependencies(EntityId owner)
    {
        m_dependencies[owner].unite(m_lastReferences);
        m_initializationDependencies[owner].unite(m_lastInitializationReferences);
        const auto appendMacroDependencies = [this, owner](const QSet<SimulationMacroCall> &calls,
                                                SimulationDependencyMap &target) {
            for (const SimulationMacroCall &call : calls) {
                QSet<SimulationMacroCall> visited;
                QSet<EntityId> references;
                collectMacroDependencies(call, visited, references);
                target[owner].unite(references);
            }
        };
        appendMacroDependencies(m_lastMacroCalls, m_dependencies);
        appendMacroDependencies(m_lastInitializationMacroCalls, m_initializationDependencies);
    }

    std::unique_ptr<CachedValueNode> cachedValue(QString nameKey, CachedValueKind kind,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
    {
        const std::size_t index = m_plan.m_cachedValues.size();
        const std::size_t base = m_cachedValueSlots;
        if (m_arrayCount > std::numeric_limits<std::size_t>::max() - base) {
            addIssue(*m_result, 0, "Cached value state size overflows storage",
                "simulation-state-overflow", span);
            return nullptr;
        }
        m_cachedValueSlots += m_arrayCount;
        m_plan.m_cachedValues.push_back({m_arrayCount, base, m_dimensions, m_shape});
        return std::make_unique<CachedValueNode>(std::move(nameKey), kind, index, std::move(arguments), span);
    }

    std::unique_ptr<IntegratedStateNode> integratedState(QString nameKey, IntegratedStateKind kind,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
    {
        const std::size_t index = m_plan.m_integratedStates.size();
        const std::size_t base = m_integratedStateSlots;
        if (m_arrayCount > std::numeric_limits<std::size_t>::max() - base) {
            addIssue(*m_result, m_owner, "Integrated state size overflows storage", "simulation-state-overflow", span);
            return nullptr;
        }
        m_integratedStateSlots += m_arrayCount;
        m_plan.m_integratedStates.push_back({m_owner, nullptr, m_plan.m_stateSlots.value(m_owner),
            m_arrayCount, base, m_dimensions, m_shape});
        auto compiled = std::make_unique<IntegratedStateNode>(std::move(nameKey), kind, index,
            std::move(arguments), span);
        m_plan.m_integratedStates.back().call = compiled.get();
        if (kind == IntegratedStateKind::Integral)
            m_integralOwners.insert(m_owner);
        return compiled;
    }

    CompiledFormula compileFormula(const Formula &formula)
    {
        m_initialCalls.clear();
        m_previousCalls.clear();
        m_currentReferences.clear();
        m_currentInitializationReferences.clear();
        m_currentMacroCalls.clear();
        m_currentInitializationMacroCalls.clear();
        CompiledFormula compiled(compileNode(formula.root()));
        compiled.m_initialCalls = std::move(m_initialCalls);
        compiled.m_previousCalls = std::move(m_previousCalls);
        m_initialCalls.clear();
        m_previousCalls.clear();
        m_lastReferences = std::move(m_currentReferences);
        m_lastInitializationReferences = std::move(m_currentInitializationReferences);
        m_lastMacroCalls = std::move(m_currentMacroCalls);
        m_lastInitializationMacroCalls = std::move(m_currentInitializationMacroCalls);
        return compiled;
    }

    bool checkFormula(const Formula &source, const CompiledFormula &compiled, EntityId owner,
        SimulationCompileResult &result)
    {
        if (!source.root() || compiled.root())
            return true;
        addIssue(result, owner, "Failed to bind simulation formula", "simulation-binding", source.root()->span());
        return false;
    }

    std::unique_ptr<FormulaNode> reference(const ReferenceNode &node)
    {
        if (m_parameters.contains(node.nameKey())) {
            return std::make_unique<LocalReferenceNode>(ReferenceTargetKind::MacroParameter, node.nameKey(),
                m_parameters.value(node.nameKey()), node.span());
        }
        if (m_locals.contains(node.nameKey())) {
            return std::make_unique<LocalReferenceNode>(ReferenceTargetKind::MacroLocal, node.nameKey(),
                m_locals.value(node.nameKey()), node.span());
        }
        if (const FunctionSignature *signature = findFunctionSignature(node.nameKey());
            signature && signature->minArguments == 0 && signature->maxArguments == 0) {
            switch (signature->id) {
            case FunctionId::Time:
                return bound(node, ReferenceTargetKind::Time);
            case FunctionId::Dt:
                return bound(node, ReferenceTargetKind::Dt);
            case FunctionId::StartTime:
                return bound(node, ReferenceTargetKind::StartTime);
            case FunctionId::StopTime:
                return bound(node, ReferenceTargetKind::StopTime);
            case FunctionId::Pi:
                return bound(node, ReferenceTargetKind::Pi);
            case FunctionId::Infinity:
                return bound(node, ReferenceTargetKind::Infinity);
            default:
                return nullptr;
            }
        }
        const int separator = node.nameKey().indexOf('.');
        if (separator >= 0) {
            const Dimension *dimension = m_document.findDimension(node.nameKey().left(separator));
            const DimensionElement *element = dimension
                ? dimension->findElement(node.nameKey().mid(separator + 1)) : nullptr;
            if (dimension && element) {
                return std::make_unique<BoundReferenceNode>(ReferenceTargetKind::DimensionElement, node.nameKey(), 0,
                    static_cast<std::size_t>(element - dimension->elements.data() + 1), node.span());
            }
        }
        if (m_document.findDimension(node.nameKey()))
            return bound(node, ReferenceTargetKind::Dimension);
        if (const ModelElement *model = m_document.findByName(node.nameKey())) {
            const EntityId dependency = m_outputProducers.value(model->id(), model->id());
            if (m_dependencyPhase != DependencyPhase::RuntimeOnly)
                m_currentInitializationReferences.insert(dependency);
            if (m_dependencyPhase != DependencyPhase::InitializationOnly)
                m_currentReferences.insert(dependency);
            return bound(node, ReferenceTargetKind::ModelVariable, model->id());
        }
        addIssue(*m_result, m_owner, "Undefined variable: " + node.nameKey(), "undefined-variable", node.span());
        return nullptr;
    }

    std::unique_ptr<FormulaNode> bound(const ReferenceNode &node, ReferenceTargetKind kind, EntityId variable = 0,
        std::size_t element = 0)
    {
        const StateSlot state = kind == ReferenceTargetKind::ModelVariable
            ? m_plan.m_stateSlots.value(variable) : StateSlot {0};
        return std::make_unique<BoundReferenceNode>(kind, node.nameKey(), state, element, node.span());
    }

    bool compileOutputTargets(const CallNode &node, QVector<BoundOutputTarget> &targets)
    {
        QSet<QString> unique;
        for (std::size_t position = 0; position < node.outputCount(); ++position) {
            const FormulaNode *output = node.output(position);
            if (output->kind() != FormulaNodeKind::Reference) {
                addIssue(*m_result, m_owner, "Output argument must be an assignable reference",
                    "invalid-output-target", output->span());
                return false;
            }
            const auto *reference = static_cast<const ReferenceNode *>(output);
            BoundOutputTarget target;
            QString key;
            if (m_locals.contains(reference->nameKey())) {
                target.kind = OutputTargetKind::MacroLocal;
                target.slot = m_locals.value(reference->nameKey());
                key = QStringLiteral("local:%1").arg(target.slot);
            } else if (m_parameters.contains(reference->nameKey()) || reference->nameKey() == m_mainName) {
                addIssue(*m_result, m_owner, "Output argument must be a writable macro local",
                    "invalid-output-target", reference->span());
                return false;
            } else if (const ModelElement *model = m_document.findByName(reference->nameKey())) {
                target.kind = OutputTargetKind::ModelVariable;
                target.state = m_plan.m_stateSlots.value(model->id());
                key = QStringLiteral("model:%1").arg(target.state);
            } else {
                addIssue(*m_result, m_owner, "Unknown output argument: " + reference->nameKey(),
                    "invalid-output-target", reference->span());
                return false;
            }
            if (unique.contains(key)) {
                addIssue(*m_result, m_owner, "Output argument is used more than once",
                    "duplicate-output-target", reference->span());
                return false;
            }
            unique.insert(key);
            targets.push_back(target);
        }
        return true;
    }

    std::unique_ptr<FormulaNode> call(const CallNode &node)
    {
        const FunctionSignature *signature = findFunctionSignature(node.nameKey());
        if (signature && (node.argumentCount() < signature->minArguments
                || node.argumentCount() > signature->maxArguments)) {
            addIssue(*m_result, m_owner, "Invalid argument count for function: " + node.nameKey(),
                "invalid-arity", node.span());
            return nullptr;
        }
        std::vector<std::unique_ptr<FormulaNode>> arguments;
        arguments.reserve(node.argumentCount());
        for (std::size_t position = 0; position < node.argumentCount(); ++position) {
            m_dependencyPhase = DependencyPhase::Both;
            if (signature && signature->id == FunctionId::Integ)
                m_dependencyPhase = position == 0 ? DependencyPhase::RuntimeOnly : DependencyPhase::InitializationOnly;
            if (signature && signature->id == FunctionId::Forecast && position == 2)
                m_dependencyPhase = DependencyPhase::RuntimeOnly;
            if (signature && signature->id == FunctionId::Trend && position == 2)
                m_dependencyPhase = DependencyPhase::InitializationOnly;
            auto argument = compileNode(node.argument(position));
            m_dependencyPhase = DependencyPhase::Both;
            if (!argument)
                return nullptr;
            arguments.push_back(std::move(argument));
        }
        QVector<BoundOutputTarget> outputTargets;
        if (!compileOutputTargets(node, outputTargets))
            return nullptr;
        if (signature && node.outputCount() != signature->outputCount) {
            addIssue(*m_result, m_owner, "Invalid output count for function: " + node.nameKey(),
                "invalid-output-count", node.span());
            return nullptr;
        }
        if (signature && signature->stateKind != FunctionStateKind::None) {
            if (m_inMacro) {
                addIssue(*m_result, 0, "Stateful functions inside macros are not supported", "unsupported-stateful-macro",
                    node.span());
                return nullptr;
            }
            const FunctionId id = signature->id;
            const bool initial = id == FunctionId::Initial || id == FunctionId::Reinitial;
            const bool sample = id == FunctionId::SampleIfTrue;
            const bool previous = id == FunctionId::Previous;
            if (signature->stateKind == FunctionStateKind::CachedValue) {
                const auto *previousReference = previous && !arguments.empty()
                    && arguments[0]->kind() == FormulaNodeKind::Reference
                    ? static_cast<const ReferenceNode *>(arguments[0].get()) : nullptr;
                if (previous && (!previousReference
                        || previousReference->targetKind() != ReferenceTargetKind::ModelVariable)) {
                    addIssue(*m_result, 0, "PREVIOUS requires a variable as its first argument",
                        "invalid-previous-variable", node.span());
                    return nullptr;
                }
                const CachedValueKind kind = id == FunctionId::Reinitial ? CachedValueKind::Reinitial
                    : sample ? CachedValueKind::SampleIfTrue
                    : initial ? CachedValueKind::Initial : CachedValueKind::Previous;
                auto compiled = cachedValue(node.nameKey(), kind, std::move(arguments), node.span());
                if (initial && compiled)
                    m_initialCalls.push_back(compiled.get());
                if (previous && compiled)
                    m_previousCalls.push_back(compiled.get());
                return compiled;
            }
            if (signature->stateKind == FunctionStateKind::IntegratedState) {
                switch (id) {
                case FunctionId::Integ:
                    return integratedState(node.nameKey(), IntegratedStateKind::Integral, std::move(arguments),
                        node.span());
                case FunctionId::Forecast:
                    return integratedState(node.nameKey(), IntegratedStateKind::Forecast, std::move(arguments),
                        node.span());
                case FunctionId::Trend:
                    return integratedState(node.nameKey(), IntegratedStateKind::Trend, std::move(arguments),
                        node.span());
                default:
                    return nullptr;
                }
            }
            const bool generic = genericDelayFunction(id);
            int order = 1;
            DelayKind kind = DelayKind::Information;
            switch (id) {
            case FunctionId::Delay:
                kind = DelayKind::Fixed;
                break;
            case FunctionId::Delay1:
            case FunctionId::DelayN:
                kind = DelayKind::Material;
                break;
            case FunctionId::Delay3:
            case FunctionId::DelayP:
                kind = DelayKind::Material;
                order = 3;
                break;
            case FunctionId::Smooth3:
                order = 3;
                break;
            case FunctionId::Smooth:
            case FunctionId::SmoothN:
                break;
            default:
                return nullptr;
            }
            const std::size_t index = m_plan.m_delays.size();
            const std::size_t base = m_delaySlots;
            const std::size_t capacity = generic || kind == DelayKind::Fixed
                ? std::size_t(DelayPlan::maximumOrder) : std::size_t(order);
            if (m_arrayCount > std::numeric_limits<std::size_t>::max() / capacity) {
                addIssue(*m_result, 0, "Delay state size overflows storage", "simulation-state-overflow", node.span());
                return nullptr;
            }
            const std::size_t slots = capacity * m_arrayCount;
            if (slots > std::numeric_limits<std::size_t>::max() - m_delaySlots) {
                addIssue(*m_result, 0, "Delay state size overflows storage", "simulation-state-overflow", node.span());
                return nullptr;
            }
            m_delaySlots += slots;
            m_plan.m_delays.push_back({kind, m_arrayCount, base, order, generic, generic || kind == DelayKind::Fixed,
                false, m_dimensions, m_shape});
            if (id == FunctionId::DelayP)
                m_plan.m_delays.back().pipeline = true;
            return std::make_unique<DelayNode>(node.nameKey(), index, std::move(arguments), node.span(),
                std::move(outputTargets));
        }
        if (signature)
            return std::make_unique<BuiltinCallNode>(node.nameKey(), *signature, std::move(arguments), node.span());
        if (const MacroDefinition *macro = m_document.findMacro(node.nameKey(), int(node.argumentCount()), 1 + int(node.outputCount()))) {
            const auto compiled = m_plan.m_macros.find(macro->signature());
            if (compiled == m_plan.m_macros.end())
                return nullptr;
            if (m_dependencyPhase != DependencyPhase::RuntimeOnly)
                m_currentInitializationMacroCalls.insert({macro->signature(), int(node.argumentCount())});
            if (m_dependencyPhase != DependencyPhase::InitializationOnly)
                m_currentMacroCalls.insert({macro->signature(), int(node.argumentCount())});
            return std::make_unique<MacroCallNode>(node.nameKey(), compiled->second.get(), std::move(arguments),
                node.span(), std::move(outputTargets));
        }
        if (const ModelElement *model = m_document.findByName(node.nameKey());
            model && model->kind() == ElementKind::Lookup && model->lookup() && node.argumentCount() == 1) {
            if (m_dependencyPhase != DependencyPhase::RuntimeOnly)
                m_currentInitializationReferences.insert(model->id());
            if (m_dependencyPhase != DependencyPhase::InitializationOnly)
                m_currentReferences.insert(model->id());
            return std::make_unique<LookupCallNode>(node.nameKey(), &*model->lookup(), std::move(arguments),
                node.span());
        }
        addIssue(*m_result, m_owner, "Unknown function: " + node.nameKey(), "unknown-function", node.span());
        return nullptr;
    }

    std::unique_ptr<FormulaNode> compileNode(const FormulaNode *node)
    {
        if (!node)
            return nullptr;
        switch (node->kind()) {
        case FormulaNodeKind::Number: {
            const auto *number = static_cast<const NumberNode *>(node);
            return std::make_unique<NumberNode>(number->value(), node->span());
        }
        case FormulaNodeKind::Reference:
            return reference(*static_cast<const ReferenceNode *>(node));
        case FormulaNodeKind::Unary: {
            const auto *unary = static_cast<const UnaryNode *>(node);
            return std::make_unique<UnaryNode>(unary->op(), compileNode(unary->operand()), node->span());
        }
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            return std::make_unique<BinaryNode>(binary->op(), compileNode(binary->left()), compileNode(binary->right()),
                node->span());
        }
        case FormulaNodeKind::Call:
            return call(*static_cast<const CallNode *>(node));
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            return std::make_unique<ConditionalNode>(compileNode(conditional->condition()),
                compileNode(conditional->thenExpression()), compileNode(conditional->elseExpression()), node->span());
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            std::vector<std::unique_ptr<FormulaNode>> indices;
            indices.reserve(subscript->indexCount());
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                indices.push_back(compileNode(subscript->index(position)));
            return std::make_unique<SubscriptNode>(compileNode(subscript->target()), std::move(indices), node->span());
        }
        case FormulaNodeKind::Wildcard:
            return std::make_unique<WildcardNode>(node->span());
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            return std::make_unique<RangeNode>(compileNode(range->begin()), compileNode(range->end()), node->span());
        }
        case FormulaNodeKind::DimensionPosition: {
            const auto *position = static_cast<const DimensionPositionNode *>(node);
            return std::make_unique<DimensionPositionNode>(position->position(), node->span());
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            std::vector<std::unique_ptr<FormulaNode>> values;
            values.reserve(literal->valueCount());
            for (std::size_t position = 0; position < literal->valueCount(); ++position)
                values.push_back(compileNode(literal->value(position)));
            return std::make_unique<ArrayLiteralNode>(std::move(values), node->span());
        }
        }
        return nullptr;
    }

    enum class DependencyPhase { Both, InitializationOnly, RuntimeOnly };

    const Document &m_document;
    SimulationPlan &m_plan;
    SimulationCompileResult *m_result = nullptr;
    EntityId m_owner = 0;
    DependencyPhase m_dependencyPhase = DependencyPhase::Both;
    SimulationDependencyMap m_dependencies;
    SimulationDependencyMap m_initializationDependencies;
    QSet<EntityId> m_integralOwners;
    QSet<EntityId> m_currentReferences;
    QSet<EntityId> m_currentInitializationReferences;
    QSet<EntityId> m_lastReferences;
    QSet<EntityId> m_lastInitializationReferences;
    QSet<SimulationMacroCall> m_currentMacroCalls;
    QSet<SimulationMacroCall> m_currentInitializationMacroCalls;
    QSet<SimulationMacroCall> m_lastMacroCalls;
    QSet<SimulationMacroCall> m_lastInitializationMacroCalls;
    QMap<MacroSignature, SimulationMacroDependencies> m_macroDependencies;
    QHash<QString, int> m_parameters;
    QHash<QString, int> m_locals;
    QString m_mainName;
    QHash<EntityId, EntityId> m_outputProducers;
    QVector<QString> m_dimensions;
    QVector<std::size_t> m_shape;
    std::size_t m_arrayCount = 1;
    std::size_t m_delaySlots = 0;
    std::size_t m_cachedValueSlots = 0;
    std::size_t m_integratedStateSlots = 0;
    QVector<const CachedValueNode *> m_initialCalls;
    QVector<const CachedValueNode *> m_previousCalls;
    bool m_inMacro = false;
};

ArrayLayout::ArrayLayout(QVector<QString> dimensions, QVector<std::size_t> shape)
    : m_dimensions(std::move(dimensions))
    , m_shape(std::move(shape))
    , m_strides(ArrayStorage::storageStrides(m_dimensions, m_shape, ArrayStorage::Order::Canonical))
    , m_physicalIndices(ArrayStorage::logicalToPhysicalMapping(m_dimensions, m_shape, ArrayStorage::Order::Canonical))
    , m_count(elementCount(m_shape))
{
}

std::optional<std::size_t> ArrayLayout::physicalIndex(const QVector<std::size_t> &indices) const
{
    if (indices.size() != m_shape.size())
        return std::nullopt;
    std::size_t flat = 0;
    for (std::size_t position = 0; position < indices.size(); ++position) {
        if (indices[position] >= m_shape[position])
            return std::nullopt;
        flat += indices[position] * m_strides[position];
    }
    return flat;
}

QVector<EntityId> SimulationPlan::references(EntityId dependent) const
{
    return sortedIds(m_references.value(dependent));
}

SimulationCompileResult compileSimulation(const Document &document)
{
    SimulationCompileResult result;
    const SimulationSettings &settings = document.simulationSettings();
    if (!settings.isValid())
        addIssue(result, 0, "Simulation settings are invalid", "invalid-simulation-settings");
    for (const MacroDefinition &macro : document.macros()) {
        for (const MacroEquation &equation : macro.equations())
            appendFormulaIssues(result, 0, equation.formula());
        for (const MacroParameter &parameter : macro.parameters())
            appendFormulaIssues(result, 0, parameter.defaultFormula());
    }
    if (const ModelElement *noiseRng = document.findByName("noise_rng"))
        addIssue(result, noiseRng->id(), "NOISE RNG is not supported", "unsupported-noise-rng");
    quint32 noiseSeed = RandomStreamState::defaultNoiseSeed;
    if (const ModelElement *noise = document.findByName("noise_seed")) {
        bool numeric = false;
        const double value = noise->equation().toDouble(&numeric);
        if (!isConstantFormula(noise->equation()) || !numeric || !std::isfinite(value) || value < 0.0
            || std::floor(value) != value || value > 2147483647.0) {
            addIssue(result, noise->id(), "NOISE SEED must be a non-negative integer literal", "invalid-noise-seed");
        } else {
            noiseSeed = static_cast<quint32>(value);
        }
    }

    QVector<EntityId> initializationRoots;
    QVector<EntityId> stocks;
    QVector<EntityId> runtimeRoots;
    QVector<EntityId> outputs;
    QVector<EntityId> outputOnly;
    QHash<EntityId, EntityId> outputProducers;
    for (const ModelElement &element : document.model().elements()) {
        if (element.kind() == ElementKind::Lookup)
            continue;
        const Formula &formula = element.kind() == ElementKind::Stock
            ? static_cast<const Stock &>(element).initialFormula() : element.formula();
        collectOutputProducers(document, formula.root(), element.id(), outputProducers, result);
        for (const ArrayElementFormula &entry : element.elementEquations())
            collectOutputProducers(document, entry.formula().root(), element.id(), outputProducers, result);
    }
    for (const ModelElement &element : document.model().elements()) {
        const EntityId id = element.id();
        if (element.kind() == ElementKind::Lookup) {
            if (!element.lookup())
                addIssue(result, id, "Lookup has no definition: " + element.displayName(), "missing-lookup-definition");
            continue;
        }
        const Formula &definition = element.kind() == ElementKind::Stock
            ? static_cast<const Stock &>(element).initialFormula() : element.formula();
        if (!definition.root() && element.elementEquations().empty()) {
            if (outputProducers.contains(id)) {
                outputs.push_back(id);
                outputOnly.push_back(id);
            }
            else
                addIssue(result, id, "Variable has no simulation equation: " + element.displayName(),
                    "missing-simulation-equation");
            continue;
        }
        if (definition.root()) {
            appendFormulaIssues(result, id, definition);
            scanSupportedCalls(document, definition, id, result);
        }
        for (const ArrayElementFormula &entry : element.elementEquations()) {
            appendFormulaIssues(result, id, entry.formula());
            scanSupportedCalls(document, entry.formula(), id, result);
        }
        if (!element.elementEquations().empty()) {
            std::size_t expected = 1;
            for (const QString &name : element.dimensions()) {
                const Dimension *dimension = document.findDimension(name);
                if (dimension)
                    expected *= dimension->elements.size();
            }
            if (element.elementEquations().size() != expected) {
                addIssue(result, id, "Array element equations are incomplete", "incomplete-array-elements", {});
            }
        }
        outputs.push_back(id);
        if (element.kind() == ElementKind::Stock) {
            stocks.push_back(id);
        } else {
            initializationRoots.push_back(id);
            runtimeRoots.push_back(id);
        }
    }
    std::sort(stocks.begin(), stocks.end());
    std::sort(initializationRoots.begin(), initializationRoots.end());
    std::sort(runtimeRoots.begin(), runtimeRoots.end());
    std::sort(outputs.begin(), outputs.end());
    if (!result.issues.empty())
        return result;

    SimulationPlan plan;
    plan.m_outputOrder = outputs;
    for (int index = 0; index < outputs.size(); ++index)
        plan.m_stateSlots.insert(outputs[index], static_cast<StateSlot>(index));
    SimulationCompiler compiler(document, plan, std::move(outputProducers));
    if (!compiler.compile(result))
        return result;
    plan.m_settings = settings;
    plan.m_noiseSeed = noiseSeed;
    plan.m_outputOnly = outputOnly;
    plan.m_references = compiler.dependencies();
    const auto bindOrder = [&plan](const QVector<EntityId> &order) {
        QVector<StateSlot> bound;
        bound.reserve(order.size());
        for (const EntityId id : order)
            bound.push_back(plan.m_stateSlots.value(id));
        return bound;
    };
    plan.m_initializationOrder = bindOrder(topologicalOrder(initializationRoots, document, compiler.integralOwners(),
        compiler.initializationDependencies(), true, result));
    const QVector<EntityId> stockInitialization = topologicalOrder(stocks, document, compiler.integralOwners(),
        compiler.initializationDependencies(), true, result);
    for (EntityId id : stockInitialization) {
        const StateSlot slot = plan.m_stateSlots.value(id);
        if (!plan.m_initializationOrder.contains(slot))
            plan.m_initializationOrder.push_back(slot);
    }
    plan.m_evaluationOrder = bindOrder(topologicalOrder(runtimeRoots, document, compiler.integralOwners(),
        compiler.dependencies(), false, result));
    for (const ModelElement &element : document.model().elements()) {
        if (element.dimensions().isEmpty())
            continue;
        QVector<std::size_t> shape;
        for (const QString &name : element.dimensions()) {
            const Dimension *dimension = document.findDimension(name);
            if (!dimension) {
                addIssue(result, element.id(), "Unknown array dimension: " + name, "invalid-simulation-array-shape");
                continue;
            }
            shape.push_back(dimension->elements.size());
        }
        const std::size_t count = elementCount(shape);
        if (count == 0) {
            addIssue(result, element.id(), "Array shape is invalid or too large", "invalid-simulation-array-shape");
            continue;
        }
        plan.m_arrayLayouts.insert(element.id(), ArrayLayout(element.dimensions(), std::move(shape)));
    }
    for (EntityId stock : stocks) {
        StockFlows binding;
        binding.stock = stock;
        binding.stockSlot = plan.m_stateSlots.value(stock);
        QVector<EntityId> inflows;
        QVector<EntityId> outflows;
        for (const ModelElement &element : document.model().elements()) {
            if (element.kind() != ElementKind::Flow)
                continue;
            const FlowEndpoints endpoints = static_cast<const Flow &>(element).endpoints();
            if (endpoints.to == stock)
                inflows.push_back(element.id());
            if (endpoints.from == stock)
                outflows.push_back(element.id());
        }
        std::sort(inflows.begin(), inflows.end());
        std::sort(outflows.begin(), outflows.end());
        const auto appendFlow = [&](EntityId flow, bool subtract) {
            FlowRatePlan rate;
            rate.flow = plan.m_stateSlots.value(flow);
            rate.subtract = subtract;
            const auto stockLayout = plan.m_arrayLayouts.constFind(stock);
            const auto flowLayout = plan.m_arrayLayouts.constFind(flow);
            const bool stockArray = stockLayout != plan.m_arrayLayouts.constEnd();
            const bool flowArray = flowLayout != plan.m_arrayLayouts.constEnd();
            if (stockArray && flowArray) {
                rate.compatible = ArrayStorage::sameLayout(stockLayout->dimensions(), stockLayout->shape(),
                    flowLayout->dimensions(), flowLayout->shape(), ArrayStorage::Order::Canonical);
            } else if (!stockArray && flowArray) {
                rate.compatible = false;
            }
            binding.flows.push_back(std::move(rate));
        };
        for (EntityId flow : inflows)
            appendFlow(flow, false);
        for (EntityId flow : outflows)
            appendFlow(flow, true);
        plan.m_stockFlows.push_back(std::move(binding));
    }
    if (result.issues.empty())
        result.plan = std::move(plan);
    return result;
}

RunVariableInfo::RunVariableInfo(EntityId id, QString displayName, QString nameKey, QString unit, ElementKind kind, bool constant)
    : m_id(id)
    , m_displayName(std::move(displayName))
    , m_nameKey(std::move(nameKey))
    , m_unit(std::move(unit))
    , m_kind(kind)
    , m_constant(constant)
{
}

SimulationRun SimulationRun::withMetadata(SimulationRunMetadata metadata) const
{
    SimulationRun copy = *this;
    copy.m_id = metadata.id;
    copy.m_name = std::move(metadata.name);
    copy.m_modelRevision = metadata.modelRevision;
    copy.m_variables = std::move(metadata.variables);
    copy.m_causes = std::move(metadata.causes);
    return copy;
}

const RunVariableInfo *SimulationRun::variable(const QString &nameKey) const
{
    const auto found = std::find_if(m_variables.begin(), m_variables.end(), [&nameKey](const RunVariableInfo &variable) {
        return variable.nameKey() == nameKey;
    });
    return found == m_variables.end() ? nullptr : &*found;
}

const RunVariableInfo *SimulationRun::variable(EntityId id) const
{
    const auto slot = m_stateSlots.constFind(id);
    return slot != m_stateSlots.constEnd() && *slot < static_cast<StateSlot>(m_variables.size())
        ? &m_variables[*slot] : nullptr;
}

QVector<QString> SimulationRun::causes(const QString &nameKey) const
{
    const RunVariableInfo *dependent = variable(nameKey);
    QVector<QString> result;
    if (!dependent)
        return result;
    for (const EntityId id : causes(dependent->id())) {
        if (const RunVariableInfo *cause = variable(id))
            result.push_back(cause->nameKey());
    }
    return result;
}

QVector<double> SimulationRun::series(const QString &nameKey) const
{
    const RunVariableInfo *match = variable(nameKey);
    return match ? series(match->id()) : QVector<double> {};
}

QVector<ArrayValue> SimulationRun::arraySeries(const QString &nameKey) const
{
    const RunVariableInfo *match = variable(nameKey);
    return match ? arraySeries(match->id()) : QVector<ArrayValue> {};
}

QVector<double> SimulationRun::series(EntityId id) const
{
    const auto slot = m_stateSlots.constFind(id);
    return slot != m_stateSlots.constEnd() && *slot < static_cast<StateSlot>(m_histories.size())
        ? m_histories[*slot].scalar : QVector<double> {};
}

QVector<ArrayValue> SimulationRun::arraySeries(EntityId id) const
{
    const auto slot = m_stateSlots.constFind(id);
    if (slot == m_stateSlots.constEnd() || *slot >= static_cast<StateSlot>(m_histories.size()))
        return {};
    QVector<ArrayValue> result = m_histories[*slot].array;
    if (m_canonicalArrayStorage) {
        for (ArrayValue &array : result) {
            if (std::is_sorted(array.dimensions().begin(), array.dimensions().end()))
                continue;
            array = ArrayValue {array.dimensions(), array.shape(), ArrayStorage::logicalValues(
                array.values(), array.dimensions(), array.shape(), ArrayStorage::Order::Canonical)};
        }
    }
    return result;
}

SimulationRunner::SimulationRunner(const Document &document, const SimulationPlan &plan)
    : m_document(document)
    , m_plan(plan)
{
}

SimulationRun SimulationRunner::run(const Cancellation &cancelled)
{
#ifdef QDS_PROFILE_SIMULATION_TIMING
    SimulationProfileTimer runTimer(SimulationProfilePhase::Run);
    std::optional<SimulationProfileTimer> setupTimer;
    setupTimer.emplace(SimulationProfilePhase::Setup);
#endif
    SimulationRun run;
    run.m_settings = m_plan.settings();
    run.m_canonicalArrayStorage = true;
    run.m_stateSlots = m_plan.m_stateSlots;
    run.m_histories.resize(m_plan.m_outputOrder.size());
    for (const EntityId id : m_plan.m_outputOrder) {
        const auto *element = dynamic_cast<const ModelElement *>(m_document.find(id));
        if (element) {
            run.m_variables.push_back(RunVariableInfo(id, element->displayName(), element->nameKey(),
                element->unit(), element->kind(),
                element->kind() == ElementKind::Variable && isConstantFormula(element->equation())));
        }
    }

    EvaluationContext context;
    if (!context.valueArena.setLocalValueCapacity(m_plan.m_localValueCapacity)
        || !context.valueArena.configureGlobals(m_plan.m_outputOrder.size(), 3)) {
        run.m_status = SimulationRunStatus::Failed;
        run.m_issues.push_back({0, IssueSeverity::Error, "Cannot allocate simulation value storage",
            "simulation-value-allocation", {}});
        return run;
    }
    VariableState values {&context.valueArena, context.valueArena.globalBase(0)};
#ifdef QT_DEBUG
    values.initialized.fill(false, m_plan.m_outputOrder.size());
#endif
    DelayState delayState;
    CachedValueState cachedValueState;
    cachedValueState.values.resize(m_plan.m_cachedValueSlots);
    cachedValueState.initialized.fill(false, m_plan.m_cachedValueSlots);
    IntegratedStateState integratedState;
    integratedState.values.resize(m_plan.m_integratedStateSlots);
    integratedState.inputs.resize(m_plan.m_integratedStateSlots);
    integratedState.averageTimes.resize(m_plan.m_integratedStateSlots);
    integratedState.initialized.fill(false, m_plan.m_integratedStateSlots);
    delayState.levels.resize(m_plan.m_delaySlots);
    delayState.inputs.resize(m_plan.m_delaySlots);
    delayState.times.resize(m_plan.m_delaySlots);
    delayState.currentTimes.resize(m_plan.m_delaySlots);
    delayState.outputs.resize(m_plan.m_delaySlots);
    delayState.initialized.fill(false, m_plan.m_delaySlots);
    delayState.touched.fill(false, m_plan.m_delaySlots);
    delayState.outputValid.fill(false, m_plan.m_delaySlots);
    delayState.orders.fill(0, m_plan.m_delaySlots);
    delayState.pointers.fill(0, m_plan.m_delaySlots);
    for (const EntityId id : m_plan.m_outputOnly) {
        const StateSlot slot = m_plan.m_stateSlots.value(id);
        const auto layout = m_plan.m_arrayLayouts.constFind(id);
        if (layout == m_plan.m_arrayLayouts.constEnd()) {
            values.value(slot) = 0.0;
        } else {
            values.value(slot) = ArrayValue {layout->dimensions(), layout->shape(),
                QVector<double>(static_cast<int>(layout->count()), 0.0)};
        }
#ifdef QT_DEBUG
        values.initialized[slot] = true;
#endif
    }
    for (const DelayPlan &plan : m_plan.m_delays) {
        if (!plan.initializeOrder && plan.kind != DelayKind::Fixed) {
            for (std::size_t element = 0; element < plan.count; ++element)
                delayState.orders[plan.base + element] = plan.order;
        }
    }
    double currentTime = m_plan.settings().startTime();
    double evaluationTime = currentTime;
    const auto stopWithIssue = [&](SimulationRunStatus status, EntityId id, QString message, QString code,
                                SourceSpan span = {}) {
        run.m_status = status;
        run.m_endTime = currentTime;
        run.m_issues.push_back({id, status == SimulationRunStatus::Cancelled ? IssueSeverity::Warning : IssueSeverity::Error,
            std::move(message), std::move(code), span});
        return run;
    };
    context.arrayStorageOrder = ArrayStorage::Order::Canonical;
    context.randomStreams.setDefaultSeed(m_plan.m_noiseSeed);
    context.startTime = m_plan.settings().startTime();
    context.stopTime = m_plan.settings().stopTime();
    context.inputTime = currentTime;
    context.inputDt = m_plan.settings().dt();
    struct ExecutionContext {
        const Document &document;
        EvaluationContext &evaluation;
        VariableState *target;
        DelayState *delays;
    };
    ExecutionContext resolved {m_document, context, &values, &delayState};
    context.delayPlans = &m_plan.m_delays;
    context.delayLevels = &resolved.delays->levels;
    context.delayInputs = &resolved.delays->inputs;
    context.delayTimes = &resolved.delays->times;
    context.delayCurrentTimes = &resolved.delays->currentTimes;
    context.delayOutputs = &resolved.delays->outputs;
    context.delayOrders = &resolved.delays->orders;
    context.delayPointers = &resolved.delays->pointers;
    context.delayInitialized = &resolved.delays->initialized;
    context.delayTouched = &resolved.delays->touched;
    context.delayOutputValid = &resolved.delays->outputValid;
    context.cachedValuePlans = &m_plan.m_cachedValues;
    context.cachedValues = &cachedValueState.values;
    context.cachedValueInitialized = &cachedValueState.initialized;
    context.integratedStatePlans = &m_plan.m_integratedStates;
    context.integratedStateValues = &integratedState.values;
    context.integratedStateInputs = &integratedState.inputs;
    context.integratedStateAverageTimes = &integratedState.averageTimes;
    context.integratedStateInitialized = &integratedState.initialized;
    context.readDimension = [&resolved](const QString &name) {
        return resolved.document.findDimension(name);
    };
    context.readState = [&resolved](StateSlot slot) -> std::optional<Value> {
        if (slot >= resolved.target->arena->globalCount())
            return std::nullopt;
#ifdef QT_DEBUG
        Q_ASSERT(resolved.target->initialized[slot]);
#endif
        return resolved.target->value(slot);
    };
    context.writeStateSlot = [&resolved](StateSlot slot) -> Value * {
        if (slot >= resolved.target->arena->globalCount())
            return nullptr;
#ifdef QT_DEBUG
        Q_ASSERT(resolved.target->initialized[slot]);
#endif
        return &resolved.target->value(slot);
    };
    const auto selectState = [&](VariableState &target, DelayState &delays,
                               IntegratedStateState &integrated) {
        resolved.target = &target;
        resolved.delays = &delays;
        context.stateBase = target.base;
        context.integratedStateValues = &integrated.values;
        context.integratedStateInputs = &integrated.inputs;
        context.integratedStateAverageTimes = &integrated.averageTimes;
        context.integratedStateInitialized = &integrated.initialized;
        context.delayLevels = &delays.levels;
        context.delayInputs = &delays.inputs;
        context.delayTimes = &delays.times;
        context.delayCurrentTimes = &delays.currentTimes;
        context.delayOutputs = &delays.outputs;
        context.delayOrders = &delays.orders;
        context.delayInitialized = &delays.initialized;
        context.delayTouched = &delays.touched;
        context.delayOutputValid = &delays.outputValid;
    };
    const auto copyState = [](const VariableState &source, VariableState &target) {
        target.arena->copyGlobals(source.base, target.base);
#ifdef QT_DEBUG
        target.initialized = source.initialized;
#endif
    };
    const auto evaluate = [&](const QVector<StateSlot> &order, double time, double dt,
                            VariableState &target, DelayState &delays,
                            IntegratedStateState &integrated) -> std::optional<ModelIssue> {
#ifdef QDS_PROFILE_SIMULATION_TIMING
        std::optional<SimulationProfileTimer> profileTimer;
        if (!context.initialization)
            profileTimer.emplace(SimulationProfilePhase::Evaluation);
#endif
        evaluationTime = time;
        context.time = time;
        context.dt = dt;
        selectState(target, delays, integrated);
        delays.touched.fill(false);
        for (const StateSlot stateSlot : order) {
            const EntityId id = m_plan.m_outputOrder[stateSlot];
            const auto *element = dynamic_cast<const ModelElement *>(m_document.find(id));
            if (!element)
                return ModelIssue {id, IssueSeverity::Error, "Simulation variable no longer exists", "missing-simulation-variable", {}};
            const auto compiled = m_plan.m_formulas.find(id);
            if (compiled == m_plan.m_formulas.end())
                return ModelIssue {id, IssueSeverity::Error, "Simulation formula is not compiled", "missing-simulation-formula", {}};
            const FormulaNode *formula = compiled->second.formula.root();
            context.scope = {};
            if (element->dimensions().isEmpty()) {
                const EvaluationResult evaluated = evaluateFormula(formula, context);
                if (!evaluated.value)
                    return ModelIssue {id, IssueSeverity::Error, evaluated.error, "simulation-evaluation", evaluated.errorSpan};
                const auto *scalar = std::get_if<double>(&*evaluated.value);
                if (!scalar)
                    return ModelIssue {id, IssueSeverity::Error, "Simulation formula did not produce a scalar", "non-scalar-simulation-value", {}};
                double value = *scalar;
                if (element->lookup())
                    value = element->lookup()->evaluate(value);
                target.value(stateSlot) = value;
            } else {
                const auto layout = m_plan.m_arrayLayouts.constFind(id);
                if (layout == m_plan.m_arrayLayouts.constEnd())
                    return ModelIssue {id, IssueSeverity::Error, "Array shape is invalid or too large", "invalid-simulation-array-shape", {}};
                const std::size_t count = layout->count();
                ArrayValue output {layout->dimensions(), layout->shape(), QVector<double>(count)};
                if (compiled->second.elements.empty()) {
                    context.scope = {layout->dimensions(), QVector<std::size_t>(layout->shape().size(), 0),
                        element->nameKey()};
                    for (std::size_t flat = 0; flat < count; ++flat) {
                        const std::size_t physical = layout->physicalIndex(flat);
                        context.scope.elementIndex = physical;
                        const EvaluationResult evaluated = evaluateFormula(formula, context);
                        ModelIssue issue;
                        const auto value = evaluatedScalar(evaluated, element->dimensions(), context.scope.indices, id, issue);
                        if (!value)
                            return issue;
                        output.values()[physical] = *value;
                        advanceIndices(context.scope.indices, layout->shape());
                    }
                } else {
                    for (const CompiledArrayElementFormula &entry : compiled->second.elements) {
                        const auto flat = layout->physicalIndex(entry.indices);
                        if (!flat)
                            return ModelIssue {id, IssueSeverity::Error, "Array element index is invalid", "invalid-array-element-index", {}};
                        context.scope = {element->dimensions(), entry.indices, element->nameKey(), *flat};
                        const EvaluationResult evaluated = evaluateFormula(entry.formula.root(), context);
                        ModelIssue issue;
                        const auto value = evaluatedScalar(evaluated, element->dimensions(), entry.indices, id, issue);
                        if (!value)
                            return issue;
                        output.values()[*flat] = *value;
                    }
                }
                if (element->lookup()) {
                    for (double &value : output.values())
                        value = element->lookup()->evaluate(value);
                }
                target.value(stateSlot) = std::move(output);
            }
            if (!finiteValue(target.value(stateSlot)))
                return ModelIssue {id, IssueSeverity::Error, "Simulation formula produced a non-finite value", "non-finite-simulation-value", {}};
#ifdef QT_DEBUG
            target.initialized[stateSlot] = true;
#endif
        }
        return std::nullopt;
    };
    const auto forEachCachedValueCall = [&](const QVector<StateSlot> &order, CachedValueKind kind,
        const auto &action) -> std::optional<ModelIssue> {
        for (const StateSlot stateSlot : order) {
            const EntityId id = m_plan.m_outputOrder[stateSlot];
            const auto compiled = m_plan.m_formulas.find(id);
            if (compiled == m_plan.m_formulas.end())
                continue;
            const auto *element = dynamic_cast<const ModelElement *>(m_document.find(id));
            if (!element)
                continue;
            const auto &calls = kind == CachedValueKind::Previous
                ? compiled->second.formula.previousCalls() : compiled->second.formula.initialCalls();
            if (calls.isEmpty() && std::all_of(compiled->second.elements.begin(), compiled->second.elements.end(),
                    [](const CompiledArrayElementFormula &entry) { return entry.formula.previousCalls().isEmpty()
                        && entry.formula.initialCalls().isEmpty(); }))
                continue;
            const auto invoke = [&](const CompiledFormula &formula) -> std::optional<ModelIssue> {
                const auto &formulaCalls = kind == CachedValueKind::Previous
                    ? formula.previousCalls() : formula.initialCalls();
                for (const CachedValueNode *call : formulaCalls) {
                    if (const auto issue = action(call, element))
                        return *issue;
                }
                return std::nullopt;
            };
            context.scope = {};
            if (element->dimensions().isEmpty()) {
                if (const auto issue = invoke(compiled->second.formula))
                    return *issue;
                continue;
            }
            const auto layout = m_plan.m_arrayLayouts.constFind(id);
            if (layout == m_plan.m_arrayLayouts.constEnd())
                continue;
            if (compiled->second.elements.empty()) {
                context.scope = {layout->dimensions(), QVector<std::size_t>(layout->shape().size(), 0),
                    element->nameKey()};
                for (std::size_t flat = 0; flat < layout->count(); ++flat) {
                    context.scope.elementIndex = layout->physicalIndex(flat);
                    if (const auto issue = invoke(compiled->second.formula))
                        return *issue;
                    advanceIndices(context.scope.indices, layout->shape());
                }
            } else {
                for (const CompiledArrayElementFormula &entry : compiled->second.elements) {
                    const auto flat = layout->physicalIndex(entry.indices);
                    if (!flat) {
                        return ModelIssue {id, IssueSeverity::Error, "Array element index is invalid",
                            "invalid-array-element-index", {}};
                    }
                    context.scope = {element->dimensions(), entry.indices, element->nameKey(), *flat};
                    if (const auto issue = invoke(entry.formula))
                        return *issue;
                }
            }
        }
        return std::nullopt;
    };
    const auto initializeRemainingInitialCalls = [&]() -> std::optional<ModelIssue> {
        return forEachCachedValueCall(m_plan.m_initializationOrder, CachedValueKind::Initial,
            [&context](const CachedValueNode *call, const ModelElement *element) -> std::optional<ModelIssue> {
                const EvaluationResult initialized = evaluateFormula(call, context);
                if (!initialized.value) {
                    return ModelIssue {element->id(), IssueSeverity::Error, initialized.error,
                        "simulation-evaluation", initialized.errorSpan};
                }
                return std::nullopt;
            });
    };
    const auto advancePreviousValues = [&]() -> std::optional<ModelIssue> {
        return forEachCachedValueCall(m_plan.m_evaluationOrder, CachedValueKind::Previous,
            [&context](const CachedValueNode *call, const ModelElement *element) -> std::optional<ModelIssue> {
                const EvaluationResult input = evaluateFormula(call->argument(0), context);
                ModelIssue issue;
                const auto value = evaluatedScalar(input, element->dimensions(), context.scope.indices, element->id(), issue);
                if (!value)
                    return issue;
                const CachedValuePlan &plan = context.cachedValuePlans->at(call->state());
                const std::size_t slot = plan.base + context.scope.elementIndex;
                (*context.cachedValues)[slot] = *value;
                (*context.cachedValueInitialized)[slot] = true;
                return std::nullopt;
            });
    };
    const auto integratedRates = [&]() -> IntegratedRateResult {
        IntegratedRateResult result;
        result.values.fill(0.0, m_plan.m_integratedStateSlots);
        QVector<std::size_t> indices;
        for (const IntegratedStatePlan &plan : m_plan.m_integratedStates) {
            const auto *element = dynamic_cast<const ModelElement *>(m_document.find(plan.owner));
            if (!element) {
                result.issue = ModelIssue {plan.owner, IssueSeverity::Error,
                    "Integrated state variable no longer exists", "missing-simulation-variable", {}};
                return result;
            }
            const auto layout = m_plan.m_arrayLayouts.constFind(plan.owner);
            if (indices.size() != plan.dimensions.size())
                indices.fill(0, plan.dimensions.size());
            for (std::size_t logicalFlat = 0; logicalFlat < plan.count; ++logicalFlat) {
                const std::size_t flat = layout == m_plan.m_arrayLayouts.constEnd()
                    ? logicalFlat : layout->physicalIndex(logicalFlat);
                const std::size_t slot = plan.base + flat;
                context.scope = {plan.dimensions, indices, element->nameKey(), flat};
                double rate = 0.0;
                if (plan.call->integratedStateKind() == IntegratedStateKind::Integral) {
                    const EvaluationResult evaluated = evaluateFormula(plan.call->argument(0), context);
                    ModelIssue issue;
                    const auto value = evaluatedScalar(evaluated, plan.dimensions, indices, plan.owner, issue);
                    if (!value) {
                        result.issue = issue;
                        return result;
                    }
                    rate = *value;
                } else {
                    rate = (context.integratedStateInputs->at(slot) - context.integratedStateValues->at(slot))
                        / context.integratedStateAverageTimes->at(slot);
                }
                result.values[slot] = rate;
                advanceIndices(indices, plan.shape);
            }
        }
        return result;
    };
    const auto advanceIntegrated = [&](IntegratedStateState &state, VariableState &targets,
                                    double factor, const auto &rateFor) {
        for (const IntegratedStatePlan &plan : m_plan.m_integratedStates) {
            ArrayValue arrayOutput;
            if (plan.call->integratedStateKind() == IntegratedStateKind::Integral && plan.count > 1)
                arrayOutput = std::get<ArrayValue>(targets.value(plan.ownerSlot));
            for (std::size_t element = 0; element < plan.count; ++element) {
                const std::size_t slot = plan.base + element;
                const Value rate = rateFor(slot, state.values[slot]);
                state.values[slot] = std::get<double>(integratedValue(state.values[slot], rate, factor));
                if (plan.call->integratedStateKind() == IntegratedStateKind::Integral) {
                    if (plan.count == 1)
                        targets.value(plan.ownerSlot) = state.values[slot];
                    else
                        arrayOutput.values()[element] = state.values[slot];
                }
            }
            if (plan.call->integratedStateKind() == IntegratedStateKind::Integral && plan.count > 1)
                targets.value(plan.ownerSlot) = std::move(arrayOutput);
        }
    };
    const auto failEvaluation = [&](const ModelIssue &issue) {
        run.m_status = SimulationRunStatus::Failed;
        run.m_endTime = evaluationTime;
        run.m_issues.push_back(issue);
        return run;
    };

    if (cancelled && cancelled())
        return stopWithIssue(SimulationRunStatus::Cancelled, 0, "Simulation cancelled", "simulation-cancelled");
#ifdef QDS_PROFILE_SIMULATION_TIMING
    setupTimer.reset();
    {
        SimulationProfileTimer initializationTimer(SimulationProfilePhase::Initialization);
#endif
    context.initialization = true;
    std::optional<ModelIssue> initializationIssue = evaluate(
        m_plan.m_initializationOrder, currentTime, m_plan.settings().dt(), values, delayState, integratedState);
    if (!initializationIssue)
        initializationIssue = initializeRemainingInitialCalls();
    context.initialization = false;
    if (initializationIssue)
        return failEvaluation(*initializationIssue);
#ifdef QDS_PROFILE_SIMULATION_TIMING
    }
#endif

    const bool hasIntegratedValues = !m_plan.m_stockFlows.empty()
        || std::any_of(m_plan.m_integratedStates.begin(), m_plan.m_integratedStates.end(),
            [](const IntegratedStatePlan &plan) {
                return plan.call->integratedStateKind() == IntegratedStateKind::Integral;
            });
    double nextSave = m_plan.settings().startTime() + m_plan.settings().saveInterval();
    bool firstPoint = true;
    quint64 stepIndex = 0;
    const double timeTolerance = std::numeric_limits<double>::epsilon()
        * std::max(1.0, std::abs(m_plan.settings().stopTime())) * 16.0;
    while (true) {
        if (cancelled && cancelled())
            return stopWithIssue(SimulationRunStatus::Cancelled, 0, "Simulation cancelled", "simulation-cancelled");
        if (m_plan.settings().stopTime() - currentTime <= timeTolerance)
            currentTime = m_plan.settings().stopTime();
        const double remaining = m_plan.settings().stopTime() - currentTime;
        const double dt = remaining > 0.0 ? std::min(m_plan.settings().dt(), remaining) : m_plan.settings().dt();
        context.inputTime = currentTime;
        context.inputDt = dt;
        if (const auto issue = evaluate(m_plan.m_evaluationOrder, currentTime, dt, values, delayState, integratedState))
            return failEvaluation(*issue);
#ifdef QDS_PROFILE_SIMULATION_TIMING
        std::optional<SimulationProfileTimer> ratesTimer;
        ratesTimer.emplace(SimulationProfilePhase::Rates);
#endif
        DelayRateResult delayK1 = delayRates(m_plan.m_delays, delayState, DelayRateStage::ActualStep);
        if (delayK1.issue)
            return failEvaluation(*delayK1.issue);
        const IntegratedRateResult integratedK1 = integratedRates();
        if (integratedK1.issue)
            return failEvaluation(*integratedK1.issue);
#ifdef QDS_PROFILE_SIMULATION_TIMING
        ratesTimer.reset();
#endif

        if (firstPoint || currentTime + timeTolerance >= nextSave || remaining <= 0.0) {
#ifdef QDS_PROFILE_SIMULATION_TIMING
            SimulationProfileTimer historyTimer(SimulationProfilePhase::History);
#endif
            if (run.m_times.isEmpty() || run.m_times.back() != currentTime) {
                run.m_times.push_back(currentTime);
                for (int index = 0; index < m_plan.m_outputOrder.size(); ++index) {
                    const StateSlot slot = static_cast<StateSlot>(index);
                    const Value &value = values.value(slot);
                    if (const auto *scalar = std::get_if<double>(&value))
                        run.m_histories[slot].scalar.push_back(*scalar);
                    else
                        run.m_histories[slot].array.push_back(std::get<ArrayValue>(value));
                }
            }
            firstPoint = false;
            while (nextSave <= currentTime + timeTolerance)
                nextSave += m_plan.settings().saveInterval();
        }
        if (remaining <= 0.0)
            break;

#ifdef QDS_PROFILE_SIMULATION_TIMING
        {
            SimulationProfileTimer advanceTimer(SimulationProfilePhase::Advance);
#endif
        VariableState nextValues {values.arena, values.arena->globalBase(1)};
        if (hasIntegratedValues)
            copyState(values, nextValues);
        else
            nextValues.base = values.base;
        DelayState nextDelays = delayState;
        IntegratedStateState nextIntegrated = integratedState;
        if (m_plan.settings().integrationMethod() == IntegrationMethod::Euler) {
            const NetRateResult rates = netRates(m_plan.m_stockFlows, values);
            if (rates.issue)
                return failEvaluation(*rates.issue);
            for (const StockFlows &binding : m_plan.m_stockFlows)
                nextValues.value(binding.stockSlot) = integratedValue(values.value(binding.stockSlot), rates.values[binding.stockSlot], dt);
            advanceIntegrated(nextIntegrated, nextValues, dt,
                [&integratedK1](std::size_t slot, const Value &) { return integratedK1.values[slot]; });
            for (const DelayPlan &plan : m_plan.m_delays) {
                if (!hasDifferentialState(plan.kind))
                    continue;
                for (std::size_t element = 0; element < plan.count; ++element) {
                    const int order = delayState.orders[plan.base + element];
                    for (int level = 0; level < order; ++level) {
                        const std::size_t slot = plan.base + level * plan.count + element;
                        nextDelays.levels[slot] += delayK1.values[slot] * dt;
                    }
                }
            }
        } else {
            const NetRateResult k1 = netRates(m_plan.m_stockFlows, values);
            if (k1.issue)
                return failEvaluation(*k1.issue);
            VariableState stage {values.arena, values.arena->globalBase(2)};
            copyState(values, stage);
            DelayState stageDelays = delayState;
            IntegratedStateState stageIntegrated = integratedState;
            for (const StockFlows &binding : m_plan.m_stockFlows)
                stage.value(binding.stockSlot) = integratedValue(values.value(binding.stockSlot), k1.values[binding.stockSlot], dt / 2.0);
            advanceIntegrated(stageIntegrated, stage, dt / 2.0,
                [&integratedK1](std::size_t slot, const Value &) { return integratedK1.values[slot]; });
            advanceContinuousDelayStages(m_plan.m_delays, stageDelays, delayK1.values, dt / 2.0);
            if (const auto issue = evaluate(m_plan.m_evaluationOrder, currentTime + dt / 2.0, dt, stage, stageDelays,
                    stageIntegrated))
                return failEvaluation(*issue);
            DelayRateResult delayK2 = delayRates(m_plan.m_delays, stageDelays, DelayRateStage::Intermediate);
            if (delayK2.issue)
                return failEvaluation(*delayK2.issue);
            const IntegratedRateResult integratedK2 = integratedRates();
            if (integratedK2.issue)
                return failEvaluation(*integratedK2.issue);
            const NetRateResult k2 = netRates(m_plan.m_stockFlows, stage);
            if (k2.issue)
                return failEvaluation(*k2.issue);

            copyState(values, stage);
            stageDelays = delayState;
            stageIntegrated = integratedState;
            for (const StockFlows &binding : m_plan.m_stockFlows)
                stage.value(binding.stockSlot) = integratedValue(values.value(binding.stockSlot), k2.values[binding.stockSlot], dt / 2.0);
            advanceIntegrated(stageIntegrated, stage, dt / 2.0,
                [&integratedK2](std::size_t slot, const Value &) { return integratedK2.values[slot]; });
            advanceContinuousDelayStages(m_plan.m_delays, stageDelays, delayK2.values, dt / 2.0);
            if (const auto issue = evaluate(m_plan.m_evaluationOrder, currentTime + dt / 2.0, dt, stage, stageDelays,
                    stageIntegrated))
                return failEvaluation(*issue);
            DelayRateResult delayK3 = delayRates(m_plan.m_delays, stageDelays, DelayRateStage::Intermediate);
            if (delayK3.issue)
                return failEvaluation(*delayK3.issue);
            const IntegratedRateResult integratedK3 = integratedRates();
            if (integratedK3.issue)
                return failEvaluation(*integratedK3.issue);
            const NetRateResult k3 = netRates(m_plan.m_stockFlows, stage);
            if (k3.issue)
                return failEvaluation(*k3.issue);

            copyState(values, stage);
            stageDelays = delayState;
            stageIntegrated = integratedState;
            for (const StockFlows &binding : m_plan.m_stockFlows)
                stage.value(binding.stockSlot) = integratedValue(values.value(binding.stockSlot), k3.values[binding.stockSlot], dt);
            advanceIntegrated(stageIntegrated, stage, dt,
                [&integratedK3](std::size_t slot, const Value &) { return integratedK3.values[slot]; });
            advanceContinuousDelayStages(m_plan.m_delays, stageDelays, delayK3.values, dt);
            if (const auto issue = evaluate(m_plan.m_evaluationOrder, currentTime + dt, dt, stage, stageDelays,
                    stageIntegrated))
                return failEvaluation(*issue);
            DelayRateResult delayK4 = delayRates(m_plan.m_delays, stageDelays, DelayRateStage::Intermediate);
            if (delayK4.issue)
                return failEvaluation(*delayK4.issue);
            const IntegratedRateResult integratedK4 = integratedRates();
            if (integratedK4.issue)
                return failEvaluation(*integratedK4.issue);
            const NetRateResult k4 = netRates(m_plan.m_stockFlows, stage);
            if (k4.issue)
                return failEvaluation(*k4.issue);

            for (const StockFlows &binding : m_plan.m_stockFlows) {
                const Value rate = weightedRate(values.value(binding.stockSlot), k1.values[binding.stockSlot],
                    k2.values[binding.stockSlot], k3.values[binding.stockSlot], k4.values[binding.stockSlot], dt);
                nextValues.value(binding.stockSlot) = integratedValue(values.value(binding.stockSlot), rate, 1.0);
            }
            advanceIntegrated(nextIntegrated, nextValues, 1.0,
                [&](std::size_t slot, const Value &current) {
                    return weightedRate(current, integratedK1.values[slot], integratedK2.values[slot],
                        integratedK3.values[slot], integratedK4.values[slot], dt);
                });
            for (const DelayPlan &plan : m_plan.m_delays) {
                if (!hasDifferentialState(plan.kind))
                    continue;
                for (std::size_t element = 0; element < plan.count; ++element) {
                    const int order = delayState.orders[plan.base + element];
                    for (int stage = 0; stage < order; ++stage) {
                        const std::size_t slot = plan.base + stage * plan.count + element;
                        if (plan.discrete) {
                            nextDelays.levels[slot] += delayK1.values[slot] * dt;
                        } else {
                            nextDelays.levels[slot] += (delayK1.values[slot] + 2.0 * delayK2.values[slot]
                                + 2.0 * delayK3.values[slot] + delayK4.values[slot]) * dt / 6.0;
                        }
                    }
                }
            }
        }
        for (const StockFlows &binding : m_plan.m_stockFlows) {
            if (!finiteValue(nextValues.value(binding.stockSlot)))
                return stopWithIssue(SimulationRunStatus::Failed, binding.stock,
                    "Stock integration produced a non-finite value", "non-finite-simulation-value");
        }
        for (const double level : nextDelays.levels) {
            if (!std::isfinite(level))
                return stopWithIssue(SimulationRunStatus::Failed, 0,
                    "Delay integration produced a non-finite value", "non-finite-simulation-value");
        }
        for (const double value : nextIntegrated.values) {
            if (!std::isfinite(value))
                return stopWithIssue(SimulationRunStatus::Failed, 0,
                    "Integrated state produced a non-finite value", "non-finite-simulation-value");
        }
        advanceDelayOutputs(m_plan.m_delays, nextDelays);
        evaluationTime = currentTime;
        context.time = currentTime;
        context.dt = dt;
        selectState(values, delayState, integratedState);
        if (const auto issue = advancePreviousValues())
            return failEvaluation(*issue);
        if (hasIntegratedValues) {
            std::swap(values.base, nextValues.base);
#ifdef QT_DEBUG
            values.initialized.swap(nextValues.initialized);
#endif
        }
        delayState = std::move(nextDelays);
        integratedState = std::move(nextIntegrated);
#ifdef QDS_PROFILE_SIMULATION_TIMING
        }
#endif
        const double previousTime = currentTime;
        ++stepIndex;
        currentTime = std::min(m_plan.settings().stopTime(),
            m_plan.settings().startTime() + static_cast<double>(stepIndex) * m_plan.settings().dt());
        if (m_plan.settings().stopTime() - currentTime <= timeTolerance)
            currentTime = m_plan.settings().stopTime();
        if (dt <= 0.0 || currentTime == previousTime) {
            return stopWithIssue(SimulationRunStatus::Failed, 0, "Simulation time did not advance", "simulation-time-stalled");
        }
    }
    run.m_status = SimulationRunStatus::Completed;
    run.m_endTime = currentTime;
    return run;
}

} // namespace qds::core
