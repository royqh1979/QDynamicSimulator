#include "ExpandedFormulaOptimizer.h"

#include <QSet>

#include <algorithm>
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
        for (const ExpandedVariable &variable : m_model.variables())
            analyzeVariable(variable);
        collectAliases();
        resolveAliases();
        if (m_replacements.isEmpty())
            return;
        for (ExpandedVariable &variable : m_model.m_variables)
            rewriteVariable(variable);
        auto &variables = m_model.m_variables;
        variables.erase(std::remove_if(variables.begin(), variables.end(), [this](const ExpandedVariable &variable) {
            return m_replacements.contains(variable.id());
        }), variables.end());
        m_model.reindex();
    }

private:
    void analyzeVariable(const ExpandedVariable &variable)
    {
        analyzeNode(variable.id(), variable.formula().root());
        analyzeNode(variable.id(), variable.initialFormula().root());
        for (const ArrayElementFormula &entry : variable.elementEquations())
            analyzeNode(variable.id(), entry.formula().root());
    }

    void analyzeNode(EntityId owner, const FormulaNode *node)
    {
        if (!node)
            return;
        switch (node->kind()) {
        case FormulaNodeKind::Reference: {
            const auto *reference = static_cast<const ReferenceNode *>(node);
            if (const ExpandedVariable *target = m_model.findByName(reference->nameKey())) {
                m_dependencies[owner].insert(target->id());
            }
            return;
        }
        case FormulaNodeKind::Unary:
            analyzeNode(owner, static_cast<const UnaryNode *>(node)->operand());
            return;
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            analyzeNode(owner, binary->left());
            analyzeNode(owner, binary->right());
            return;
        }
        case FormulaNodeKind::Call: {
            const auto *call = static_cast<const CallNode *>(node);
            for (std::size_t position = 0; position < call->argumentCount(); ++position)
                analyzeNode(owner, call->argument(position));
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
            analyzeNode(owner, conditional->condition());
            analyzeNode(owner, conditional->thenExpression());
            analyzeNode(owner, conditional->elseExpression());
            return;
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            analyzeNode(owner, subscript->target());
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                analyzeNode(owner, subscript->index(position));
            return;
        }
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            analyzeNode(owner, range->begin());
            analyzeNode(owner, range->end());
            return;
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            for (std::size_t position = 0; position < literal->valueCount(); ++position)
                analyzeNode(owner, literal->value(position));
            return;
        }
        case FormulaNodeKind::Number:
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
        case FormulaNodeKind::Reference: {
            const auto *reference = static_cast<const ReferenceNode *>(node);
            const ExpandedVariable *source = m_model.findByName(reference->nameKey());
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
            return std::make_unique<SubscriptNode>(rewriteNode(subscript->target()), std::move(indices), node->span());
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
    QHash<EntityId, EntityId> m_aliases;
    QHash<EntityId, EntityId> m_replacements;
};

void optimizeExpandedModel(ExpandedModel &model, const Document &document)
{
    ExpandedFormulaOptimizer(model, document).run();
}

} // namespace qds::core
