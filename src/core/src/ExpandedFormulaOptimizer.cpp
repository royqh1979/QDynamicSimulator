#include "ExpandedFormulaOptimizer.h"

#include <core/formula/Function.h>

#include <QSet>

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <utility>

namespace qds::core {

class ExpandedFormulaOptimizer
{
public:
    ExpandedFormulaOptimizer(ExpandedModel &model, const Document &document)
        : m_model(model)
    {
        for (const ModelElement &element : document.model().elements())
            m_originals.insert(element.id());
    }

    void run()
    {
        analyze();
        collectAliases();
        resolveAliases();
        if (!m_replacements.isEmpty()) {
            for (ExpandedVariable &variable : m_model.m_variables)
                rewriteVariable(variable);
            removeVariables(QSet<EntityId>(m_replacements.keyBegin(), m_replacements.keyEnd()));
            m_model.reindex();
        }

        m_dependencies.clear();
        m_referenceCounts.clear();
        m_lazyReferences.clear();
        m_replacements.clear();
        analyze();
        inlineSingleUse();
    }

private:
    void analyze()
    {
        for (const ExpandedVariable &variable : m_model.variables())
            analyzeVariable(variable);
    }

    void removeVariables(const QSet<EntityId> &removed)
    {
        auto &variables = m_model.m_variables;
        variables.erase(std::remove_if(variables.begin(), variables.end(), [&removed](const ExpandedVariable &variable) {
            return removed.contains(variable.id());
        }), variables.end());
    }

    void analyzeVariable(const ExpandedVariable &variable)
    {
        analyzeNode(variable.id(), variable.formula().root());
        analyzeNode(variable.id(), variable.initialFormula().root());
        for (const ArrayElementFormula &entry : variable.elementEquations())
            analyzeNode(variable.id(), entry.formula().root());
    }

