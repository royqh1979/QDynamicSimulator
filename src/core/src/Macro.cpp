#include <core/Macro.h>

#include <QHash>
#include <QSet>

#include <functional>
#include <queue>

namespace qds::core {
namespace {

void collectReferences(const FormulaNode *node, QSet<QString> &references)
{
    if (!node)
        return;
    switch (node->kind()) {
    case FormulaNodeKind::Reference:
        references.insert(static_cast<const ReferenceNode *>(node)->nameKey());
        return;
    case FormulaNodeKind::Unary:
        collectReferences(static_cast<const UnaryNode *>(node)->operand(), references);
        return;
    case FormulaNodeKind::Binary: {
        const auto *binary = static_cast<const BinaryNode *>(node);
        collectReferences(binary->left(), references);
        collectReferences(binary->right(), references);
        return;
    }
    case FormulaNodeKind::Call: {
        const auto *call = static_cast<const CallNode *>(node);
        for (std::size_t index = 0; index < call->argumentCount(); ++index)
            collectReferences(call->argument(index), references);
        return;
    }
    case FormulaNodeKind::Conditional: {
        const auto *conditional = static_cast<const ConditionalNode *>(node);
        collectReferences(conditional->condition(), references);
        collectReferences(conditional->thenExpression(), references);
        collectReferences(conditional->elseExpression(), references);
        return;
    }
    case FormulaNodeKind::Subscript: {
        const auto *subscript = static_cast<const SubscriptNode *>(node);
        collectReferences(subscript->target(), references);
        for (std::size_t index = 0; index < subscript->indexCount(); ++index)
            collectReferences(subscript->index(index), references);
        return;
    }
    case FormulaNodeKind::Range: {
        const auto *range = static_cast<const RangeNode *>(node);
        collectReferences(range->begin(), references);
        collectReferences(range->end(), references);
        return;
    }
    case FormulaNodeKind::ArrayLiteral: {
        const auto *literal = static_cast<const ArrayLiteralNode *>(node);
        for (std::size_t index = 0; index < literal->valueCount(); ++index)
            collectReferences(literal->value(index), references);
        return;
    }
    case FormulaNodeKind::Number:
    case FormulaNodeKind::StringLiteral:
    case FormulaNodeKind::Wildcard:
    case FormulaNodeKind::DimensionPosition:
        return;
    }
}

} // namespace

MacroExecutionOrder macroExecutionOrder(const MacroDefinition &definition)
{
    const auto &equations = definition.equations();
    QHash<QString, std::size_t> localDefinitions;
    for (std::size_t index = 0; index < equations.size(); ++index)
        localDefinitions.insert(equations[index].nameKey(), index);
    QVector<QVector<std::size_t>> dependents(equations.size());
    QVector<int> indegree(equations.size(), 0);
    for (std::size_t index = 0; index < equations.size(); ++index) {
        QSet<QString> references;
        collectReferences(equations[index].formula().root(), references);
        QSet<std::size_t> dependencies;
        for (const QString &name : references) {
            const auto dependency = localDefinitions.constFind(name);
            if (dependency != localDefinitions.constEnd())
                dependencies.insert(*dependency);
        }
        indegree[index] = dependencies.size();
        for (const std::size_t dependency : dependencies)
            dependents[dependency].push_back(index);
    }
    std::priority_queue<std::size_t, QVector<std::size_t>, std::greater<std::size_t>> ready;
    for (std::size_t index = 0; index < indegree.size(); ++index) {
        if (indegree[index] == 0)
            ready.push(index);
    }
    MacroExecutionOrder result;
    while (!ready.empty()) {
        const std::size_t index = ready.top();
        ready.pop();
        result.equations.push_back(index);
        for (const std::size_t dependent : dependents[index]) {
            if (--indegree[dependent] == 0)
                ready.push(dependent);
        }
    }
    result.acyclic = result.equations.size() == equations.size();
    return result;
}

} // namespace qds::core
