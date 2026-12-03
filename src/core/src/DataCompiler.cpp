#include "DataCompiler.h"

#include <core/formula/Evaluation.h>
#include <core/formula/Function.h>

#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <variant>

namespace qds::core {
namespace {

bool isWholeSeriesFunction(FunctionId id)
{
    return id == FunctionId::XIfMissing || id == FunctionId::TimeShift
        || id == FunctionId::Cumulate || id == FunctionId::CumulateF;
}

bool isExternalDataFormula(const Formula &formula)
{
    const auto *call = formula.root() && formula.root()->kind() == FormulaNodeKind::Call
        ? static_cast<const CallNode *>(formula.root()) : nullptr;
    const FunctionSignature *signature = call ? findFunctionSignature(call->nameKey()) : nullptr;
    return signature && isExternalDataFunction(signature->id);
}

bool isTimeOrRandomFunction(FunctionId id)
{
    switch (id) {
    case FunctionId::Exprnd:
    case FunctionId::Lognormal:
    case FunctionId::Normal:
    case FunctionId::Poisson:
    case FunctionId::Random:
    case FunctionId::Pulse:
    case FunctionId::VensimPulse:
    case FunctionId::PulseTrain:
    case FunctionId::Ramp:
    case FunctionId::Step:
    case FunctionId::Dt:
    case FunctionId::StartTime:
    case FunctionId::StopTime:
    case FunctionId::Time:
    case FunctionId::ActiveInitial:
        return true;
    default:
        return false;
    }
}

bool addDataValues(const Value &left, const Value &right, Value &output)
{
    if (const auto *lhs = std::get_if<double>(&left)) {
        const auto *rhs = std::get_if<double>(&right);
        if (!rhs)
            return false;
        output = *lhs + *rhs;
        return true;
    }
    const ArrayValue &lhs = std::get<ArrayValue>(left);
    const ArrayValue &rhs = std::get<ArrayValue>(right);
    if (lhs.dimensions() != rhs.dimensions() || lhs.shape() != rhs.shape())
        return false;
    QVector<double> values(lhs.values().size());
    for (int index = 0; index < values.size(); ++index)
        values[index] = lhs.values()[index] + rhs.values()[index];
    output = ArrayValue {lhs.dimensions(), lhs.shape(), std::move(values)};
    return true;
}

class DataCompiler
{
public:
    DataCompiler(const Document &document, const QHash<EntityId, DataSeries> *externalSeries)
        : m_document(document)
        , m_externalSeries(externalSeries)
    {
    }

    DataCompilationResult run()
    {
        for (const ModelElement &element : m_document.model().elements()) {
            if (element.kind() != ElementKind::Data)
                continue;
            const auto *data = static_cast<const DataVariable *>(&element);
            bool valid = collectFormula(data->formula(), data->id());
            if (isExternalDataFormula(data->formula()) && !data->elementEquations().empty()) {
                addIssue(data->id(), "External Data must be an apply-to-all equation", "invalid-data-placement",
                    data->formula().root()->span());
                valid = false;
            }
            for (const ArrayElementFormula &entry : data->elementEquations())
                valid = collectFormula(entry.formula(), data->id()) && valid;
            if (!valid)
                m_failed = true;
        }
        if (m_failed)
            return std::move(m_result);
        for (const ModelElement &element : m_document.model().elements()) {
            if (element.kind() == ElementKind::Data && !visit(element.id()))
                break;
        }
        return std::move(m_result);
    }

private:
    void addIssue(EntityId owner, const QString &message, const QString &code, SourceSpan span = {})
    {
        m_result.issues.push_back({owner, IssueSeverity::Error, message, code, span});
        m_failed = true;
    }

    bool collectFormula(const Formula &formula, EntityId owner)
    {
        for (const FormulaIssue &issue : formula.issues())
            addIssue(owner, issue.message, "invalid-data-formula", issue.span);
        if (!formula.root())
            return formula.issues().isEmpty();
        if (isExternalDataFormula(formula))
            return true;
        QSet<EntityId> dependencies;
        return collectNode(formula.root(), formula.root(), owner, dependencies);
    }