    void analyzeNode(EntityId owner, const FormulaNode *node, bool eager = true)
    {
        if (!node)
            return;
        switch (node->kind()) {
        case FormulaNodeKind::Reference: {
            const auto *reference = static_cast<const ReferenceNode *>(node);
            if (const ExpandedVariable *target = m_model.findByName(reference->nameKey())) {
                m_dependencies[owner].insert(target->id());
                ++m_referenceCounts[target->id()];
                if (!eager)
                    m_lazyReferences.insert(target->id());
            }
            return;
        }
        case FormulaNodeKind::Unary:
            analyzeNode(owner, static_cast<const UnaryNode *>(node)->operand(), eager);
            return;
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            analyzeNode(owner, binary->left(), eager);
            const bool shortCircuit = binary->op() == BinaryOperator::And || binary->op() == BinaryOperator::Or;
            analyzeNode(owner, binary->right(), eager && !shortCircuit);
            return;
        }
        case FormulaNodeKind::Call: {
            const auto *call = static_cast<const CallNode *>(node);
            const FunctionSignature *signature = findFunctionSignature(call->nameKey());
            if (signature && signature->id == FunctionId::FindZero && call->argumentCount() > 1
                && call->argument(1)->kind() == FormulaNodeKind::Reference) {
                const auto *reference = static_cast<const ReferenceNode *>(call->argument(1));
                if (const ExpandedVariable *target = m_model.findByName(reference->nameKey()))
                    m_pinned.insert(target->id());
            }
            for (std::size_t position = 0; position < call->argumentCount(); ++position)
                analyzeNode(owner, call->argument(position), eager);
            for (std::size_t position = 0; position < call->outputCount(); ++position) {
                const FormulaNode *output = call->output(position);
                if (output->kind() != FormulaNodeKind::Reference)
                    continue;
                const auto *reference = static_cast<const ReferenceNode *>(output);
                if (const ExpandedVariable *target = m_model.findByName(reference->nameKey()))
                    m_pinned.insert(target->id());
            }
            return;
        }
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            analyzeNode(owner, conditional->condition(), eager);
            analyzeNode(owner, conditional->thenExpression(), false);
            analyzeNode(owner, conditional->elseExpression(), false);
            return;
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            analyzeNode(owner, subscript->target(), eager);
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                analyzeNode(owner, subscript->index(position), eager);
            return;
        }
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            analyzeNode(owner, range->begin(), eager);
            analyzeNode(owner, range->end(), eager);
            return;
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            for (std::size_t position = 0; position < literal->valueCount(); ++position)
                analyzeNode(owner, literal->value(position), eager);
            return;
        }
        case FormulaNodeKind::Number:
        case FormulaNodeKind::StringLiteral:
        case FormulaNodeKind::Wildcard:
        case FormulaNodeKind::DimensionPosition:
            return;
        }
    }

    void collectAliases()
    {
        for (const ExpandedVariable &variable : m_model.variables()) {
            if (m_originals.contains(variable.id()) || m_pinned.contains(variable.id())
                || !variable.formula().root() || variable.formula().root()->kind() != FormulaNodeKind::Reference)
                continue;
            const QSet<EntityId> dependencies = m_dependencies.value(variable.id());
            if (dependencies.size() == 1)
                m_aliases.insert(variable.id(), *dependencies.constBegin());
        }
    }

    void resolveAliases()
    {
        for (auto alias = m_aliases.constBegin(); alias != m_aliases.constEnd(); ++alias) {
            QSet<EntityId> path;
            EntityId target = alias.key();
            while (m_aliases.contains(target)) {
                if (path.contains(target)) {
                    target = 0;
                    break;
                }
                path.insert(target);
                target = m_aliases.value(target);
            }
            if (target && target != alias.key())
                m_replacements.insert(alias.key(), target);
        }
    }

    bool inlinePure(const FormulaNode *node) const
    {
        if (!node)
            return false;
        switch (node->kind()) {
        case FormulaNodeKind::Number:
        case FormulaNodeKind::Wildcard:
        case FormulaNodeKind::DimensionPosition:
            return true;
        case FormulaNodeKind::StringLiteral:
            return false;
        case FormulaNodeKind::Reference: {
            const auto *reference = static_cast<const ReferenceNode *>(node);
            const FunctionSignature *signature = findFunctionSignature(reference->nameKey());
            return !signature || signature->minArguments != 0 || signature->maxArguments != 0
                || signature->inlineSafe;
        }
        case FormulaNodeKind::Unary:
            return inlinePure(static_cast<const UnaryNode *>(node)->operand());
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            return inlinePure(binary->left()) && inlinePure(binary->right());
        }
        case FormulaNodeKind::Call: {
            const auto *call = static_cast<const CallNode *>(node);
            const FunctionSignature *signature = findFunctionSignature(call->nameKey());
            if (!signature || signature->stateKind != FunctionStateKind::None || call->outputCount() != 0
                || !signature->inlineSafe)
                return false;
            for (std::size_t position = 0; position < call->argumentCount(); ++position) {
                if (!inlinePure(call->argument(position)))
                    return false;
            }
            return true;
        }
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            return inlinePure(conditional->condition()) && inlinePure(conditional->thenExpression())
                && inlinePure(conditional->elseExpression());
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            if (!inlinePure(subscript->target()))
                return false;
            for (std::size_t position = 0; position < subscript->indexCount(); ++position) {
                if (!inlinePure(subscript->index(position)))
                    return false;
            }
            return true;
        }
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            return inlinePure(range->begin()) && inlinePure(range->end());
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            for (std::size_t position = 0; position < literal->valueCount(); ++position) {
                if (!inlinePure(literal->value(position)))
                    return false;
            }
            return true;
        }
        }
        return false;
    }

    bool visitAcyclicCandidate(EntityId id, const QSet<EntityId> &candidates, QHash<EntityId, int> &state) const
    {
        if (state.value(id) == 2)
            return true;
        if (state.value(id) == 1)
            return false;
        state[id] = 1;
        for (const EntityId dependency : m_dependencies.value(id)) {
            if (candidates.contains(dependency) && !visitAcyclicCandidate(dependency, candidates, state))
                return false;
        }
        state[id] = 2;
        return true;
    }

    bool acyclicCandidates(const QSet<EntityId> &candidates) const
    {
        QHash<EntityId, int> state;
        for (const EntityId id : candidates) {
            if (!visitAcyclicCandidate(id, candidates, state))
                return false;
        }
        return true;
    }

    void inlineSingleUse()
    {
        QSet<EntityId> candidates;
        for (const ExpandedVariable &variable : m_model.variables()) {
            if (m_originals.contains(variable.id()) || m_pinned.contains(variable.id())
                || !variable.formula().root() || m_referenceCounts.value(variable.id()) != 1
                || m_lazyReferences.contains(variable.id()) || !inlinePure(variable.formula().root()))
                continue;
            candidates.insert(variable.id());
        }
        if (candidates.isEmpty() || !acyclicCandidates(candidates))
            return;
        for (const EntityId id : candidates) {
            ExpandedVariable *producer = m_model.find(id);
            m_inlineFormulas.emplace(id, std::move(producer->m_formula));
        }
        for (ExpandedVariable &variable : m_model.m_variables)
            rewriteVariable(variable);
        removeVariables(candidates);
        m_model.reindex();
        m_inlineFormulas.clear();
    }

    void rewriteVariable(ExpandedVariable &variable)
    {
        variable.m_formula = rewriteFormula(variable.formula());
        variable.m_initialFormula = rewriteFormula(variable.initialFormula());
        for (ArrayElementFormula &entry : variable.m_elementEquations)
            entry = ArrayElementFormula(entry.indices(), rewriteFormula(entry.formula()));
    }

    Formula rewriteFormula(const Formula &source)
    {
        return Formula(source.source(), rewriteNode(source.root()), source.issues());
    }

    std::unique_ptr<FormulaNode> rewriteNode(const FormulaNode *node)
    {
        if (!node)
            return nullptr;
        switch (node->kind()) {
        case FormulaNodeKind::Number: {
            const auto *number = static_cast<const NumberNode *>(node);
            return std::make_unique<NumberNode>(number->value(), node->span());
        }
        case FormulaNodeKind::StringLiteral: {
            const auto *literal = static_cast<const StringLiteralNode *>(node);
            return std::make_unique<StringLiteralNode>(literal->value(), node->span());
        }
        case FormulaNodeKind::Reference: {
            const auto *reference = static_cast<const ReferenceNode *>(node);
            const ExpandedVariable *source = m_model.findByName(reference->nameKey());
            if (source) {
                const auto inlined = m_inlineFormulas.find(source->id());
                if (inlined != m_inlineFormulas.end() && inlined->second.root())
                    return rewriteNode(inlined->second.root());
            }
            const EntityId replacement = source ? m_replacements.value(source->id(), 0) : 0;
            if (const ExpandedVariable *target = replacement ? m_model.find(replacement) : nullptr)
                return std::make_unique<ReferenceNode>(target->nameKey(), node->span());
            return std::make_unique<ReferenceNode>(reference->nameKey(), node->span());
        }
        case FormulaNodeKind::Unary: {
            const auto *unary = static_cast<const UnaryNode *>(node);
            return std::make_unique<UnaryNode>(unary->op(), rewriteNode(unary->operand()), node->span());
        }
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            return std::make_unique<BinaryNode>(binary->op(), rewriteNode(binary->left()),
                rewriteNode(binary->right()), node->span());
        }
        case FormulaNodeKind::Call: {
            const auto *call = static_cast<const CallNode *>(node);
            std::vector<std::unique_ptr<FormulaNode>> arguments;
            std::vector<std::unique_ptr<FormulaNode>> outputs;
            arguments.reserve(call->argumentCount());
            outputs.reserve(call->outputCount());
            for (std::size_t position = 0; position < call->argumentCount(); ++position)
                arguments.push_back(rewriteNode(call->argument(position)));
            for (std::size_t position = 0; position < call->outputCount(); ++position)
                outputs.push_back(rewriteNode(call->output(position)));
            return std::make_unique<CallNode>(call->nameKey(), std::move(arguments), std::move(outputs), node->span());
        }
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            return std::make_unique<ConditionalNode>(rewriteNode(conditional->condition()),
                rewriteNode(conditional->thenExpression()), rewriteNode(conditional->elseExpression()), node->span());
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            std::vector<std::unique_ptr<FormulaNode>> indices;
            indices.reserve(subscript->indexCount());
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                indices.push_back(rewriteNode(subscript->index(position)));
            QVector<bool> reductions;
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                reductions.push_back(subscript->isReduction(position));
            return std::make_unique<SubscriptNode>(rewriteNode(subscript->target()), std::move(indices), node->span(),
                std::move(reductions));
        }
        case FormulaNodeKind::Wildcard:
            return std::make_unique<WildcardNode>(node->span());
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            return std::make_unique<RangeNode>(rewriteNode(range->begin()), rewriteNode(range->end()), node->span());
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
                values.push_back(rewriteNode(literal->value(position)));
            return std::make_unique<ArrayLiteralNode>(std::move(values), node->span());
        }
        }
        return nullptr;
    }

    ExpandedModel &m_model;
    QSet<EntityId> m_originals;
    QSet<EntityId> m_pinned;
    QHash<EntityId, QSet<EntityId>> m_dependencies;
    QHash<EntityId, int> m_referenceCounts;
    QSet<EntityId> m_lazyReferences;
    QHash<EntityId, EntityId> m_aliases;
    QHash<EntityId, EntityId> m_replacements;
    std::unordered_map<EntityId, Formula> m_inlineFormulas;
};

void optimizeExpandedModel(ExpandedModel &model, const Document &document)
{
    ExpandedFormulaOptimizer(model, document).run();
}

} // namespace qds::core
