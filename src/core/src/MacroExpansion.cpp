#include <core/MacroExpansion.h>

#include <core/Identifier.h>
#include <core/formula/Function.h>

#include <QSet>

#include <algorithm>
#include <utility>

namespace qds::core {

ExpandedVariable *ExpandedModel::find(EntityId id)
{
    const int index = m_idIndex.value(id, -1);
    return index >= 0 && index < m_variables.size() ? &m_variables[index] : nullptr;
}

const ExpandedVariable *ExpandedModel::find(EntityId id) const
{
    const int index = m_idIndex.value(id, -1);
    return index >= 0 && index < m_variables.size() ? &m_variables[index] : nullptr;
}

const ExpandedVariable *ExpandedModel::findByName(const QString &nameKey) const
{
    const int index = m_nameIndex.value(nameKey, -1);
    return index >= 0 && index < m_variables.size() ? &m_variables[index] : nullptr;
}

const Dimension *ExpandedModel::findDimension(const QString &nameKey) const
{
    for (const Dimension &dimension : m_dimensions) {
        if (dimension.nameKey == nameKey)
            return &dimension;
    }
    return nullptr;
}

void ExpandedModel::reindex()
{
    m_idIndex.clear();
    m_nameIndex.clear();
    for (int index = 0; index < m_variables.size(); ++index) {
        m_idIndex.insert(m_variables[index].id(), index);
        m_nameIndex.insert(m_variables[index].nameKey(), index);
    }
}

void addIssue(MacroExpansionResult &result, EntityId owner, const QString &message, const QString &code,
    SourceSpan span = {})
{
    result.issues.push_back({owner, IssueSeverity::Error, message, code, span});
}

QString signatureKey(const MacroSignature &signature)
{
    return signature.nameKey + '/' + QString::number(signature.parameterCount) + '/'
        + QString::number(signature.outputCount);
}

struct ExpansionContext {
    QHash<QString, EntityId> locals;
    QHash<QString, QString> writableTargets;
};

class MacroExpander
{
public:
    MacroExpander(const Document &document, MacroExpansionResult &result)
        : m_document(document)
        , m_result(result)
    {
        m_model.m_dimensions = document.dimensions();
        for (const ModelElement &element : document.model().elements())
            appendOriginal(element);
        m_model.reindex();
        int index = 0;
        for (const ModelElement &element : document.model().elements())
            expandOriginal(element, m_model.m_variables[index++]);
    }

    ExpandedModel takeModel() { return std::move(m_model); }

    Formula expandFormula(const Formula &source, const ExpansionContext &context)
    {
        return Formula(source.source(), expandNode(source.root(), context), source.issues());
    }

    bool failed() const { return m_failed; }

private:
    ExpandedVariable &appendVariable(const QString &displayName, ElementKind kind = ElementKind::Variable,
        EntityId id = 0, QString nameKey = {})
    {
        ExpandedVariable variable;
        variable.m_id = id ? id : m_nextId++;
        variable.m_kind = kind;
        variable.m_displayName = displayName;
        variable.m_nameKey = nameKey.isEmpty() ? normalizeIdentifier(displayName) : std::move(nameKey);
        m_model.m_variables.emplace_back(std::move(variable));
        const int index = static_cast<int>(m_model.m_variables.size() - 1);
        const ExpandedVariable &appended = m_model.m_variables.back();
        m_model.m_idIndex.insert(appended.id(), index);
        m_model.m_nameIndex.insert(appended.nameKey(), index);
        return m_model.m_variables.back();
    }

    void appendOriginal(const ModelElement &element)
    {
        ExpandedVariable &variable = appendVariable(element.displayName(), element.kind(), element.id(), element.nameKey());
        m_nextId = std::max(m_nextId, element.id() + 1);
        variable.m_unit = element.unit();
        variable.m_lookup = element.lookup();
        if (element.kind() == ElementKind::Flow)
            variable.m_flowEndpoints = static_cast<const Flow &>(element).endpoints();
        if (const auto *data = dynamic_cast<const DataVariable *>(&element)) {
            variable.m_interpolationMode = data->interpolationMode();
            variable.m_rawSeries = data->rawSeries();
        }
    }

    void expandOriginal(const ModelElement &element, ExpandedVariable &variable)
    {
        const EntityId id = variable.id();
        const bool outputTarget = m_outputTargets.contains(id);
        if (outputTarget && (element.formula().root() || !element.elementEquations().empty())) {
            addIssue(m_result, id, "Output variable has multiple producers", "duplicate-output-producer",
                element.formula().root() ? element.formula().root()->span() : SourceSpan {});
            m_failed = true;
            return;
        }
        if (!outputTarget) {
            Formula formula = expandFormula(element.formula(), {});
            m_model.find(id)->m_formula = std::move(formula);
        }
        if (element.kind() == ElementKind::Stock) {
            Formula initial = expandFormula(static_cast<const Stock &>(element).initialFormula(),
                {});
            m_model.find(id)->m_initialFormula = std::move(initial);
        }
        std::vector<ArrayElementFormula> entries;
        entries.reserve(element.elementEquations().size());
        for (const ArrayElementFormula &entry : element.elementEquations()) {
            entries.push_back(ArrayElementFormula(entry.indices(),
                expandFormula(entry.formula(), {})));
        }
        m_model.find(id)->m_elementEquations = std::move(entries);
    }