    bool collectNode(const FormulaNode *node, const FormulaNode *root, EntityId owner, QSet<EntityId> &dependencies)
    {
        if (!node)
            return false;
        switch (node->kind()) {
        case FormulaNodeKind::StringLiteral:
            addIssue(owner, "String literal requires an external Data function", "invalid-data-string", node->span());
            return false;
        case FormulaNodeKind::Number:
        case FormulaNodeKind::Wildcard:
        case FormulaNodeKind::DimensionPosition:
            return true;
        case FormulaNodeKind::Reference:
            return collectReference(*static_cast<const ReferenceNode *>(node), owner, dependencies);
        case FormulaNodeKind::Unary:
            return collectNode(static_cast<const UnaryNode *>(node)->operand(), root, owner, dependencies);
        case FormulaNodeKind::Binary: {
            const auto *binary = static_cast<const BinaryNode *>(node);
            return collectNode(binary->left(), root, owner, dependencies)
                && collectNode(binary->right(), root, owner, dependencies);
        }
        case FormulaNodeKind::Conditional: {
            const auto *conditional = static_cast<const ConditionalNode *>(node);
            return collectNode(conditional->condition(), root, owner, dependencies)
                && collectNode(conditional->thenExpression(), root, owner, dependencies)
                && collectNode(conditional->elseExpression(), root, owner, dependencies);
        }
        case FormulaNodeKind::Subscript: {
            const auto *subscript = static_cast<const SubscriptNode *>(node);
            bool valid = collectNode(subscript->target(), root, owner, dependencies);
            for (std::size_t index = 0; index < subscript->indexCount(); ++index)
                valid = collectNode(subscript->index(index), root, owner, dependencies) && valid;
            return valid;
        }
        case FormulaNodeKind::Range: {
            const auto *range = static_cast<const RangeNode *>(node);
            return collectNode(range->begin(), root, owner, dependencies)
                && collectNode(range->end(), root, owner, dependencies);
        }
        case FormulaNodeKind::ArrayLiteral: {
            const auto *literal = static_cast<const ArrayLiteralNode *>(node);
            bool valid = true;
            for (std::size_t index = 0; index < literal->valueCount(); ++index)
                valid = collectNode(literal->value(index), root, owner, dependencies) && valid;
            return valid;
        }
        case FormulaNodeKind::Call:
            return collectCall(*static_cast<const CallNode *>(node), root, owner, dependencies);
        }
        return false;
    }

    bool collectReference(const ReferenceNode &reference, EntityId owner, QSet<EntityId> &dependencies)
    {
        const QString &name = reference.nameKey();
        if (const FunctionSignature *signature = findFunctionSignature(name);
            signature && (isTimeOrRandomFunction(signature->id) || signature->id == FunctionId::Self)) {
            addIssue(owner, "Reference is not valid in a Data equation: " + name, "invalid-data-reference", reference.span());
            return false;
        }
        if (m_document.findDimension(name))
            return true;
        const int separator = name.indexOf('.');
        if (separator >= 0) {
            const Dimension *dimension = m_document.findDimension(name.left(separator));
            if (dimension && dimension->findElement(name.mid(separator + 1)))
                return true;
        }
        const ModelElement *model = m_document.findByName(name);
        if (!model) {
            addIssue(owner, "Undefined Data reference: " + name, "undefined-data-reference", reference.span());
            return false;
        }
        if (model->kind() == ElementKind::Data) {
            dependencies.insert(model->id());
            m_dependencies[owner].insert(model->id());
            return true;
        }
        if (model->kind() == ElementKind::Variable && m_document.isConstantLiteralVariable(model->id()))
            return true;
        addIssue(owner, "Data equations can only reference Data and numeric constants: " + model->displayName(),
            "invalid-data-reference", reference.span());
        return false;
    }

    bool collectCall(const CallNode &call, const FormulaNode *root, EntityId owner, QSet<EntityId> &dependencies)
    {
        const FunctionSignature *signature = findFunctionSignature(call.nameKey());
        if (!signature) {
            const ModelElement *lookup = m_document.findByName(call.nameKey());
            if (!lookup || lookup->kind() != ElementKind::Lookup || call.argumentCount() != 1 || call.outputCount() != 0) {
                addIssue(owner, "Unknown Data function or macro: " + call.nameKey(), "invalid-data-function", call.span());
                return false;
            }
        } else {
            if (call.argumentCount() < signature->minArguments || call.argumentCount() > signature->maxArguments
                || call.outputCount() != signature->outputCount) {
                addIssue(owner, "Invalid Data function arguments: " + call.nameKey(), "invalid-data-function", call.span());
                return false;
            }
            if (isWholeSeriesFunction(signature->id) && root != &call) {
                addIssue(owner, "Data series function must be the whole Data equation: " + call.nameKey(),
                    "invalid-data-placement", call.span());
                return false;
            }
            if (!isWholeSeriesFunction(signature->id)
                && (!signature->simulationSupported || signature->stateKind != FunctionStateKind::None
                    || isTimeOrRandomFunction(signature->id) || isDataQueryFunction(signature->id))) {
                addIssue(owner, "Function is not valid in a Data equation: " + call.nameKey(), "invalid-data-function",
                    call.span());
                return false;
            }
        }
        for (std::size_t index = 0; index < call.argumentCount(); ++index) {
            if (!collectNode(call.argument(index), root, owner, dependencies))
                return false;
        }
        return true;
    }

    bool validExternalSeries(const DataVariable &owner, const DataSeries &series) const
    {
        const QVector<std::size_t> shape = shapeFor(owner);
        for (const Value &value : series.values()) {
            if (const auto *scalar = std::get_if<double>(&value)) {
                if (isMissingValue(*scalar))
                    continue;
                if (!owner.dimensions().isEmpty())
                    return false;
                continue;
            }
            const ArrayValue &array = std::get<ArrayValue>(value);
            if (owner.dimensions().isEmpty() || array.dimensions() != owner.dimensions() || array.shape() != shape)
                return false;
        }
        return true;
    }

    bool visit(EntityId id)
    {
        const int mark = m_marks.value(id, 0);
        if (mark == 2)
            return true;
        if (mark == 1) {
            addIssue(id, "Cyclic Data dependency", "cyclic-data-dependency");
            return false;
        }
        m_marks.insert(id, 1);
        const auto *data = static_cast<const DataVariable *>(m_document.find(id));
        for (const EntityId dependency : m_dependencies.value(id)) {
            if (!visit(dependency))
                return false;
        }
        if (isExternalDataFormula(data->formula())) {
            if (!m_externalSeries || !m_externalSeries->contains(id)) {
                addIssue(id, "External Data was not loaded", "missing-external-data", data->formula().root()->span());
                return false;
            }
            const DataSeries series = m_externalSeries->value(id);
            if (!validExternalSeries(*data, series)) {
                addIssue(id, "External Data layout does not match the Data variable", "invalid-external-data-layout",
                    data->formula().root()->span());
                return false;
            }
            m_result.series.insert(id, series);
        } else if (!data->formula().root() && data->elementEquations().empty()) {
            m_result.series.insert(id, data->rawSeries());
        } else {
            const auto series = derive(*data);
            if (!series)
                return false;
            m_result.series.insert(id, *series);
        }
        m_marks.insert(id, 2);
        return true;
    }

    std::optional<double> constant(EntityId id)
    {
        const auto found = m_constants.constFind(id);
        if (found != m_constants.constEnd())
            return *found;
        const auto *element = dynamic_cast<const ModelElement *>(m_document.find(id));
        if (!element || !m_document.isConstantLiteralVariable(id))
            return std::nullopt;
        const EvaluationContext context;
        const EvaluationResult value = evaluateFormula(element->formula().root(), context);
        const auto *scalar = value.value ? std::get_if<double>(&*value.value) : nullptr;
        if (!scalar)
            return std::nullopt;
        m_constants.insert(id, *scalar);
        return *scalar;
    }