    std::unique_ptr<FormulaNode> reference(const ExpandedVariable &variable, SourceSpan span)
    {
        return std::make_unique<ReferenceNode>(variable.nameKey(), span);
    }

    std::unique_ptr<FormulaNode> expandNode(const FormulaNode *node, const ExpansionContext &context)
    {
        if (!node || m_failed)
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
            const auto *source = static_cast<const ReferenceNode *>(node);
            const auto local = context.locals.constFind(source->nameKey());
            if (local != context.locals.constEnd()) {
                const ExpandedVariable *variable = m_model.find(*local);
                return reference(*variable, source->span());
            }
            return std::make_unique<ReferenceNode>(source->nameKey(), source->span());
        }
        case FormulaNodeKind::Unary: {
            const auto *unary = static_cast<const UnaryNode *>(node);
            return std::make_unique<UnaryNode>(unary->op(), expandNode(unary->operand(), context), node->span());
        }
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            return std::make_unique<BinaryNode>(binary->op(), expandNode(binary->left(), context),
                expandNode(binary->right(), context), node->span());
        }
        case FormulaNodeKind::Call:
            return expandCall(*static_cast<const CallNode *>(node), context);
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            return std::make_unique<ConditionalNode>(expandNode(conditional->condition(), context),
                expandNode(conditional->thenExpression(), context), expandNode(conditional->elseExpression(), context),
                node->span());
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            std::vector<std::unique_ptr<FormulaNode>> indices;
            indices.reserve(subscript->indexCount());
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                indices.push_back(expandNode(subscript->index(position), context));
            QVector<bool> reductions;
            for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                reductions.push_back(subscript->isReduction(position));
            return std::make_unique<SubscriptNode>(expandNode(subscript->target(), context), std::move(indices),
                node->span(), std::move(reductions));
        }
        case FormulaNodeKind::Wildcard:
            return std::make_unique<WildcardNode>(node->span());
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            return std::make_unique<RangeNode>(expandNode(range->begin(), context), expandNode(range->end(), context),
                node->span());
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
                values.push_back(expandNode(literal->value(position), context));
            return std::make_unique<ArrayLiteralNode>(std::move(values), node->span());
        }
        }
        return nullptr;
    }

    QString writableTargetName(const FormulaNode *node, const ExpansionContext &context) const
    {
        if (!node || node->kind() != FormulaNodeKind::Reference)
            return {};
        const auto *reference = static_cast<const ReferenceNode *>(node);
        const auto alias = context.writableTargets.constFind(reference->nameKey());
        if (alias != context.writableTargets.constEnd())
            return alias.value();
        if (context.locals.contains(reference->nameKey()))
            return {};
        return reference->nameKey();
    }

    std::unique_ptr<FormulaNode> expandArrayShiftTarget(const FormulaNode *node, const ExpansionContext &context)
    {
        if (node && node->kind() == FormulaNodeKind::Reference) {
            const QString target = writableTargetName(node, context);
            if (!target.isEmpty())
                return std::make_unique<ReferenceNode>(target, node->span());
        }
        if (node && node->kind() == FormulaNodeKind::Subscript) {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            const QString target = writableTargetName(subscript->target(), context);
            if (!target.isEmpty()) {
                std::vector<std::unique_ptr<FormulaNode>> indices;
                indices.reserve(subscript->indexCount());
                for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                    indices.push_back(expandNode(subscript->index(position), context));
                QVector<bool> reductions;
                for (std::size_t position = 0; position < subscript->indexCount(); ++position)
                    reductions.push_back(subscript->isReduction(position));
                return std::make_unique<SubscriptNode>(std::make_unique<ReferenceNode>(target, subscript->target()->span()),
                    std::move(indices), node->span(), std::move(reductions));
            }
        }
        return expandNode(node, context);
    }

    std::unique_ptr<FormulaNode> expandCall(const CallNode &node, const ExpansionContext &context)
    {
        const MacroDefinition *macro = m_document.findMacro(node.nameKey(), int(node.argumentCount()),
            1 + int(node.outputCount()));
        if (!macro) {
            std::vector<std::unique_ptr<FormulaNode>> arguments;
            std::vector<std::unique_ptr<FormulaNode>> outputs;
            arguments.reserve(node.argumentCount());
            outputs.reserve(node.outputCount());
            const FunctionSignature *signature = findFunctionSignature(node.nameKey());
            for (std::size_t position = 0; position < node.argumentCount(); ++position) {
                if (position == 0 && signature && signature->stateKind == FunctionStateKind::ArrayShift)
                    arguments.push_back(expandArrayShiftTarget(node.argument(position), context));
                else
                    arguments.push_back(expandNode(node.argument(position), context));
            }
            for (std::size_t position = 0; position < node.outputCount(); ++position)
                outputs.push_back(expandNode(node.output(position), context));
            return std::make_unique<CallNode>(node.nameKey(), std::move(arguments), std::move(outputs), node.span());
        }
        const QString key = signatureKey(macro->signature());
        if (m_expanding.contains(key)) {
            addIssue(m_result, 0, "Recursive macro is not supported: " + macro->displayName(), "recursive-macro",
                node.span());
            m_failed = true;
            return nullptr;
        }

        m_expanding.insert(key);
        const QString prefix = '#' + QString::number(m_nextInstance++) + '>';
        ExpansionContext instance;
        for (std::size_t position = 0; position < macro->parameters().size(); ++position) {
            const MacroParameter &parameter = macro->parameters()[position];
            ExpandedVariable &variable = appendVariable(prefix + parameter.displayName());
            const EntityId id = variable.id();
            if (position < node.argumentCount()) {
                const QString writableTarget = writableTargetName(node.argument(position), context);
                if (!writableTarget.isEmpty())
                    instance.writableTargets.insert(parameter.nameKey(), writableTarget);
                Formula argument {QString(), expandNode(node.argument(position), context), {}};
                m_model.find(id)->m_formula = std::move(argument);
            } else {
                Formula defaultFormula = expandFormula(parameter.defaultFormula(), instance);
                m_model.find(id)->m_formula = std::move(defaultFormula);
            }
            instance.locals.insert(parameter.nameKey(), id);
        }
        for (const MacroEquation &equation : macro->equations()) {
            ExpandedVariable &variable = appendVariable(prefix + equation.displayName());
            instance.locals.insert(equation.nameKey(), variable.id());
            if (equation.nameKey() == macro->nameKey())
                instance.locals.insert(QStringLiteral("$main"), variable.id());
        }
        for (const MacroEquation &equation : macro->equations()) {
            const EntityId id = instance.locals.value(equation.nameKey());
            if (m_outputTargets.contains(id)) {
                addIssue(m_result, id, "Macro output is written more than once: " + equation.displayName(),
                    "duplicate-output-write", equation.formula().root() ? equation.formula().root()->span() : SourceSpan {});
                m_failed = true;
                return nullptr;
            }
            Formula formula = expandFormula(equation.formula(), instance);
            m_model.find(id)->m_formula = std::move(formula);
        }
        for (std::size_t position = 0; position < node.outputCount(); ++position) {
            const FormulaNode *output = node.output(position);
            if (output->kind() != FormulaNodeKind::Reference) {
                addIssue(m_result, 0, "Output argument must be an assignable reference", "invalid-output-target",
                    output->span());
                m_failed = true;
                return nullptr;
            }
            const auto *target = static_cast<const ReferenceNode *>(output);
            if (target->nameKey() == macro->nameKey()) {
                addIssue(m_result, 0, "Output argument must be a writable macro local", "invalid-output-target",
                    target->span());
                m_failed = true;
                return nullptr;
            }
            const MacroOutput &outputDefinition = macro->outputs()[position];
            const EntityId produced = instance.locals.value(outputDefinition.nameKey());
            if (m_outputTargets.contains(produced)) {
                addIssue(m_result, produced, "Macro output is written more than once: "
                    + outputDefinition.displayName(), "duplicate-output-write", output->span());
                m_failed = true;
                return nullptr;
            }
            EntityId targetId = context.locals.value(target->nameKey());
            if (!targetId) {
                if (const ExpandedVariable *model = m_model.findByName(target->nameKey()))
                    targetId = model->id();
            }
            if (!targetId) {
                addIssue(m_result, 0, "Unknown output argument: " + target->nameKey(), "invalid-output-target",
                    target->span());
                m_failed = true;
                return nullptr;
            }
            if (m_outputTargets.contains(targetId)) {
                addIssue(m_result, targetId, "Output variable has multiple producers", "duplicate-output-producer",
                    target->span());
                m_failed = true;
                return nullptr;
            }
            m_outputTargets.insert(targetId, produced);
            Formula targetFormula({}, reference(*m_model.find(produced), target->span()), {});
            m_model.find(targetId)->m_formula = std::move(targetFormula);
        }
        m_expanding.remove(key);
        return reference(*m_model.find(instance.locals.value(QStringLiteral("$main"))), node.span());
    }

    const Document &m_document;
    MacroExpansionResult &m_result;
    ExpandedModel m_model;
    QSet<QString> m_expanding;
    QHash<EntityId, EntityId> m_outputTargets;
    EntityId m_nextId = 1;
    quint64 m_nextInstance = 1;
    bool m_failed = false;
};

MacroExpansionResult expandSimulationModel(const Document &document)
{
    MacroExpansionResult result;
    MacroExpander expander(document, result);
    if (!expander.failed())
        result.model = expander.takeModel();
    return result;
}

} // namespace qds::core