    std::optional<double> constantArgument(const FormulaNode *node, EntityId owner, bool finite = true)
    {
        QSet<EntityId> dependencies;
        const QSet<EntityId> previous = m_dependencies.value(owner);
        if (!collectNode(node, node, owner, dependencies)) {
            m_dependencies[owner] = previous;
            return std::nullopt;
        }
        if (!dependencies.isEmpty()) {
            m_dependencies[owner] = previous;
            addIssue(owner, "Data series argument must be constant", "invalid-data-constant", node->span());
            return std::nullopt;
        }
        EvaluationContext context;
        context.readVariable = [this](const QString &name) -> std::optional<Value> {
            const ModelElement *element = m_document.findByName(name);
            const auto value = element ? constant(element->id()) : std::nullopt;
            if (!value)
                return std::nullopt;
            return Value(*value);
        };
        const EvaluationResult result = evaluateFormula(node, context);
        const auto *scalar = result.value ? std::get_if<double>(&*result.value) : nullptr;
        if (!scalar || (finite && !std::isfinite(*scalar)) || isMissingValue(*scalar)) {
            addIssue(owner, "Invalid Data numeric constant", "invalid-data-constant", node->span());
            return std::nullopt;
        }
        return *scalar;
    }

    Value readValue(const QString &name)
    {
        const ModelElement *element = m_document.findByName(name);
        if (!element)
            return missingValue();
        if (element->kind() == ElementKind::Data) {
            const Value value = m_currentSamples.value(element->id(), missingValue());
            if (m_substituteMissing && !isAvailableData(value))
                return m_replacement;
            return value;
        }
        const auto value = constant(element->id());
        return value ? Value(*value) : Value(missingValue());
    }

    EvaluationContext evaluationContext(const DataVariable &owner, double time)
    {
        EvaluationContext context;
        context.time = time;
        context.inputTime = time;
        context.dt = m_document.simulationSettings().dt();
        context.startTime = m_document.simulationSettings().startTime();
        context.stopTime = m_document.simulationSettings().stopTime();
        context.scope = {owner.dimensions(), {}, owner.nameKey()};
        context.readDimension = [this](const QString &name) { return m_document.findDimension(name); };
        context.readLookup = [this](const QString &name, double input) -> std::optional<double> {
            const ModelElement *lookup = m_document.findByName(name);
            return lookup && lookup->lookup() ? std::optional<double>(lookup->lookup()->evaluate(input)) : std::nullopt;
        };
        context.readVariable = [this](const QString &name) -> std::optional<Value> { return readValue(name); };
        return context;
    }

    bool prepareSamples(EntityId owner, double time, bool &allAvailable, bool &anyAvailable)
    {
        m_currentSamples.clear();
        allAvailable = true;
        anyAvailable = false;
        const auto dependencies = m_dependencies.value(owner);
        for (const EntityId id : dependencies) {
            const auto *data = static_cast<const DataVariable *>(m_document.find(id));
            const Value value = sampleData(m_result.series.value(id), data->interpolationMode(), time);
            m_currentSamples.insert(id, value);
            const bool available = isAvailableData(value);
            allAvailable = allAvailable && available;
            anyAvailable = anyAvailable || available;
        }
        return true;
    }

    std::optional<Value> evaluateAt(const DataVariable &owner, double time)
    {
        prepareSamples(owner.id(), time, m_allAvailable, m_anyAvailable);
        if (!m_allAvailable && !m_substituteMissing)
            return Value(missingValue());
        EvaluationContext context = evaluationContext(owner, time);
        const EvaluationResult result = evaluateFormula(owner.formula().root(), context);
        if (!result.value) {
            addIssue(owner.id(), result.error, "data-evaluation", result.errorSpan);
            return std::nullopt;
        }
        return *result.value;
    }

    std::optional<DataSeries> deriveElements(const DataVariable &owner, const QVector<double> &times)
    {
        const std::size_t count = ArrayStorage::elementCount(shapeFor(owner));
        if (count == 0 || owner.elementEquations().size() != count) {
            addIssue(owner.id(), "Data element equations are incomplete", "incomplete-data-elements");
            return std::nullopt;
        }
        QVector<Value> output;
        for (const double time : times) {
            prepareSamples(owner.id(), time, m_allAvailable, m_anyAvailable);
            if (!m_allAvailable) {
                output.push_back(missingValue());
                continue;
            }
            QVector<double> values(static_cast<int>(count));
            for (const ArrayElementFormula &entry : owner.elementEquations()) {
                EvaluationContext context = evaluationContext(owner, time);
                context.scope.indices = entry.indices();
                context.scope.elementIndex = ArrayStorage::flatIndex(entry.indices(), shapeFor(owner));
                const EvaluationResult result = evaluateFormula(entry.formula().root(), context);
                const auto *scalar = result.value ? std::get_if<double>(&*result.value) : nullptr;
                if (!scalar) {
                    addIssue(owner.id(), result.error, "data-evaluation", result.errorSpan);
                    return std::nullopt;
                }
                values[static_cast<int>(context.scope.elementIndex)] = *scalar;
            }
            output.push_back(ArrayValue {owner.dimensions(), shapeFor(owner), std::move(values)});
        }
        return DataSeries::create(times, std::move(output));
    }

    QVector<std::size_t> shapeFor(const DataVariable &owner) const
    {
        QVector<std::size_t> shape;
        for (const QString &name : owner.dimensions()) {
            const Dimension *dimension = m_document.findDimension(name);
            shape.push_back(dimension ? dimension->elements.size() : 0);
        }
        return shape;
    }

    std::optional<DataSeries> deriveOrdinary(const DataVariable &owner, const QVector<double> &times)
    {
        if (!owner.elementEquations().empty())
            return deriveElements(owner, times);
        QVector<Value> values;
        values.reserve(times.size());
        for (const double time : times) {
            const auto value = evaluateAt(owner, time);
            if (!value)
                return std::nullopt;
            values.push_back(*value);
        }
        return DataSeries::create(times, std::move(values));
    }

    const DataSeries *directInput(const CallNode &call, EntityId owner, QString functionName)
    {
        const FormulaNode *node = call.argument(0);
        const auto *reference = node && node->kind() == FormulaNodeKind::Reference
            ? static_cast<const ReferenceNode *>(node) : nullptr;
        const ModelElement *model = reference ? m_document.findByName(reference->nameKey()) : nullptr;
        if (!model || model->kind() != ElementKind::Data) {
            addIssue(owner, functionName + " requires a single Data reference", "invalid-data-input", call.span());
            return nullptr;
        }
        return &m_result.series[model->id()];
    }

    std::optional<DataSeries> timeShift(const DataVariable &owner, const CallNode &call)
    {
        const DataSeries *input = directInput(call, owner.id(), QStringLiteral("TIME SHIFT"));
        if (!input)
            return std::nullopt;
        const auto shift = constantArgument(call.argument(1), owner.id());
        if (!shift)
            return std::nullopt;
        QVector<double> times = input->times();
        for (double &time : times)
            time -= *shift;
        return DataSeries::create(std::move(times), input->values());
    }

    std::optional<DataSeries> cumulate(const DataVariable &owner, const CallNode &call, bool finalOnly)
    {
        const DataSeries *input = directInput(call, owner.id(), QStringLiteral("CUMULATE"));
        if (!input)
            return std::nullopt;
        QVector<double> times;
        QVector<Value> values;
        Value accumulated;
        bool hasValue = false;
        int lastTime = -1;
        for (int index = 0; index < input->size(); ++index) {
            if (!isAvailableData(input->values()[index]))
                continue;
            if (!hasValue) {
                accumulated = input->values()[index];
                hasValue = true;
            } else if (!addDataValues(accumulated, input->values()[index], accumulated)) {
                addIssue(owner.id(), "CUMULATE inputs have incompatible array shapes", "invalid-data-input", call.span());
                return std::nullopt;
            }
            times.push_back(input->times()[index]);
            values.push_back(accumulated);
            lastTime = index;
        }
        if (!finalOnly)
            return DataSeries::create(std::move(times), std::move(values));
        if (lastTime < 0)
            return DataSeries {};
        QVector<double> outputTimes = input->times();
        QVector<Value> outputValues(input->size(), missingValue());
        outputValues[lastTime] = accumulated;
        return DataSeries::create(std::move(outputTimes), std::move(outputValues));
    }

    std::optional<DataSeries> xIfMissing(const DataVariable &owner, const CallNode &call)
    {
        const FormulaNode *expression = call.argument(0);
        if (expression->kind() == FormulaNodeKind::Reference) {
            const auto *reference = static_cast<const ReferenceNode *>(expression);
            const ModelElement *model = m_document.findByName(reference->nameKey());
            if (model && model->kind() == ElementKind::Data)
                return m_result.series.value(model->id());
        }
        const auto replacement = constantArgument(call.argument(1), owner.id(), false);
        if (!replacement)
            return std::nullopt;
        m_replacement = *replacement;
        m_substituteMissing = true;
        const QVector<double> times = inputTimes(owner.id());
        QVector<Value> values;
        values.reserve(times.size());
        for (const double time : times) {
            prepareSamples(owner.id(), time, m_allAvailable, m_anyAvailable);
            if (!m_anyAvailable) {
                values.push_back(missingValue());
                continue;
            }
            EvaluationContext context = evaluationContext(owner, time);
            const EvaluationResult result = evaluateFormula(expression, context);
            if (!result.value) {
                m_substituteMissing = false;
                addIssue(owner.id(), result.error, "data-evaluation", result.errorSpan);
                return std::nullopt;
            }
            values.push_back(*result.value);
        }
        m_substituteMissing = false;
        return DataSeries::create(std::move(times), std::move(values));
    }

    QVector<double> inputTimes(EntityId owner) const
    {
        QVector<double> times;
        for (const EntityId id : m_dependencies.value(owner))
            times += m_result.series.value(id).times();
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());
        return times;
    }

    std::optional<DataSeries> derive(const DataVariable &owner)
    {
        const FormulaNode *root = owner.formula().root();
        const auto *call = root && root->kind() == FormulaNodeKind::Call ? static_cast<const CallNode *>(root) : nullptr;
        if (call) {
            const FunctionSignature *signature = findFunctionSignature(call->nameKey());
            if (signature && signature->id == FunctionId::TimeShift)
                return timeShift(owner, *call);
            if (signature && (signature->id == FunctionId::Cumulate || signature->id == FunctionId::CumulateF))
                return cumulate(owner, *call, signature->id == FunctionId::CumulateF);
            if (signature && signature->id == FunctionId::XIfMissing)
                return xIfMissing(owner, *call);
        }
        return deriveOrdinary(owner, inputTimes(owner.id()));
    }

    const Document &m_document;
    const QHash<EntityId, DataSeries> *m_externalSeries = nullptr;
    DataCompilationResult m_result;
    QHash<EntityId, QSet<EntityId>> m_dependencies;
    QHash<EntityId, int> m_marks;
    QHash<EntityId, double> m_constants;
    QHash<EntityId, Value> m_currentSamples;
    double m_replacement = 0.0;
    bool m_substituteMissing = false;
    bool m_allAvailable = true;
    bool m_anyAvailable = false;
    bool m_failed = false;
};

} // namespace

DataCompilationResult compileDataSeries(const Document &document,
    const QHash<EntityId, DataSeries> *externalSeries)
{
    return DataCompiler(document, externalSeries).run();
}

} // namespace qds::core
