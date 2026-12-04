#include <core/formula/Evaluation.h>

#include <Eigen/LU>

#include <core/formula/Allocation.h>
#include "Depreciation.h"
#include "Irr.h"
#include "RandomFunctions.h"
#include <core/formula/Binding.h>
#include <core/formula/Function.h>
#include <core/Lookup.h>
#include <core/MissingValue.h>

#include "../../../tests/profile/DelayTimer.h"

#include <QHash>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <type_traits>
#include <utility>

namespace qds::core {

constexpr int maximumRandomAttempts = 2000;

bool isExtendedRandomFunction(FunctionId id)
{
    switch (id) {
    case FunctionId::Random01:
    case FunctionId::RandomExponential:
    case FunctionId::RandomGamma:
    case FunctionId::RandomUniform:
    case FunctionId::RandomWeibull:
    case FunctionId::RandomBinomial:
    case FunctionId::RandomNegativeBinomial:
    case FunctionId::RandomNormal:
    case FunctionId::RandomPoisson:
    case FunctionId::RandomBeta:
    case FunctionId::RandomTriangular:
    case FunctionId::RandomLookup:
        return true;
    default:
        return false;
    }
}

void processDelayBatchBoundary(DelayBatchState &state, double time, double size, double duration)
{
    state.outputAmount = 0.0;
    const double timeTolerance = std::numeric_limits<double>::epsilon()
        * std::max({1.0, std::abs(time), std::abs(state.completionTime)}) * 16.0;
    if (state.activeAmount > 0.0 && state.completionTime <= time + timeTolerance) {
        state.outputAmount += state.activeAmount;
        state.activeAmount = 0.0;
    }
    if (state.activeAmount > 0.0)
        return;
    const double materialTolerance = std::numeric_limits<double>::epsilon()
        * std::max({1.0, std::abs(state.backlog), std::abs(size)}) * 32.0;
    if (state.backlog + materialTolerance < size)
        return;
    if (duration > 0.0) {
        state.activeAmount = size;
        state.backlog -= size;
        if (std::abs(state.backlog) <= materialTolerance)
            state.backlog = 0.0;
        state.completionTime = time + duration;
        return;
    }
    const double count = std::floor((state.backlog + materialTolerance) / size);
    const double amount = count * size;
    state.outputAmount += amount;
    state.backlog -= amount;
    if (std::abs(state.backlog) <= materialTolerance * std::max(1.0, count))
        state.backlog = 0.0;
}

ValueArena::~ValueArena()
{
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        m_values[slot].~Value();
    ::operator delete(m_values);
}

ValueArena::ValueArena(ValueArena &&other) noexcept
    : m_values(other.m_values)
    , m_globalCount(other.m_globalCount)
    , m_globalValueCount(other.m_globalValueCount)
{
    other.m_values = nullptr;
    other.m_globalCount = 0;
    other.m_globalValueCount = 0;
}

ValueArena &ValueArena::operator=(ValueArena &&other) noexcept
{
    if (this == &other)
        return *this;
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        m_values[slot].~Value();
    ::operator delete(m_values);
    m_values = other.m_values;
    m_globalCount = other.m_globalCount;
    m_globalValueCount = other.m_globalValueCount;
    other.m_values = nullptr;
    other.m_globalCount = 0;
    other.m_globalValueCount = 0;
    return *this;
}

bool ValueArena::allocate()
{
    if (m_values)
        return true;
    if (m_globalValueCount > std::numeric_limits<std::size_t>::max() / sizeof(Value))
        return false;
    m_values = static_cast<Value *>(::operator new(m_globalValueCount * sizeof(Value)));
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        new (m_values + slot) Value(0.0);
    return true;
}

bool ValueArena::configureGlobals(StateSlot variableCount, StateSlot regionCount)
{
    if (m_values || (regionCount != 0 && variableCount > std::numeric_limits<StateSlot>::max() / regionCount))
        return false;
    m_globalCount = variableCount;
    m_globalValueCount = variableCount * regionCount;
    return allocate();
}

void ValueArena::copyGlobals(StateSlot sourceBase, StateSlot targetBase)
{
    for (StateSlot slot = 0; slot < m_globalCount; ++slot)
        m_values[targetBase + slot] = m_values[sourceBase + slot];
}

ExecutionStack::~ExecutionStack()
{
    restore({0});
    ::operator delete(m_values);
}

ExecutionStack::ExecutionStack(ExecutionStack &&other) noexcept
    : m_values(other.m_values)
    , m_valueCount(other.m_valueCount)
{
    other.m_values = nullptr;
    other.m_valueCount = 0;
}

ExecutionStack &ExecutionStack::operator=(ExecutionStack &&other) noexcept
{
    if (this == &other)
        return *this;
    restore({0});
    ::operator delete(m_values);
    m_values = other.m_values;
    m_valueCount = other.m_valueCount;
    other.m_values = nullptr;
    other.m_valueCount = 0;
    return *this;
}

void ExecutionStack::restore(Mark mark)
{
    Q_ASSERT(mark.values <= m_valueCount);
    while (m_valueCount > mark.values) {
        --m_valueCount;
        m_values[m_valueCount].~Value();
    }
}

bool ExecutionStack::pushValue(Value value)
{
    if (m_valueCount >= defaultEntryCapacity)
        return false;
    if (!m_values)
        m_values = static_cast<Value *>(::operator new(defaultEntryCapacity * sizeof(Value)));
    new (m_values + m_valueCount) Value(std::move(value));
    ++m_valueCount;
    return true;
}

Value &ExecutionStack::directValue(std::size_t index)
{
    Q_ASSERT(index < m_valueCount);
    return m_values[index];
}

const Value &ExecutionStack::directValue(std::size_t index) const
{
    Q_ASSERT(index < m_valueCount);
    return m_values[index];
}

void RandomStreamState::setDefaultSeed(quint32 seed)
{
    m_defaultSeed = seed;
    m_streams.remove(0);
}

std::mt19937 &RandomStreamState::stream(quint32 id)
{
    auto found = m_streams.find(id);
    if (found == m_streams.end())
        found = m_streams.insert(id, std::mt19937(id == 0 ? m_defaultSeed : id));
    return found.value();
}

EvaluationContext::EvaluationContext() = default;

EvaluationContext::EvaluationContext(EvaluationContext &&other) noexcept
    : EvaluationContext()
{
    *this = std::move(other);
}

EvaluationContext &EvaluationContext::operator=(EvaluationContext &&other) noexcept
{
    if (this == &other)
        return *this;
    time = other.time;
    dt = other.dt;
    inputTime = other.inputTime;
    inputDt = other.inputDt;
    startTime = other.startTime;
    stopTime = other.stopTime;
    initialization = other.initialization;
    delaySampling = other.delaySampling;
    discreteBoundary = other.discreteBoundary;
    simultaneousIteration = other.simultaneousIteration;
    simultaneousGroup = other.simultaneousGroup;
    cancelled = other.cancelled;
    combinedDelayState = other.combinedDelayState;
    readVariable = std::move(other.readVariable);
    readState = std::move(other.readState);
    readData = std::move(other.readData);
    writeStateSlot = std::move(other.writeStateSlot);
    readLookup = std::move(other.readLookup);
    readDimension = std::move(other.readDimension);
    executionStack = std::move(other.executionStack);
    valueArena = std::move(other.valueArena);
    stateBase = other.stateBase;
    randomStreams = std::move(other.randomStreams);
    dataPlans = other.dataPlans;
    delayPlans = other.delayPlans;
    delayLevels = other.delayLevels;
    delayInputs = other.delayInputs;
    delayTimes = other.delayTimes;
    delayCurrentTimes = other.delayCurrentTimes;
    delayOutputs = other.delayOutputs;
    delayOrders = other.delayOrders;
    delayPointers = other.delayPointers;
    delayInitialized = other.delayInitialized;
    delayTouched = other.delayTouched;
    delayOutputValid = other.delayOutputValid;
    cachedValuePlans = other.cachedValuePlans;
    cachedValues = other.cachedValues;
    cachedValueInitialized = other.cachedValueInitialized;
    integratedStatePlans = other.integratedStatePlans;
    arrayShiftPlans = other.arrayShiftPlans;
    arrayShiftOutputs = other.arrayShiftOutputs;
    integratedStateValues = other.integratedStateValues;
    integratedStateInputs = other.integratedStateInputs;
    integratedStateAverageTimes = other.integratedStateAverageTimes;
    integratedStateInitialized = other.integratedStateInitialized;
    conveyorPlans = other.conveyorPlans;
    conveyorLevels = other.conveyorLevels;
    conveyorInputs = other.conveyorInputs;
    conveyorTimes = other.conveyorTimes;
    conveyorLeaks = other.conveyorLeaks;
    conveyorOrders = other.conveyorOrders;
    conveyorInitialized = other.conveyorInitialized;
    conveyorTouched = other.conveyorTouched;
    queuePlans = other.queuePlans;
    queueContents = other.queueContents;
    queueTotals = other.queueTotals;
    delayBatchStates = other.delayBatchStates;
    queueInitialized = other.queueInitialized;
    scope = std::move(other.scope);
    return *this;
}

EvaluationContext EvaluationContext::derive() const
{
    EvaluationContext result;
    result.time = time;
    result.dt = dt;
    result.inputTime = inputTime;
    result.inputDt = inputDt;
    result.startTime = startTime;
    result.stopTime = stopTime;
    result.initialization = initialization;
    result.delaySampling = delaySampling;
    result.discreteBoundary = discreteBoundary;
    result.simultaneousIteration = simultaneousIteration;
    result.findZeroIteration = findZeroIteration;
    result.depreciationSampling = depreciationSampling;
    result.irrSampling = irrSampling;
    result.simultaneousGroup = simultaneousGroup;
    result.cancelled = cancelled;
    result.combinedDelayState = combinedDelayState;
    result.stateBase = stateBase;
    result.dataPlans = dataPlans;
    result.readVariable = readVariable;
    result.readState = readState;
    result.readData = readData;
    result.writeStateSlot = writeStateSlot;
    result.readLookup = readLookup;
    result.readDimension = readDimension;
    result.delayPlans = delayPlans;
    result.delayLevels = delayLevels;
    result.delayInputs = delayInputs;
    result.delayTimes = delayTimes;
    result.delayCurrentTimes = delayCurrentTimes;
    result.delayOutputs = delayOutputs;
    result.delayOrders = delayOrders;
    result.delayPointers = delayPointers;
    result.delayInitialized = delayInitialized;
    result.delayTouched = delayTouched;
    result.delayOutputValid = delayOutputValid;
    result.cachedValuePlans = cachedValuePlans;
    result.cachedValues = cachedValues;
    result.cachedValueInitialized = cachedValueInitialized;
    result.integratedStatePlans = integratedStatePlans;
    result.depreciationPlans = depreciationPlans;
    result.depreciationStates = depreciationStates;
    result.irrPlans = irrPlans;
    result.irrStates = irrStates;
    result.arrayShiftPlans = arrayShiftPlans;
    result.arrayShiftOutputs = arrayShiftOutputs;
    result.integratedStateValues = integratedStateValues;
    result.integratedStateInputs = integratedStateInputs;
    result.integratedStateAverageTimes = integratedStateAverageTimes;
    result.integratedStateInitialized = integratedStateInitialized;
    result.conveyorPlans = conveyorPlans;
    result.conveyorLevels = conveyorLevels;
    result.conveyorInputs = conveyorInputs;
    result.conveyorTimes = conveyorTimes;
    result.conveyorLeaks = conveyorLeaks;
    result.conveyorOrders = conveyorOrders;
    result.conveyorInitialized = conveyorInitialized;
    result.conveyorTouched = conveyorTouched;
    result.queuePlans = queuePlans;
    result.queueContents = queueContents;
    result.queueTotals = queueTotals;
    result.delayBatchStates = delayBatchStates;
    result.queueInitialized = queueInitialized;
    result.scope = scope;
    result.randomStreams.setDefaultSeed(randomStreams.defaultSeed());
    return std::move(result);
}

ArrayValue::ArrayValue(QVector<QString> dimensions, QVector<std::size_t> shape, QVector<double> values)
    : m_data(std::make_shared<ArrayData>(ArrayData {std::move(dimensions), std::move(shape), std::move(values)}))
{
}

QVector<double> &ArrayValue::values()
{
    if (!m_data.unique())
        m_data = std::make_shared<ArrayData>(*m_data);
    return m_data->values;
}

bool ArrayValue::operator==(const ArrayValue &other) const
{
    return dimensions() == other.dimensions() && shape() == other.shape() && values() == other.values();
}

namespace {

ArraySelectionResult invalidArraySelection(ArraySelectionResult result)
{
    result.valid = false;
    return result;
}

double rankPrimaryValue(const QVector<Value> &arguments, const QVector<double> &primaryValues, std::size_t index)
{
    if (std::get_if<ArrayValue>(&arguments[0]))
        return primaryValues[index];
    return *std::get_if<double>(&arguments[0]);
}

std::optional<double> mappedVectorValue(const ArrayValue &vector, std::size_t base, double offset)
{
    if (!std::isfinite(offset) || offset < 0.0 || std::floor(offset) != offset
        || offset >= static_cast<double>(vector.values().size() - base))
        return std::nullopt;
    return vector.values()[base + static_cast<std::size_t>(offset)];
}

struct VectorSelectOperand {
    const ArrayValue *array = nullptr;
    QVector<std::size_t> positions;
    QVector<std::size_t> steps;
};

std::size_t vectorSelectShapeOf(const ArrayValue &selection, const ArrayValue &expression, const QString &name)
{
    const int position = selection.dimensions().indexOf(name);
    if (position >= 0)
        return selection.shape()[position];
    return expression.shape()[expression.dimensions().indexOf(name)];
}

std::optional<VectorSelectOperand> bindVectorSelectOperand(const CallNode &node,
    const ArrayValue &selection, const ArrayValue &expression, int argument,
    const QVector<QString> &evaluationDimensions)
{
    const ArrayValue *array = argument == 0 ? &selection : &expression;
    const auto &subscriptNode = *static_cast<const SubscriptNode *>(node.argument(argument));
    VectorSelectOperand operand {array, {}, ArrayStorage::strides(array->shape())};
    for (std::size_t position = 0; position < array->dimensions().size(); ++position) {
        QString name = array->dimensions()[position];
        if (subscriptNode.isReduction(position))
            name = QChar(0x1f) + name;
        const int target = evaluationDimensions.indexOf(name);
        if (target < 0)
            return std::nullopt;
        operand.positions.push_back(target);
    }
    return operand;
}

double vectorSelectOperandValue(const VectorSelectOperand &operand, const QVector<std::size_t> &coordinates)
{
    std::size_t flat = 0;
    for (std::size_t index = 0; index < operand.positions.size(); ++index)
        flat += coordinates[operand.positions[index]] * operand.steps[index];
    return operand.array->values()[flat];
}

double evaluateVectorLookup(const LookupDefinition &table, double input, double minimum, int mode)
{
    switch (mode) {
    case 0: return table.evaluate(input);
    case 1: return table.area(minimum, input);
    case 2: return table.evaluateBackward(input);
    case 3: return table.evaluateExtrapolate(input);
    case 4: return table.evaluateForward(input);
    case 7: return table.areaExtrapolate(minimum, input);
    case 5: return table.invert(input);
    case 6: return table.slope(input, -1);
    case 8: return table.invertExtrapolate(input);
    case 9: return table.slope(input, 1);
    default: return std::numeric_limits<double>::quiet_NaN();
    }
}

double integratedRatio(double numerator, double denominator)
{
    return denominator == 0.0 ? 0.0 : numerator / denominator;
}

double vensimPower(double base, double exponent)
{
    if (std::trunc(exponent) == exponent)
        return std::pow(base, exponent);
    return std::exp(exponent * std::log(base));
}

double vensimModulo(double value, double modulus)
{
    if (modulus <= 0.0)
        return 0.0;
    return value - modulus * std::trunc(value / modulus);
}

double vensimLog(double value, double base)
{
    if (value <= 0.0 || base <= 0.0 || base == 1.0)
        return std::numeric_limits<double>::quiet_NaN();
    return std::log(value) / std::log(base);
}

std::size_t delayCapacity(const DelayPlan &plan)
{
    return plan.initializeOrder || plan.kind == DelayKind::Fixed
        ? std::size_t(DelayPlan::maximumOrder) : std::size_t(std::max(1, plan.order));
}

bool finiteStateValue(double value)
{
    return std::isfinite(value) && !isMissingValue(value);
}

EvaluationResult success(Value value)
{
    return {std::move(value), {}, {}};
}

EvaluationResult success(double value)
{
    return success(Value(value));
}

EvaluationResult failure(const FormulaNode *node, QString message)
{
    return {std::nullopt, std::move(message), node ? node->span() : SourceSpan {}};
}

bool truth(double value)
{
    return value != 0.0;
}

const ArrayValue *arrayOf(const Value &value)
{
    return std::get_if<ArrayValue>(&value);
}

std::size_t elementCount(const QVector<std::size_t> &shape)
{
    std::size_t count = 1;
    for (std::size_t size : shape) {
        if (size == 0 || count > std::numeric_limits<std::size_t>::max() / size)
            return 0;
        count *= size;
    }
    return count;
}

bool validArray(const ArrayValue &array)
{
    return !array.dimensions().isEmpty() && array.dimensions().size() == array.shape().size()
        && elementCount(array.shape()) == array.values().size();
}

template <typename Plan, typename Resize>
bool ensurePlanShape(Plan &plan, const Value &value, Resize resize)
{
    const ArrayValue *array = arrayOf(value);
    if (!array)
        return true;
    if (!validArray(*array))
        return false;
    QVector<QString> dimensions = array->dimensions();
    QVector<std::size_t> shape = array->shape();
    const std::size_t count = static_cast<std::size_t>(array->values().size());
    if (plan.count == count && plan.dimensions == dimensions && plan.shape == shape)
        return true;
    if (ArrayStorage::compatibleDimensions(plan.dimensions, plan.shape, dimensions, shape))
        return true;
    if (plan.shapeLocked || !plan.dimensions.isEmpty() || plan.count != 1)
        return false;
    const std::size_t oldCount = plan.count;
    if (!resize(oldCount, count))
        return false;
    plan.count = count;
    plan.dimensions = std::move(dimensions);
    plan.shape = std::move(shape);
    return true;
}

QVector<std::size_t> strides(const QVector<std::size_t> &shape)
{
    QVector<std::size_t> result(shape.size(), 1);
    for (std::size_t index = shape.size(); index-- > 1;)
        result[index - 1] = result[index] * shape[index];
    return result;
}

QVector<std::size_t> coordinates(std::size_t flat, const QVector<std::size_t> &shape)
{
    const QVector<std::size_t> steps = strides(shape);
    QVector<std::size_t> result(shape.size());
    for (std::size_t index = 0; index < shape.size(); ++index) {
        result[index] = flat / steps[index];
        flat %= steps[index];
    }
    return result;
}

bool subscriptIndex(double value, std::size_t size, std::size_t &index)
{
    if (!std::isfinite(value) || value < 1.0 || std::floor(value) != value || value > static_cast<double>(size))
        return false;
    index = static_cast<std::size_t>(value) - 1;
    return true;
}

class ExecutionStackGuard
{
public:
    explicit ExecutionStackGuard(ExecutionStack &stack)
        : m_stack(stack)
        , m_mark(stack.mark())
    {
    }
    ~ExecutionStackGuard() { m_stack.restore(m_mark); }

    ExecutionStackGuard(const ExecutionStackGuard &) = delete;
    ExecutionStackGuard &operator=(const ExecutionStackGuard &) = delete;

private:
    ExecutionStack &m_stack;
    ExecutionStack::Mark m_mark;
};

class Evaluator
{
public:
    explicit Evaluator(const EvaluationContext &context)
        : m_context(context)
    {
    }

private:
    class ArrayElementView
    {
    public:
        ArrayElementView(const EvaluationContext &context, const Value &value,
            const QVector<QString> &dimensions, const QVector<std::size_t> &shape)
            : m_context(context)
            , m_value(value)
            , m_dimensions(dimensions)
            , m_shape(shape)
        {
            if (std::get_if<double>(&m_value))
                return;
            m_array = arrayOf(m_value);
            if (!m_array || !validArray(*m_array) || m_array->dimensions().size() > m_dimensions.size()) {
                m_valid = false;
                return;
            }
            m_direct = m_array->dimensions() == m_dimensions && m_array->shape() == m_shape;
            if (m_direct)
                return;
            for (std::size_t index = 0; index < m_array->shape().size(); ++index) {
                const Dimension *dimension = context.readDimension
                    ? context.readDimension(m_array->dimensions()[index]) : nullptr;
                if (!dimension || m_array->shape()[index] != dimension->elements.size()) {
                    m_valid = false;
                    return;
                }
            }
            m_positions.reserve(m_array->dimensions().size());
            for (const QString &name : m_array->dimensions()) {
                const auto found = std::find(m_dimensions.begin(), m_dimensions.end(), name);
                if (found == m_dimensions.end()) {
                    m_valid = false;
                    return;
                }
                m_positions.push_back(static_cast<std::size_t>(found - m_dimensions.begin()));
            }
            m_steps = ArrayStorage::strides(m_array->shape());
        }

        bool valid() const { return m_valid; }

        std::optional<double> at(std::size_t flat) const
        {
            if (const auto *scalar = std::get_if<double>(&m_value))
                return *scalar;
            if (!m_valid || flat >= elementCount(m_shape))
                return std::nullopt;
            if (m_direct)
                return m_array->values()[flat];
            return atCoordinates(ArrayStorage::coordinates(flat, m_shape));
        }

        std::optional<double> atCoordinates(const QVector<std::size_t> &coordinates) const
        {
            if (const auto *scalar = std::get_if<double>(&m_value))
                return *scalar;
            if (!m_valid || coordinates.size() != m_shape.size())
                return std::nullopt;
            std::size_t flat = 0;
            if (m_direct) {
                for (std::size_t index = 0; index < coordinates.size(); ++index)
                    flat = flat * m_shape[index] + coordinates[index];
            } else {
                for (std::size_t index = 0; index < m_array->dimensions().size(); ++index)
                    flat += coordinates[m_positions[index]] * m_steps[index];
            }
            if (flat >= m_array->values().size())
                return std::nullopt;
            return m_array->values()[flat];
        }

        std::optional<double> minimum() const
        {
            if (const auto *scalar = std::get_if<double>(&m_value))
                return *scalar;
            if (!m_valid || m_array->values().isEmpty())
                return std::nullopt;
            return *std::min_element(m_array->values().begin(), m_array->values().end());
        }

    private:
        const EvaluationContext &m_context;
        const Value &m_value;
        const ArrayValue *m_array = nullptr;
        const QVector<QString> &m_dimensions;
        const QVector<std::size_t> &m_shape;
        QVector<std::size_t> m_positions;
        QVector<std::size_t> m_steps;
        bool m_valid = true;
        bool m_direct = false;
    };

    std::optional<QVector<std::size_t>> shapeFor(const QVector<QString> &dimensions) const
    {
        QVector<std::size_t> shape;
        shape.reserve(dimensions.size());
        for (const QString &name : dimensions) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(name) : nullptr;
            if (!dimension)
                return std::nullopt;
            shape.push_back(dimension->elements.size());
        }
        return shape;
    }

public:
    EvaluationResult evaluate(const FormulaNode *node)
    {
        if (!node)
            return failure(node, "Missing expression");
        switch (node->kind()) {
        case FormulaNodeKind::Number:
            return success(static_cast<const NumberNode *>(node)->value());
        case FormulaNodeKind::Reference: {
            const auto &reference = *static_cast<const ReferenceNode *>(node);
            switch (reference.targetKind()) {
            case ReferenceTargetKind::Unresolved:
                return this->reference(reference);
            case ReferenceTargetKind::Self:
                return readVariable(m_context.scope.self, reference);
            default:
                return boundReference(*static_cast<const BoundReferenceNode *>(node));
            }
        }
        case FormulaNodeKind::Unary:
            return unary(*static_cast<const UnaryNode *>(node));
        case FormulaNodeKind::Binary:
            return binary(*static_cast<const BinaryNode *>(node));
        case FormulaNodeKind::Call:
            return call(*static_cast<const CallNode *>(node));
        case FormulaNodeKind::Conditional:
            return conditional(*static_cast<const ConditionalNode *>(node));
        case FormulaNodeKind::Subscript:
            return subscript(*static_cast<const SubscriptNode *>(node));
        case FormulaNodeKind::Wildcard:
        case FormulaNodeKind::Range:
        case FormulaNodeKind::DimensionPosition:
            return failure(node, "Subscript component requires an array subscript");
        case FormulaNodeKind::StringLiteral:
            return failure(node, "String literal requires external Data compilation");
        case FormulaNodeKind::ArrayLiteral:
            return arrayLiteral(*static_cast<const ArrayLiteralNode *>(node));
        }
        return failure(node, "Unknown formula node");
    }

private:
    EvaluationResult constant(const FormulaNode &node, FunctionId id, const QString &nameKey)
    {
        switch (id) {
        case FunctionId::Time:
            return success(m_context.time);
        case FunctionId::Dt:
            return success(m_context.dt);
        case FunctionId::StartTime:
            return success(m_context.startTime);
        case FunctionId::StopTime:
            return success(m_context.stopTime);
        case FunctionId::Pi:
            return success(3.14159265358979323846);
        case FunctionId::Infinity:
            return success(std::numeric_limits<double>::infinity());
        default:
            return failure(&node, "Constant is not supported: " + nameKey);
        }
    }

    EvaluationResult checkedValue(std::optional<Value> value, const QString &nameKey, const FormulaNode &node)
    {
        if (!value)
            return failure(&node, "Variable has no value: " + nameKey);
        if (const ArrayValue *array = arrayOf(*value); array && !validArray(*array))
            return failure(&node, "Invalid array value for: " + nameKey);
        return success(std::move(*value));
    }

    EvaluationResult readVariable(const QString &nameKey, const FormulaNode &node)
    {
        if (nameKey.isEmpty())
            return failure(&node, "Unresolved variable");
        if (!m_context.readVariable)
            return failure(&node, "No variable reader for: " + nameKey);
        return checkedValue(m_context.readVariable(nameKey), nameKey, node);
    }

    EvaluationResult dimensionValue(const ReferenceNode &node)
    {
        const auto scope = std::find(m_context.scope.dimensions.begin(), m_context.scope.dimensions.end(), node.nameKey());
        if (!m_context.scope.indices.isEmpty()) {
            if (scope == m_context.scope.dimensions.end())
                return failure(&node, "Dimension requires a current array element: " + node.nameKey());
            const std::size_t dimensionPosition = static_cast<std::size_t>(scope - m_context.scope.dimensions.begin());
            if (dimensionPosition >= m_context.scope.indices.size())
                return failure(&node, "Dimension requires a current array element: " + node.nameKey());
            return success(static_cast<double>(m_context.scope.indices[dimensionPosition] + 1));
        }
        const QVector<QString> dimensions = scope == m_context.scope.dimensions.end()
            ? QVector<QString> {node.nameKey()} : m_context.scope.dimensions;
        const std::size_t dimensionPosition = static_cast<std::size_t>(std::find(dimensions.begin(),
            dimensions.end(), node.nameKey()) - dimensions.begin());
        QVector<std::size_t> shape;
        shape.reserve(dimensions.size());
        for (const QString &name : dimensions) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(name) : nullptr;
            if (!dimension)
                return failure(&node, "Unknown array dimension: " + name);
            shape.push_back(dimension->elements.size());
        }
        const std::size_t count = elementCount(shape);
        QVector<double> values(count);
        for (std::size_t flat = 0; flat < count; ++flat) {
            const QVector<std::size_t> indices = coordinates(flat, shape);
            values[flat] = static_cast<double>(indices[dimensionPosition] + 1);
        }
        return success(ArrayValue {dimensions, shape, std::move(values)});
    }

    EvaluationResult boundReference(const BoundReferenceNode &node)
    {
        switch (node.targetKind()) {
        case ReferenceTargetKind::ModelVariable:
            if (!m_context.readState)
                return failure(&node, "No variable reader for: " + node.nameKey());
            return checkedValue(m_context.readState(node.stateSlot()), node.nameKey(), node);
        case ReferenceTargetKind::DataVariable:
            if (!m_context.readData)
                return failure(&node, "No data reader for: " + node.nameKey());
            return checkedValue(m_context.readData(node.element(), m_context.time), node.nameKey(), node);
        case ReferenceTargetKind::Dimension:
            return dimensionValue(node);
        case ReferenceTargetKind::DimensionElement:
            return success(static_cast<double>(node.element()));
        case ReferenceTargetKind::Time:
            return success(m_context.time);
        case ReferenceTargetKind::Dt:
            return success(m_context.dt);
        case ReferenceTargetKind::StartTime:
            return success(m_context.startTime);
        case ReferenceTargetKind::StopTime:
            return success(m_context.stopTime);
        case ReferenceTargetKind::Pi:
            return success(3.14159265358979323846);
        case ReferenceTargetKind::Infinity:
            return success(std::numeric_limits<double>::infinity());
        }
        return failure(&node, "Unknown bound reference");
    }

    EvaluationResult reference(const ReferenceNode &node)
    {
        if (const FunctionSignature *signature = findFunctionSignature(node.nameKey());
            signature && signature->minArguments == 0 && signature->maxArguments == 0) {
            if (signature->id == FunctionId::Self)
                return readVariable(m_context.scope.self, node);
            return constant(node, signature->id, node.nameKey());
        }
        const int separator = node.nameKey().indexOf('.');
        if (separator >= 0) {
            const Dimension *dimension = m_context.readDimension
                ? m_context.readDimension(node.nameKey().left(separator)) : nullptr;
            const DimensionElement *element = dimension
                ? dimension->findElement(node.nameKey().mid(separator + 1)) : nullptr;
            if (element)
                return success(static_cast<double>(element - dimension->elements.data() + 1));
        }
        if (m_context.readDimension) {
            if (const Dimension *dimension = m_context.readDimension(node.nameKey())) {
                return dimensionValue(node);
            }
        }
        return readVariable(node.nameKey(), node);
    }

    EvaluationResult broadcast(const Value &value, const QVector<QString> &dimensions, const FormulaNode &node)
    {
        if (dimensions.isEmpty())
            return success(value);
        QVector<std::size_t> shape;
        shape.reserve(dimensions.size());
        for (const QString &name : dimensions) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(name) : nullptr;
            if (!dimension)
                return failure(&node, "Unknown output dimension: " + name);
            shape.push_back(dimension->elements.size());
        }
        const std::size_t count = elementCount(shape);
        const ArrayValue *input = arrayOf(value);
        if (!input) {
            const double scalar = std::get<double>(value);
            if (isMissingValue(scalar))
                return failure(&node, "NA cannot be broadcast to an array");
            return success(ArrayValue {dimensions, shape, QVector<double>(count, scalar)});
        }

        if (!validArray(*input) || input->dimensions().size() > dimensions.size()) {
            return failure(&node, "Array dimensions are incompatible");
        }
        if (input->dimensions() == dimensions && input->shape() == shape)
            return success(*input);
        QVector<std::size_t> inputPositions;
        inputPositions.reserve(input->dimensions().size());
        for (const QString &name : input->dimensions()) {
            const auto found = std::find(dimensions.begin(), dimensions.end(), name);
            if (found == dimensions.end())
                return failure(&node, "Array dimensions are incompatible");
            inputPositions.push_back(static_cast<std::size_t>(found - dimensions.begin()));
        }
        for (std::size_t index = 0; index < input->shape().size(); ++index) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(input->dimensions()[index]) : nullptr;
            if (!dimension || input->shape()[index] != dimension->elements.size())
                return failure(&node, "Array shape does not match its dimensions");
        }
        QVector<double> outputValues(count);
        const QVector<std::size_t> inputSteps = ArrayStorage::strides(input->shape());
        for (std::size_t flat = 0; flat < count; ++flat) {
            const QVector<std::size_t> outputCoordinates = coordinates(flat, shape);
            std::size_t inputFlat = 0;
            for (std::size_t index = 0; index < input->shape().size(); ++index)
                inputFlat += outputCoordinates[inputPositions[index]] * inputSteps[index];
            outputValues[flat] = input->values()[inputFlat];
        }
        return success(ArrayValue {dimensions, shape, std::move(outputValues)});
    }

    template <typename Operation>
    EvaluationResult elementwise(const Value &left, const Value &right, const FormulaNode &node, Operation operation,
        bool allowMissing = false)
    {
        const auto *leftScalar = std::get_if<double>(&left);
        const auto *rightScalar = std::get_if<double>(&right);
        if (!allowMissing && ((leftScalar && isMissingValue(*leftScalar)) || (rightScalar && isMissingValue(*rightScalar))))
            return failure(&node, "NA is not supported by this operation");
        if (leftScalar && rightScalar)
            return success(operation(*leftScalar, *rightScalar));
        const ArrayValue *leftArrayValue = leftScalar ? nullptr : &std::get<ArrayValue>(left);
        const ArrayValue *rightArrayValue = rightScalar ? nullptr : &std::get<ArrayValue>(right);
        QVector<QString> dimensions = m_context.scope.indices.isEmpty()
            ? m_context.scope.dimensions : QVector<QString> {};
        if (dimensions.isEmpty()) {
            if (leftArrayValue)
                dimensions = leftArrayValue->dimensions();
            else if (rightArrayValue)
                dimensions = rightArrayValue->dimensions();
        }
        if ((leftScalar && rightArrayValue) || (rightScalar && leftArrayValue)) {
            const Value &arrayValue = leftScalar ? right : left;
            EvaluationResult arrayResult = broadcast(arrayValue, dimensions, node);
            if (!arrayResult.value)
                return arrayResult;
            const ArrayValue &array = *arrayOf(*arrayResult.value);
            QVector<double> outputValues;
            outputValues.reserve(array.values().size());
            for (const double value : array.values()) {
                outputValues.push_back(leftScalar ? operation(*leftScalar, value)
                    : operation(value, *rightScalar));
            }
            return success(ArrayValue {array.dimensions(), array.shape(), std::move(outputValues)});
        }
        EvaluationResult lhs = broadcast(left, dimensions, node);
        if (!lhs.value)
            return lhs;
        EvaluationResult rhs = broadcast(right, dimensions, node);
        if (!rhs.value)
            return rhs;
        const ArrayValue &leftArray = *arrayOf(*lhs.value);
        const ArrayValue &rightArray = *arrayOf(*rhs.value);
        QVector<double> outputValues;
        outputValues.reserve(leftArray.values().size());
        for (std::size_t index = 0; index < leftArray.values().size(); ++index)
            outputValues.push_back(operation(leftArray.values()[index], rightArray.values()[index]));
        return success(ArrayValue {leftArray.dimensions(), leftArray.shape(), std::move(outputValues)});
    }

    template <typename Operation>
    EvaluationResult elementwise(const Value &input, const FormulaNode &node, Operation operation, bool allowMissing = false)
    {
        if (const auto *scalar = std::get_if<double>(&input)) {
            if (!allowMissing && isMissingValue(*scalar))
                return failure(&node, "NA is not supported by this operation");
            return success(operation(*scalar));
        }
        const ArrayValue &array = std::get<ArrayValue>(input);
        EvaluationResult value = broadcast(input, m_context.scope.dimensions.isEmpty() || !m_context.scope.indices.isEmpty()
                ? array.dimensions() : m_context.scope.dimensions, node);
        if (!value.value)
            return value;
        const ArrayValue &inputArray = *arrayOf(*value.value);
        ArrayValue output {inputArray.dimensions(), inputArray.shape(), inputArray.values()};
        for (double &item : output.values())
            item = operation(item);
        return success(std::move(output));
    }

    EvaluationResult unary(const UnaryNode &node)
    {
        if (node.op() == UnaryOperator::Transpose)
            return transpose(node);
        EvaluationResult operand = evaluate(node.operand());
        if (!operand.value)
            return operand;
        switch (node.op()) {
        case UnaryOperator::Positive:
            return operand;
        case UnaryOperator::Negative:
            return elementwise(*operand.value, node, [](double value) { return -value; });
        case UnaryOperator::Not:
            return elementwise(*operand.value, node, [](double value) { return truth(value) ? 0.0 : 1.0; });
            return elementwise(*operand.value, node, [](double value) { return truth(value) ? 0.0 : 1.0; });
        case UnaryOperator::Transpose:
            break;
        }
        return failure(&node, "Unknown unary operator");
    }

    EvaluationResult binary(const BinaryNode &node)
    {
        EvaluationResult left = evaluate(node.left());
        if (!left.value)
            return left;
        const bool equality = node.op() == BinaryOperator::Equal || node.op() == BinaryOperator::NotEqual;
        const auto *leftScalar = std::get_if<double>(&*left.value);
        if (leftScalar) {
            if (node.op() == BinaryOperator::And && !truth(*leftScalar))
                return success(0.0);
            if (node.op() == BinaryOperator::Or && truth(*leftScalar))
                return success(1.0);
        }
        EvaluationResult right = evaluate(node.right());
        if (!right.value)
            return right;
        return elementwise(*left.value, *right.value, node, [&node](double lhs, double rhs) {
            switch (node.op()) {
            case BinaryOperator::Power: return vensimPower(lhs, rhs);
            case BinaryOperator::Multiply: return lhs * rhs;
            case BinaryOperator::Divide: return lhs / rhs;
            case BinaryOperator::Modulo: {
                double value = std::fmod(lhs, rhs);
                if (value != 0.0 && (value < 0.0) != (rhs < 0.0))
                    value += rhs;
                return value;
            }
            case BinaryOperator::Add: return lhs + rhs;
            case BinaryOperator::Subtract: return lhs - rhs;
            case BinaryOperator::Less: return lhs < rhs ? 1.0 : 0.0;
            case BinaryOperator::LessEqual: return lhs <= rhs ? 1.0 : 0.0;
            case BinaryOperator::Greater: return lhs > rhs ? 1.0 : 0.0;
            case BinaryOperator::GreaterEqual: return lhs >= rhs ? 1.0 : 0.0;
            case BinaryOperator::Equal: return lhs == rhs ? 1.0 : 0.0;
            case BinaryOperator::NotEqual: return lhs != rhs ? 1.0 : 0.0;
            case BinaryOperator::And: return truth(lhs) && truth(rhs) ? 1.0 : 0.0;
            case BinaryOperator::Or: return truth(lhs) || truth(rhs) ? 1.0 : 0.0;
            }
            return std::numeric_limits<double>::quiet_NaN();
        }, equality);
    }

    EvaluationResult select(const Value &condition, const FormulaNode *thenNode, const FormulaNode *elseNode,
        const FormulaNode &node)
    {
        if (const auto *scalar = std::get_if<double>(&condition)) {
            if (isMissingValue(*scalar))
                return failure(&node, "NA is not supported as a condition");
            return evaluate(truth(*scalar) ? thenNode : elseNode);
        }
        EvaluationResult thenValue = evaluate(thenNode);
        if (!thenValue.value)
            return thenValue;
        EvaluationResult elseValue = evaluate(elseNode);
        if (!elseValue.value)
            return elseValue;
        return elementwise(condition, *thenValue.value, *elseValue.value, node);
    }

    EvaluationResult elementwise(const Value &condition, const Value &thenValue, const Value &elseValue,
        const FormulaNode &node)
    {
        QVector<QString> dimensions = m_context.scope.dimensions.isEmpty() || !m_context.scope.indices.isEmpty()
            ? arrayOf(condition)->dimensions() : m_context.scope.dimensions;
        EvaluationResult test = broadcast(condition, dimensions, node);
        if (!test.value)
            return test;
        EvaluationResult yes = broadcast(thenValue, dimensions, node);
        if (!yes.value)
            return yes;
        EvaluationResult no = broadcast(elseValue, dimensions, node);
        if (!no.value)
            return no;
        const ArrayValue &conditions = *arrayOf(*test.value);
        const ArrayValue &thenArray = *arrayOf(*yes.value);
        const ArrayValue &elseArray = *arrayOf(*no.value);
        ArrayValue output {conditions.dimensions(), conditions.shape(), {}};
        output.values().reserve(conditions.values().size());
        for (std::size_t index = 0; index < conditions.values().size(); ++index)
            output.values().push_back(truth(conditions.values()[index]) ? thenArray.values()[index] : elseArray.values()[index]);
        return success(std::move(output));
    }

    EvaluationResult conditional(const ConditionalNode &node)
    {
        EvaluationResult condition = evaluate(node.condition());
        if (!condition.value)
            return condition;
        return select(*condition.value, node.thenExpression(), node.elseExpression(), node);
    }

    EvaluationResult transpose(const UnaryNode &node)
    {
        EvaluationResult operand = evaluate(node.operand());
        if (!operand.value)
            return operand;
        if (std::get_if<double>(&*operand.value))
            return operand;
        const ArrayValue &input = *arrayOf(*operand.value);
        QVector<QString> dimensions = input.dimensions();
        QVector<std::size_t> shape = input.shape();
        QVector<double> values = input.values();
        std::reverse(dimensions.begin(), dimensions.end());
        std::reverse(shape.begin(), shape.end());
        const QVector<std::size_t> outputSteps = strides(shape);
        for (std::size_t flat = 0; flat < input.values().size(); ++flat) {
            const QVector<std::size_t> inputCoordinates = coordinates(flat, input.shape());
            std::size_t outputFlat = 0;
            for (std::size_t index = 0; index < inputCoordinates.size(); ++index)
                outputFlat += inputCoordinates[index] * outputSteps[shape.size() - 1 - index];
            values[outputFlat] = input.values()[flat];
        }
        return success(ArrayValue {dimensions, shape, std::move(values)});
    }

public:
    ArraySelectionResult selectArray(const FormulaNode *target, const ArrayValue &input, bool fullLastDimension)
    {
        ArraySelectionResult result;
        result.selections.resize(input.dimensions().size());
        for (std::size_t position = 0; position < result.selections.size(); ++position) {
            result.selections[position].end = input.shape()[position] - 1;
            result.selections[position].preserve = true;
        }
        if (target->kind() == FormulaNodeKind::Reference)
            return result;
        if (target->kind() != FormulaNodeKind::Subscript) {
            result.error = QStringLiteral("Array selection target is not a reference or subscript");
            result.errorSpan = target->span();
            return result;
        }
        const auto &node = *static_cast<const SubscriptNode *>(target);
        if (node.indexCount() > input.dimensions().size()) {
            result.error = QStringLiteral("Too many array subscripts");
            result.errorSpan = node.span();
            return result;
        }
        for (std::size_t position = 0; position < node.indexCount(); ++position) {
            ArraySelectionItem selection {0, input.shape()[position] - 1, false};
            if (fullLastDimension && position + 1 == node.indexCount()) {
                selection.preserve = true;
                result.selections[position] = selection;
                continue;
            }
            const FormulaNode *indexNode = node.index(position);
            if (indexNode->kind() == FormulaNodeKind::Wildcard) {
                selection.preserve = true;
            } else if (indexNode->kind() == FormulaNodeKind::Range) {
                const auto *range = static_cast<const RangeNode *>(indexNode);
                EvaluationResult first = evaluate(range->begin());
                if (!first.value) {
                    result.error = first.error;
                    result.errorSpan = first.errorSpan;
                    return result;
                }
                EvaluationResult last = evaluate(range->end());
                if (!last.value) {
                    result.error = last.error;
                    result.errorSpan = last.errorSpan;
                    return result;
                }
                const auto *begin = std::get_if<double>(&*first.value);
                const auto *end = std::get_if<double>(&*last.value);
                if (!begin || !end || !subscriptIndex(*begin, input.shape()[position], selection.begin)
                    || !subscriptIndex(*end, input.shape()[position], selection.end)
                    || selection.begin > selection.end)
                    return invalidArraySelection(std::move(result));
                selection.preserve = true;
            } else {
                bool resolved = false;
                bool preserve = false;
                QString dimensionName;
                if (indexNode->kind() == FormulaNodeKind::DimensionPosition) {
                    const auto *dimensionPosition = static_cast<const DimensionPositionNode *>(indexNode);
                    if (dimensionPosition->position() == 0
                        || dimensionPosition->position() > m_context.scope.dimensions.size())
                        return invalidArraySelection(std::move(result));
                    dimensionName = m_context.scope.dimensions[dimensionPosition->position() - 1];
                    resolved = true;
                } else if (indexNode->kind() == FormulaNodeKind::Reference) {
                    const auto *referenceNode = static_cast<const ReferenceNode *>(indexNode);
                    if (referenceNode->targetKind() == ReferenceTargetKind::Dimension) {
                        dimensionName = referenceNode->nameKey();
                        resolved = true;
                    } else if (referenceNode->targetKind() == ReferenceTargetKind::Unresolved) {
                        const Dimension *dimension = m_context.readDimension
                            ? m_context.readDimension(input.dimensions()[position]) : nullptr;
                        if (!dimension) {
                            result.error = QStringLiteral("Unknown array dimension: ") + input.dimensions()[position];
                            result.errorSpan = indexNode->span();
                            return result;
                        }
                        if (referenceNode->nameKey() == dimension->nameKey) {
                            dimensionName = dimension->nameKey;
                            resolved = true;
                        } else if (const DimensionElement *element = dimension->findElement(referenceNode->nameKey())) {
                            selection.begin = selection.end = static_cast<std::size_t>(element - dimension->elements.data());
                            resolved = true;
                        } else if (referenceNode->nameKey().contains(QChar('.'))) {
                            EvaluationResult value = reference(*referenceNode);
                            if (!value.value) {
                                result.error = value.error;
                                result.errorSpan = value.errorSpan;
                                return result;
                            }
                            const double number = *std::get_if<double>(&*value.value);
                            if (!subscriptIndex(number, input.shape()[position], selection.begin))
                                return invalidArraySelection(std::move(result));
                            selection.end = selection.begin;
                            resolved = true;
                        }
                    }
                }
                if (resolved && !dimensionName.isEmpty()) {
                    const auto scope = std::find(m_context.scope.dimensions.begin(), m_context.scope.dimensions.end(), dimensionName);
                    if (scope != m_context.scope.dimensions.end()) {
                        const std::size_t scopeIndex = static_cast<std::size_t>(scope - m_context.scope.dimensions.begin());
                        if (scopeIndex < m_context.scope.indices.size()) {
                            selection.begin = selection.end = m_context.scope.indices[scopeIndex];
                            if (selection.begin >= input.shape()[position])
                                return invalidArraySelection(std::move(result));
                        } else {
                            preserve = true;
                        }
                    } else {
                        preserve = true;
                    }
                    selection.preserve = preserve;
                } else if (!resolved) {
                    EvaluationResult value = evaluate(indexNode);
                    if (!value.value) {
                        result.error = value.error;
                        result.errorSpan = value.errorSpan;
                        return result;
                    }
                    const auto *number = std::get_if<double>(&*value.value);
                    if (!number || !subscriptIndex(*number, input.shape()[position], selection.begin))
                        return invalidArraySelection(std::move(result));
                    selection.end = selection.begin;
                }
            }
            if (node.isReduction(position))
                selection.preserve = true;
            result.selections[position] = selection;
        }
        return result;
    }

private:
    EvaluationResult subscript(const SubscriptNode &node, bool fullLastDimension = false)
    {
        EvaluationResult target = evaluate(node.target());
        if (!target.value)
            return target;
        const ArrayValue *input = arrayOf(*target.value);
        if (!input)
            return failure(&node, "Subscript target is not an array");
        const ArraySelectionResult selected = selectArray(&node, *input, fullLastDimension);
        if (!selected.error.isEmpty())
            return {std::nullopt, selected.error, selected.errorSpan};
        if (!selected.valid)
            return success(0.0);
        const auto &selections = selected.selections;
        const QVector<std::size_t> inputSteps = ArrayStorage::strides(input->shape());
        const bool sliced = std::any_of(selections.begin(), selections.end(), [](const ArraySelectionItem &selection) {
            return selection.preserve;
        });
        if (!sliced) {
            std::size_t flat = 0;
            for (std::size_t position = 0; position < selections.size(); ++position)
                flat += selections[position].begin * inputSteps[position];
            return success(input->values()[flat]);
        }
        QVector<QString> dimensions;
        QVector<std::size_t> shape;
        QVector<double> values;
        for (std::size_t position = 0; position < selections.size(); ++position) {
            if (!selections[position].preserve)
                continue;
            dimensions.push_back(input->dimensions()[position]);
            shape.push_back(selections[position].end - selections[position].begin + 1);
        }
        for (std::size_t flat = 0; flat < input->values().size(); ++flat) {
            const QVector<std::size_t> inputCoordinates = coordinates(flat, input->shape());
            bool included = true;
            std::size_t inputFlat = 0;
            for (std::size_t position = 0; position < selections.size(); ++position) {
                const std::size_t coordinate = inputCoordinates[position];
                inputFlat += coordinate * inputSteps[position];
                if (coordinate < selections[position].begin || coordinate > selections[position].end) {
                    included = false;
                    break;
                }
            }
            if (included)
                values.push_back(input->values()[inputFlat]);
        }
        if (elementCount(shape) != values.size())
            return failure(&node, "Invalid array slice");
        return success(ArrayValue {dimensions, shape, std::move(values)});
    }

    EvaluationResult arrayLiteral(const ArrayLiteralNode &node)
    {
        if (m_context.scope.dimensions.isEmpty())
            return failure(&node, "Array literal requires output dimensions");
        QVector<std::size_t> shape;
        for (const QString &name : m_context.scope.dimensions) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(name) : nullptr;
            if (!dimension)
                return failure(&node, "Unknown output dimension: " + name);
            shape.push_back(dimension->elements.size());
        }
        const std::size_t count = elementCount(shape);
        if (node.valueCount() != count)
            return failure(&node, "Array literal size does not match output dimensions");
        QVector<double> values;
        values.reserve(count);
        for (std::size_t position = 0; position < node.valueCount(); ++position) {
            const FormulaNode *item = node.value(position);
            EvaluationResult value = evaluate(item);
            if (!value.value)
                return value;
            const auto *scalar = std::get_if<double>(&*value.value);
            if (!scalar)
                return failure(item, "Array literal items must be scalar");
            values.push_back(*scalar);
        }
        if (!m_context.scope.indices.isEmpty()) {
            if (m_context.scope.indices.size() != shape.size())
                return failure(&node, "Array literal scope does not match output dimensions");
            const QVector<std::size_t> steps = strides(shape);
            std::size_t flat = 0;
            for (std::size_t index = 0; index < shape.size(); ++index) {
                if (m_context.scope.indices[index] >= shape[index])
                    return success(0.0);
                flat += m_context.scope.indices[index] * steps[index];
            }
            return success(values[flat]);
        }
        return success(ArrayValue {m_context.scope.dimensions, shape, std::move(values)});
    }

    template <typename Call>
    EvaluationResult reduce(const Call &node, const Value &input, FunctionId id)
    {
        const ArrayValue *array = arrayOf(input);
        if (!array) {
            const double scalar = *std::get_if<double>(&input);
            if (id == FunctionId::Size)
                return success(1.0);
            if (id == FunctionId::Stddev)
                return success(0.0);
            return success(scalar);
        }
        if (id == FunctionId::Size)
            return success(static_cast<double>(array->values().size()));
        const QVector<double> values = array->values();
        switch (id) {
        case FunctionId::Sum:
            return success(std::accumulate(values.begin(), values.end(), 0.0));
        case FunctionId::Prod:
            return success(std::accumulate(values.begin(), values.end(), 1.0, std::multiplies<double>()));
        case FunctionId::Mean:
            return success(std::accumulate(values.begin(), values.end(), 0.0) / values.size());
        case FunctionId::Stddev: {
            const double mean = std::accumulate(values.begin(), values.end(), 0.0) / values.size();
            double sum = 0.0;
            for (double value : values)
                sum += (value - mean) * (value - mean);
            return success(std::sqrt(sum / values.size()));
        }
        case FunctionId::Max:
            return success(*std::max_element(values.begin(), values.end()));
        case FunctionId::Min:
            return success(*std::min_element(values.begin(), values.end()));
        default:
            return failure(&node, "Unknown array reduction: " + node.nameKey());
        }
    }

    EvaluationResult rank(const FormulaNode &node, const QVector<Value> &arguments)
    {
        const auto *rankValue = std::get_if<double>(&arguments[1]);
        const ArrayValue *primary = arrayOf(arguments[0]);
        const std::size_t count = primary ? primary->values().size() : 1;
        std::size_t rankIndex = 0;
        if (!rankValue || !subscriptIndex(*rankValue, count, rankIndex))
            return success(0.0);
        const QVector<double> primaryValues = primary ? primary->values() : QVector<double> {};
        QVector<std::size_t> order(count);
        std::iota(order.begin(), order.end(), 0);
        EvaluationResult alignedSecondary;
        const ArrayValue *secondary = nullptr;
        if (arguments.size() == 3 && primary) {
            alignedSecondary = broadcast(arguments[2], primary->dimensions(), node);
            if (!alignedSecondary.value)
                return alignedSecondary;
            secondary = arrayOf(*alignedSecondary.value);
        } else if (arguments.size() == 3) {
            secondary = arrayOf(arguments[2]);
        }
        if (arguments.size() == 3 && !std::get_if<double>(&arguments[2]) && (!secondary || secondary->values().size() != count))
            return failure(&node, "RANK arrays must have the same number of elements");
        const QVector<double> secondaryValues = secondary ? secondary->values() : QVector<double> {};
        std::sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
            if (rankPrimaryValue(arguments, primaryValues, left) != rankPrimaryValue(arguments, primaryValues, right))
                return rankPrimaryValue(arguments, primaryValues, left) < rankPrimaryValue(arguments, primaryValues, right);
            if (secondary && secondaryValues[left] != secondaryValues[right])
                return secondaryValues[left] < secondaryValues[right];
            return left < right;
        });
        return success(static_cast<double>(order[rankIndex] + 1));
    }

    std::optional<std::size_t> fixedSubscriptPosition(const FormulaNode *node,
        const Dimension *expectedDimension = nullptr) const
    {
        if (node->kind() == FormulaNodeKind::Number) {
            const double value = static_cast<const NumberNode *>(node)->value();
            if (value >= 1.0 && std::floor(value) == value)
                return static_cast<std::size_t>(value);
            return 0;
        }
        if (node->kind() != FormulaNodeKind::Reference)
            return std::nullopt;
        const auto &reference = static_cast<const ReferenceNode &>(*node);
        if (reference.targetKind() == ReferenceTargetKind::DimensionElement)
            return static_cast<const BoundReferenceNode &>(reference).element();
        const int separator = reference.nameKey().indexOf('.');
        const Dimension *dimension = expectedDimension;
        QString elementName = reference.nameKey();
        if (separator >= 0) {
            dimension = m_context.readDimension ? m_context.readDimension(reference.nameKey().left(separator)) : nullptr;
            elementName = reference.nameKey().mid(separator + 1);
        }
        const DimensionElement *element = dimension ? dimension->findElement(elementName) : nullptr;
        return element ? std::optional<std::size_t>(element - dimension->elements.data() + 1) : std::nullopt;
    }

    EvaluationResult vectorMapSource(const FormulaNode *node, std::size_t &base)
    {
        if (node->kind() != FormulaNodeKind::Subscript)
            return failure(node, "VECTOR ELM MAP requires a subscripted array source");
        const auto &subscriptNode = static_cast<const SubscriptNode &>(*node);
        EvaluationResult source = evaluate(subscriptNode.target());
        const ArrayValue *vector = source.value ? arrayOf(*source.value) : nullptr;
        if (!vector || !validArray(*vector))
            return source.value ? failure(node, "VECTOR ELM MAP requires an array source") : source;
        if (subscriptNode.indexCount() > vector->dimensions().size())
            return failure(node, "Too many VECTOR ELM MAP source subscripts");
        const QVector<std::size_t> steps = ArrayStorage::strides(vector->shape());
        base = 0;
        for (std::size_t position = 0; position < subscriptNode.indexCount(); ++position) {
            const FormulaNode *indexNode = subscriptNode.index(position);
            if (indexNode->kind() == FormulaNodeKind::Wildcard)
                continue;
            if (indexNode->kind() == FormulaNodeKind::Range)
                indexNode = static_cast<const RangeNode *>(indexNode)->begin();
            const Dimension *dimension = m_context.readDimension
                ? m_context.readDimension(vector->dimensions()[position]) : nullptr;
            auto index = fixedSubscriptPosition(indexNode, dimension);
            if (!index) {
                EvaluationResult evaluated = evaluate(indexNode);
                const double *value = evaluated.value ? std::get_if<double>(&*evaluated.value) : nullptr;
                std::size_t converted = 0;
                if (!value || !subscriptIndex(*value, vector->shape()[position], converted))
                    return failure(indexNode, "Invalid VECTOR ELM MAP source subscript");
                index = converted + 1;
            }
            if (*index == 0 || *index > vector->shape()[position])
                return failure(indexNode, "Invalid VECTOR ELM MAP source subscript");
            base += (*index - 1) * steps[position];
        }
        return source;
    }

    EvaluationResult vectorLookupSource(const FormulaNode *node)
    {
        if (node->kind() != FormulaNodeKind::Subscript)
            return failure(node, "VECTOR LOOKUP requires a subscripted array source");
        return subscript(static_cast<const SubscriptNode &>(*node), true);
    }

    EvaluationResult vectorElmMap(const FormulaNode &node, const QVector<Value> &arguments, std::size_t base)
    {
        const ArrayValue *vector = arrayOf(arguments[0]);
        if (!vector || !validArray(*vector))
            return failure(&node, "VECTOR ELM MAP requires an array source");
        if (const auto *offset = std::get_if<double>(&arguments[1])) {
            const auto value = mappedVectorValue(*vector, base, *offset);
            return value ? success(*value) : failure(&node, "VECTOR ELM MAP offset is outside the source array");
        }
        const ArrayValue &offsets = *arrayOf(arguments[1]);
        QVector<double> values(offsets.values().size());
        for (int index = 0; index < offsets.values().size(); ++index) {
            const auto value = mappedVectorValue(*vector, base, offsets.values()[index]);
            if (!value)
                return failure(&node, "VECTOR ELM MAP offset is outside the source array");
            values[index] = *value;
        }
        return success(ArrayValue {offsets.dimensions(), offsets.shape(), std::move(values)});
    }

    EvaluationResult vectorSelect(const CallNode &node, const QVector<Value> &arguments)
    {
        const ArrayValue *selection = arrayOf(arguments[0]);
        const ArrayValue *expression = arrayOf(arguments[1]);
        if (!selection || !expression || !validArray(*selection) || !validArray(*expression))
            return failure(&node, "VECTOR SELECT requires array selection and expression arguments");
        QVector<QString> outputDimensions;
        QVector<QString> reductions;
        for (int argument = 0; argument < 2; ++argument) {
            const FormulaNode *source = node.argument(argument);
            const ArrayValue &array = argument == 0 ? *selection : *expression;
            if (source->kind() != FormulaNodeKind::Subscript)
                return failure(&node, "VECTOR SELECT arguments require reduction subscripts");
            const auto &subscriptNode = static_cast<const SubscriptNode &>(*source);
            if (subscriptNode.indexCount() != array.dimensions().size())
                return failure(&node, "VECTOR SELECT requires explicit complete array subscripts");
            bool hasReduction = false;
            for (std::size_t position = 0; position < subscriptNode.indexCount(); ++position) {
                const QString &name = array.dimensions()[position];
                if (subscriptNode.isReduction(position)) {
                    hasReduction = true;
                    if (!reductions.contains(name))
                        reductions.push_back(name);
                } else if (!outputDimensions.contains(name)) {
                    outputDimensions.push_back(name);
                }
            }
            if (!hasReduction)
                return failure(&node, "VECTOR SELECT arguments require at least one reduction subscript");
        }
        const auto *missing = std::get_if<double>(&arguments[2]);
        const auto *actionValue = std::get_if<double>(&arguments[3]);
        const auto *errorValue = std::get_if<double>(&arguments[4]);
        if (!missing || !actionValue || !errorValue || !std::isfinite(*actionValue) || !std::isfinite(*errorValue)
            || std::floor(*actionValue) != *actionValue || *actionValue < 0.0 || *actionValue > 10.0
            || std::floor(*errorValue) != *errorValue || *errorValue < 0.0 || *errorValue > 3.0)
            return failure(&node, "Invalid VECTOR SELECT action");
        const int action = static_cast<int>(*actionValue);
        const int errorAction = static_cast<int>(*errorValue);

        QVector<std::size_t> outputShape;
        QVector<std::size_t> evaluationShape;
        for (const QString &name : outputDimensions) {
            const std::size_t size = vectorSelectShapeOf(*selection, *expression, name);
            outputShape.push_back(size);
            evaluationShape.push_back(size);
        }
        QVector<QString> evaluationDimensions = outputDimensions;
        for (const QString &name : reductions) {
            evaluationDimensions.push_back(QChar(0x1f) + name);
            evaluationShape.push_back(vectorSelectShapeOf(*selection, *expression, name));
        }
        const auto selectionOperand = bindVectorSelectOperand(node, *selection, *expression, 0, evaluationDimensions);
        const auto expressionOperand = bindVectorSelectOperand(node, *selection, *expression, 1, evaluationDimensions);
        if (!selectionOperand || !expressionOperand)
            return failure(&node, "VECTOR SELECT array dimensions are incompatible");
        const QVector<std::size_t> reductionShape = evaluationShape.mid(outputDimensions.size());
        const std::size_t outputCount = elementCount(outputShape);
        const std::size_t reductionCount = elementCount(reductionShape);
        QVector<double> output(outputCount);
        for (std::size_t outputFlat = 0; outputFlat < outputCount; ++outputFlat) {
            const QVector<std::size_t> outputCoordinates = coordinates(outputFlat, outputShape);
            std::size_t selectedCount = 0;
            double result = action == 1 || action == 5 || action == 7 ? 1.0 : 0.0;
            for (std::size_t reductionFlat = 0; reductionFlat < reductionCount; ++reductionFlat) {
                const QVector<std::size_t> reductionCoordinates = coordinates(reductionFlat, reductionShape);
                QVector<std::size_t> combined(evaluationDimensions.size());
                for (std::size_t index = 0; index < outputCoordinates.size(); ++index)
                    combined[index] = outputCoordinates[index];
                for (std::size_t index = 0; index < reductionCoordinates.size(); ++index)
                    combined[outputDimensions.size() + index] = reductionCoordinates[index];
                const double selector = vectorSelectOperandValue(*selectionOperand, combined);
                if (selector == 0.0)
                    continue;
                ++selectedCount;
                if (selectedCount > 1 && (errorAction == 2 || errorAction == 3))
                    return failure(&node, "VECTOR SELECT found more than one selected element");
                const double item = vectorSelectOperandValue(*expressionOperand, combined);
                const double weighted = selector * item;
                switch (action) {
                case 0: result += weighted; break;
                case 1: result *= weighted; break;
                case 2: result = selectedCount == 1 ? weighted : std::min(result, weighted); break;
                case 3: result = selectedCount == 1 ? weighted : std::max(result, weighted); break;
                case 4: result += weighted; break;
                case 5: result *= std::pow(item, selector); break;
                case 6: result += item; break;
                case 7: result *= item; break;
                case 8: result = selectedCount == 1 ? item : std::min(result, item); break;
                case 9: result = selectedCount == 1 ? item : std::max(result, item); break;
                case 10: result += item; break;
                default: break;
                }
            }
            if (selectedCount == 0) {
                if (errorAction == 1 || errorAction == 3)
                    return failure(&node, "VECTOR SELECT found no selected elements");
                output[outputFlat] = *missing;
            } else {
                if (action == 4 || action == 10)
                    result /= selectedCount;
                output[outputFlat] = result;
            }
        }
        if (outputDimensions.isEmpty())
            return success(output[0]);
        return success(ArrayValue {outputDimensions, outputShape, std::move(output)});
    }

    EvaluationResult invertMatrix(const FormulaNode &node, const QVector<Value> &arguments)
    {
        const ArrayValue *matrix = arrayOf(arguments[0]);
        const auto *sizeValue = std::get_if<double>(&arguments[1]);
        if (!matrix || !validArray(*matrix) || matrix->dimensions().size() < 2 || !sizeValue
            || !std::isfinite(*sizeValue) || *sizeValue < 1.0 || std::floor(*sizeValue) != *sizeValue
            || *sizeValue > static_cast<double>(std::numeric_limits<int>::max()))
            return failure(&node, "INVERT MATRIX requires an array and a positive integer size");
        const std::size_t size = static_cast<std::size_t>(*sizeValue);
        if (size > std::numeric_limits<std::size_t>::max() / size
            || matrix->shape()[matrix->shape().size() - 2] != size || matrix->shape().back() != size)
            return failure(&node, "INVERT MATRIX requires square trailing dimensions");
        const std::size_t matrixSize = size * size;
        if (matrixSize > static_cast<std::size_t>(std::numeric_limits<int>::max())
            || matrix->values().size() % static_cast<int>(matrixSize) != 0)
            return failure(&node, "Invalid INVERT MATRIX batch size");
        if (std::any_of(matrix->values().begin(), matrix->values().end(),
                [](double value) { return !std::isfinite(value); }))
            return failure(&node, "INVERT MATRIX input is singular or non-finite");
        using RowMajorMatrix = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
        QVector<double> output(matrix->values().size(), 0.0);
        for (int batch = 0; batch < matrix->values().size(); batch += static_cast<int>(matrixSize)) {
            const Eigen::Map<const RowMajorMatrix> input(matrix->values().constData() + batch,
                static_cast<Eigen::Index>(size), static_cast<Eigen::Index>(size));
            const Eigen::FullPivLU<RowMajorMatrix> decomposition(input);
            if (!decomposition.isInvertible())
                return failure(&node, "INVERT MATRIX input is singular or non-finite");
            const RowMajorMatrix inverse = decomposition.inverse();
            if (!inverse.allFinite())
                return failure(&node, "INVERT MATRIX input is singular or non-finite");
            Eigen::Map<RowMajorMatrix> destination(output.data() + batch,
                static_cast<Eigen::Index>(size), static_cast<Eigen::Index>(size));
            destination = inverse;
        }
        return success(ArrayValue {matrix->dimensions(), matrix->shape(), std::move(output)});
    }

    EvaluationResult vectorSortOrder(const FormulaNode &node, const QVector<Value> &arguments, bool rank)
    {
        const ArrayValue *vector = arrayOf(arguments[0]);
        const auto *direction = std::get_if<double>(&arguments[1]);
        if (!vector || !validArray(*vector) || vector->dimensions().isEmpty() || vector->shape().back() == 0
            || !direction || !std::isfinite(*direction))
            return failure(&node, "Vector ordering requires an array and a finite direction");
        const int count = static_cast<int>(vector->shape().back());
        QVector<double> output(vector->values().size());
        for (int batch = 0; batch < vector->values().size() / count; ++batch) {
            QVector<std::size_t> order(count);
            std::iota(order.begin(), order.end(), 0);
            const int base = batch * count;
            std::stable_sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
                const double lhs = vector->values()[base + left];
                const double rhs = vector->values()[base + right];
                return *direction > 0.0 ? lhs < rhs : lhs > rhs;
            });
            if (rank) {
                for (int position = 0; position < count; ++position)
                    output[base + order[position]] = position + 1.0;
            } else {
                for (int position = 0; position < count; ++position)
                    output[base + position] = static_cast<double>(order[position]);
            }
        }
        return success(ArrayValue {vector->dimensions(), vector->shape(), std::move(output)});
    }

    EvaluationResult vectorReorder(const FormulaNode &node, const QVector<Value> &arguments)
    {
        const ArrayValue *vector = arrayOf(arguments[0]);
        const ArrayValue *order = arrayOf(arguments[1]);
        if (!vector || !order || !validArray(*vector) || !validArray(*order)
            || vector->dimensions().isEmpty() || order->dimensions().isEmpty()
            || vector->shape().back() == 0 || vector->shape().back() != order->shape().back()
            || vector->values().size() != order->values().size())
            return failure(&node, "VECTOR REORDER requires equally sized arrays");
        const int count = static_cast<int>(vector->shape().back());
        QVector<double> output(vector->values().size());
        for (int index = 0; index < order->values().size(); ++index) {
            const double position = order->values()[index];
            if (!std::isfinite(position) || position < 0.0 || std::floor(position) != position
                || position >= static_cast<double>(count))
                return failure(&node, "VECTOR REORDER order is outside the source vector");
            const int batchBase = index / count * count;
            output[index] = vector->values()[batchBase + static_cast<std::size_t>(position)];
        }
        return success(ArrayValue {order->dimensions(), order->shape(), std::move(output)});
    }

    bool validVectorLookupSource(const FormulaNode *node) const
    {
        if (node->kind() != FormulaNodeKind::Subscript)
            return false;
        const auto &subscript = static_cast<const SubscriptNode &>(*node);
        if (subscript.indexCount() == 0)
            return false;
        const FormulaNode *last = subscript.index(subscript.indexCount() - 1);
        if (last->kind() == FormulaNodeKind::Wildcard)
            return true;
        if (last->kind() == FormulaNodeKind::Range)
            last = static_cast<const RangeNode *>(last)->begin();
        const auto position = fixedSubscriptPosition(last);
        return position && *position == 1;
    }

    EvaluationResult vectorLookup(const FormulaNode &node, const FormulaNode *source,
        const QVector<Value> &arguments)
    {
        const ArrayValue *vector = arrayOf(arguments[0]);
        if (!vector || !validArray(*vector) || vector->dimensions().isEmpty()
            || !validVectorLookupSource(source))
            return failure(&node, "VECTOR LOOKUP requires the first element of an array vector");
        const auto *minimum = std::get_if<double>(&arguments[2]);
        const auto *maximum = std::get_if<double>(&arguments[3]);
        const auto *modeValue = std::get_if<double>(&arguments[4]);
        if (!minimum || !maximum || !modeValue || !std::isfinite(*minimum) || !std::isfinite(*maximum)
            || *minimum >= *maximum || !std::isfinite(*modeValue) || std::floor(*modeValue) != *modeValue
            || *modeValue < 0.0 || *modeValue > 9.0)
            return failure(&node, "Invalid VECTOR LOOKUP range or mode");
        const int mode = static_cast<int>(*modeValue);
        const int count = static_cast<int>(vector->shape().back());
        if (count < 2)
            return failure(&node, "VECTOR LOOKUP requires at least two finite values");
        QVector<double> x(count);
        for (int index = 0; index < count; ++index)
            x[index] = *minimum + (*maximum - *minimum) * index / (count - 1);
        const int batches = vector->values().size() / count;
        if (batches == 1) {
            auto table = LookupDefinition::create(std::move(x), vector->values(), LookupKind::Continuous);
            if (!table)
                return failure(&node, "VECTOR LOOKUP requires at least two finite values");
            return elementwise(arguments[1], node, [&table, minimum = *minimum, mode](double input) {
                return evaluateVectorLookup(*table, input, minimum, mode);
            }, mode >= 5);
        }

        QVector<QString> dimensions = vector->dimensions();
        QVector<std::size_t> shape = vector->shape();
        dimensions.removeLast();
        shape.removeLast();
        EvaluationResult inputs = broadcast(arguments[1], dimensions, node);
        if (!inputs.value)
            return inputs;
        const ArrayValue *inputArray = arrayOf(*inputs.value);
        if (inputArray && inputArray->values().size() != batches)
            return failure(&node, "VECTOR LOOKUP input dimensions are incompatible");
        QVector<double> output(batches);
        for (int batch = 0; batch < batches; ++batch) {
            auto table = LookupDefinition::create(x, vector->values().mid(batch * count, count),
                LookupKind::Continuous);
            if (!table)
                return failure(&node, "VECTOR LOOKUP requires at least two finite values");
            const double input = inputArray ? inputArray->values()[batch] : *std::get_if<double>(&*inputs.value);
            output[batch] = evaluateVectorLookup(*table, input, *minimum, mode);
        }
        return success(ArrayValue {dimensions, shape, std::move(output)});
    }

    template <typename Call, typename Reader>
    EvaluationResult lookup(const Call &node, Reader evaluateOne, std::size_t argumentPosition = 0)
    {
        EvaluationResult input = evaluate(node.argument(argumentPosition));
        if (!input.value)
            return input;
        if (const auto *scalar = std::get_if<double>(&*input.value)) {
            const auto value = evaluateOne(*scalar);
            return value ? success(*value) : failure(&node, "Unknown function: " + node.nameKey());
        }
        const ArrayValue &inputArray = *arrayOf(*input.value);
        ArrayValue output {inputArray.dimensions(), inputArray.shape(), inputArray.values()};
        for (double &value : output.values()) {
            const auto evaluated = evaluateOne(value);
            if (!evaluated)
                return failure(&node, "Unknown function: " + node.nameKey());
            value = *evaluated;
        }
        return success(std::move(output));
    }

    EvaluationResult lookupArea(const LookupCallNode &node)
    {
        EvaluationResult start = evaluate(node.argument(1));
        EvaluationResult end = evaluate(node.argument(2));
        if (!start.value)
            return start;
        if (!end.value)
            return end;
        if (const auto *left = std::get_if<double>(&*start.value)) {
            if (const auto *right = std::get_if<double>(&*end.value))
                return success(node.lookup()->area(*left, *right));
        }
        return elementwise(*start.value, *end.value, node, [&node](double left, double right) {
            return node.lookup()->area(left, right);
        });
    }

    EvaluationResult lookupSlope(const LookupCallNode &node)
    {
        EvaluationResult input = evaluate(node.argument(1));
        EvaluationResult mode = evaluate(node.argument(2));
        if (!input.value)
            return input;
        if (!mode.value)
            return mode;
        const auto *modeArray = std::get_if<ArrayValue>(&*mode.value);
        if (modeArray) {
            for (const double value : modeArray->values()) {
                if (!isMissingValue(value) && (!std::isfinite(value) || (value != -1.0 && value != 0.0 && value != 1.0)))
                    return failure(&node, "LOOKUP SLOPE mode must be -1, 0 or 1");
            }
        } else {
            const double value = *std::get_if<double>(&*mode.value);
            if (!isMissingValue(value) && (!std::isfinite(value) || (value != -1.0 && value != 0.0 && value != 1.0)))
                return failure(&node, "LOOKUP SLOPE mode must be -1, 0 or 1");
        }
        return elementwise(*input.value, *mode.value, node, [&node](double value, double modeValue) {
            if (isMissingValue(value) || isMissingValue(modeValue))
                return missingValue();
            return node.lookup()->slope(value, static_cast<int>(modeValue));
        }, true);
    }

    EvaluationResult mappedResult(const FormulaNode &node, double value)
    {
        return success(value);
    }

    EvaluationResult mappedResult(const FormulaNode &node, const std::optional<double> &value)
    {
        return value ? success(*value) : failure(&node, "Invalid random distribution parameters");
    }

    template <std::size_t N, typename Call, typename Operation>
    EvaluationResult evaluateMappedItem(const Call &node, Operation &operation,
        QVector<ArrayElementView> &arguments,
        std::array<double, N> &values,
        QVector<double> &outputValues, std::size_t outputFlat,
        const QVector<std::size_t> *outputCoordinates, std::size_t firstArgument = 0)
    {
        for (int position = static_cast<int>(firstArgument); position < node.argumentCount(); ++position) {
            const auto item = outputCoordinates ? arguments[position - firstArgument].atCoordinates(*outputCoordinates)
                : arguments[position - firstArgument].at(outputFlat);
            if (!item)
                return failure(&node, "Invalid function array element");
            values[position] = *item;
            if (isMissingValue(values[position]))
                return failure(&node, "NA is not supported by this function");
        }
        EvaluationResult mapped = mappedResult(node, operation(values));
        if (!mapped.value)
            return mapped;
        outputValues[outputFlat] = std::get<double>(*mapped.value);
        return success(0.0);
    }

    template <std::size_t N, typename Call, typename Operation>
    EvaluationResult mappedFunctionN(const Call &node, FunctionId id, Operation operation, std::size_t firstArgument = 0)
    {
        ExecutionStack &stack = m_context.executionStack;
        const ExecutionStackGuard guard(stack);
        const std::size_t base = stack.mark().values;
        QVector<QString> dimensions;
        for (int position = static_cast<int>(firstArgument); position < node.argumentCount(); ++position) {
            EvaluationResult input = evaluate(node.argument(position));
            if (!input.value)
                return input;
            if (dimensions.isEmpty()) {
                if (const ArrayValue *array = arrayOf(*input.value))
                    dimensions = array->dimensions();
            }
            if (!stack.pushValue(std::move(*input.value)))
                return failure(&node, "Execution stack overflow");
        }
        if (dimensions.isEmpty() && m_context.scope.indices.isEmpty())
            dimensions = m_context.scope.dimensions;
        std::array<double, N> values {};
        if (dimensions.isEmpty()) {
            for (int position = static_cast<int>(firstArgument); position < node.argumentCount(); ++position) {
                values[position] = std::get<double>(stack.directValue(base + position - firstArgument));
                if (isMissingValue(values[position]))
                    return failure(&node, "NA is not supported by this function");
            }
            return mappedResult(node, operation(values));
        }
        const auto shape = shapeFor(dimensions);
        if (!shape)
            return failure(&node, "Unknown function array dimension");
        QVector<ArrayElementView> arguments;
        arguments.reserve(node.argumentCount());
        for (int position = static_cast<int>(firstArgument); position < node.argumentCount(); ++position) {
            ArrayElementView view(m_context, stack.directValue(base + position - firstArgument), dimensions, *shape);
            if (!view.valid())
                return failure(&node, "Array dimensions are incompatible");
            arguments.push_back(std::move(view));
        }
        QVector<double> outputValues(elementCount(*shape));
        const bool ordered = id == FunctionId::Random || id == FunctionId::Normal
            || id == FunctionId::Lognormal || id == FunctionId::Poisson || id == FunctionId::Exprnd
            || isExtendedRandomFunction(id);
        if (ordered) {
            for (std::size_t flat = 0; flat < outputValues.size(); ++flat) {
                const QVector<std::size_t> outputCoordinates = coordinates(flat, *shape);
                EvaluationResult result = evaluateMappedItem(node, operation, arguments, values, outputValues, flat,
                    &outputCoordinates, firstArgument);
                if (!result.value)
                    return result;
            }
        } else {
            for (std::size_t flat = 0; flat < outputValues.size(); ++flat) {
                EvaluationResult result = evaluateMappedItem(node, operation, arguments, values, outputValues, flat,
                    nullptr, firstArgument);
                if (!result.value)
                    return result;
            }
        }
        return success(ArrayValue {dimensions, *shape, std::move(outputValues)});
    }

    template <typename Call, typename Operation>
    EvaluationResult mappedFunction(const Call &node, FunctionId id, Operation operation)
    {
        return mappedFunctionN<ExecutionStack::maximumTimeFunctionArguments>(node, id, operation);
    }

    std::optional<quint32> streamId(double value) const
    {
        if (!std::isfinite(value) || value < 0.0 || std::floor(value) != value || value > 2147483647.0)
            return std::nullopt;
        return static_cast<quint32>(value);
    }

    template <typename Call>
    std::optional<quint32> streamId(const Call &node,
        const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values, FunctionId id) const
    {
        const int position = id == FunctionId::Poisson || id == FunctionId::Exprnd ? 1 : 2;
        return node.argumentCount() > position ? streamId(values[position]) : std::optional<quint32>(0);
    }

    EvaluationResult simultaneous(const SimultaneousNode &node)
    {
        if (!m_context.simultaneousIteration || !node.group()
            || m_context.simultaneousGroup != static_cast<int>(*node.group()))
            return failure(&node, "SIMULTANEOUS requires an iterative task group");
        return evaluate(node.argument(0));
    }

    Value dataQueryResult(Value value, const DataQueryNode &node)
    {
        const auto *scalar = std::get_if<double>(&value);
        if (scalar && isMissingValue(*scalar) && !node.dataDimensions().isEmpty()) {
            return ArrayValue {node.dataDimensions(), node.dataShape(),
                QVector<double>(static_cast<int>(ArrayStorage::elementCount(node.dataShape())), missingValue())};
        }
        return value;
    }

    EvaluationResult dataQuery(const DataQueryNode &node)
    {
        QVector<double> arguments;
        arguments.reserve(node.argumentCount());
        for (std::size_t position = 0; position < node.argumentCount(); ++position) {
            EvaluationResult value = evaluate(node.argument(position));
            if (!value.value)
                return value;
            const auto *scalar = std::get_if<double>(&*value.value);
            if (!scalar)
                return failure(&node, "GET DATA numeric arguments must be scalar");
            arguments.push_back(*scalar);
        }
        if (!node.data())
            return success(missingValue());
        if (!node.dataIndex() || !m_context.dataPlans || *node.dataIndex() >= m_context.dataPlans->size())
            return failure(&node, "Invalid GET DATA plan binding");
        const DataSeries &series = m_context.dataPlans->at(*node.dataIndex()).series;
        switch (node.operation()) {
        case FunctionId::GetDataAtTime:
            return success(dataQueryResult(dataAtTime(series, arguments[0]), node));
        case FunctionId::GetDataBetweenTimes: {
            const double modeValue = arguments[1];
            if (modeValue != -1.0 && modeValue != 0.0 && modeValue != 1.0)
                return failure(&node, "GET DATA BETWEEN TIMES mode must be -1, 0 or 1");
            const DataInterpolationMode mode = modeValue < 0.0 ? DataInterpolationMode::HoldBackward
                : modeValue > 0.0 ? DataInterpolationMode::LookForward : DataInterpolationMode::Interpolate;
            return success(dataQueryResult(dataBetweenTimes(series, arguments[0], mode), node));
        }
        case FunctionId::GetDataFirstTime:
            return success(dataFirstTime(series));
        case FunctionId::GetDataLastTime:
            return success(dataLastTime(series));
        case FunctionId::GetDataTotalPoints:
            return success(static_cast<double>(dataTotalPoints(series)));
        case FunctionId::GetDataMin:
            return success(dataMin(series, arguments[0], arguments[1]));
        case FunctionId::GetDataMax:
            return success(dataMax(series, arguments[0], arguments[1]));
        case FunctionId::GetDataMean:
            return success(dataMean(series, arguments[0], arguments[1]));
        case FunctionId::GetDataMedian:
            return success(dataMedian(series, arguments[0], arguments[1]));
        case FunctionId::GetDataStdv:
            return success(dataStdv(series, arguments[0], arguments[1]));
        default:
            return failure(&node, "Unknown GET DATA operation");
        }
    }

    EvaluationResult call(const CallNode &node)
    {
        if (node.targetKind() == CallTargetKind::Unresolved) {
            if (const FunctionSignature *signature = findFunctionSignature(node.nameKey())) {
                if (signature->stateKind == FunctionStateKind::None && signature->id != FunctionId::Self
                    && signature->id != FunctionId::Lookup && !isDataQueryFunction(signature->id))
                    return builtin(node, *signature);
                return failure(&node, "Function is not supported: " + node.nameKey());
            }
            if (node.outputCount() > 0)
                return failure(&node, "Output arguments require bound evaluation");
            if (m_context.readLookup && node.argumentCount() == 1) {
                return lookup(node, [this, &node](double value) -> std::optional<double> {
                    return m_context.readLookup(node.nameKey(), value);
                });
            }
            return failure(&node, "Unknown function: " + node.nameKey());
        }

        const auto &bound = static_cast<const BoundCallNode &>(node);
        switch (node.targetKind()) {
        case CallTargetKind::Builtin:
            switch (bound.stateKind()) {
            case FunctionStateKind::None: {
                const auto &builtinCall = static_cast<const BuiltinCallNode &>(node);
                return builtin(builtinCall, builtinCall.signature());
            }
            case FunctionStateKind::Delay:
                return delay(static_cast<const DelayNode &>(node));
            case FunctionStateKind::CachedValue:
                return cachedValue(static_cast<const CachedValueNode &>(node));
            case FunctionStateKind::IntegratedState:
                return integratedState(static_cast<const IntegratedStateNode &>(node));
            case FunctionStateKind::ArrayShift:
                return arrayShift(static_cast<const ArrayShiftNode &>(node));
            case FunctionStateKind::ConveyorState:
                return conveyorState(static_cast<const ConveyorStateNode &>(node));
            case FunctionStateKind::QueueState:
                return queueState(static_cast<const QueueStateNode &>(node));
            case FunctionStateKind::Simultaneous:
                return simultaneous(static_cast<const SimultaneousNode &>(node));
            case FunctionStateKind::FindZero:
                return failure(&node, "FIND ZERO requires an iterative task group");
            case FunctionStateKind::Depreciation:
                return evaluateDepreciation(static_cast<const DepreciationNode &>(node), m_context);
            case FunctionStateKind::Irr:
                return evaluateIrr(static_cast<const IrrNode &>(node), m_context);
            }
            break;
        case CallTargetKind::Lookup: {
            const auto &lookupCall = static_cast<const LookupCallNode &>(node);
            if (!lookupCall.lookup())
                return failure(&node, "Invalid Lookup definition");
            switch (lookupCall.operation()) {
            case FunctionId::Lookup:
                return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                    return lookupCall.lookup()->evaluate(value);
                });
            case FunctionId::LookupExtrapolate:
                return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                    return lookupCall.lookup()->evaluateExtrapolate(value);
                }, 1);
            case FunctionId::LookupForward:
                return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                    return lookupCall.lookup()->evaluateForward(value);
                }, 1);
            case FunctionId::LookupBackward:
                return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                    return lookupCall.lookup()->evaluateBackward(value);
                }, 1);
            case FunctionId::LookupArea:
                return lookupArea(lookupCall);
            case FunctionId::LookupInvert:
                return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                    return lookupCall.lookup()->invert(value);
                }, 1);
            case FunctionId::LookupSlope:
                return lookupSlope(lookupCall);
            case FunctionId::RandomLookup:
                return randomLookup(lookupCall);
            default:
                return failure(&node, "Unsupported Lookup operation: " + node.nameKey());
            }
        }
        case CallTargetKind::DataQuery:
            return dataQuery(static_cast<const DataQueryNode &>(node));
        case CallTargetKind::Unresolved:
            break;
        }
        return failure(&node, "Unknown bound call");
    }

    EvaluationResult sampleIfTrue(const CachedValueNode &node)
    {
        if (!m_context.cachedValuePlans || !m_context.cachedValues || !m_context.cachedValueInitialized
            || node.state() >= m_context.cachedValuePlans->size())
            return failure(&node, "Invalid SAMPLE IF TRUE state binding");
        CachedValuePlan &plan = (*m_context.cachedValuePlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid SAMPLE IF TRUE array element");
        EvaluationResult condition = evaluate(node.argument(0));
        if (!condition.value)
            return condition;
        if (!ensureCachedShape(plan, *condition.value))
            return failure(&node, "SAMPLE IF TRUE array shape is invalid or changed");
        const ArrayElementView conditionView(m_context, *condition.value, plan.dimensions, plan.shape);
        if (!conditionView.valid())
            return failure(&node, "Invalid SAMPLE IF TRUE condition");

        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        bool needInput = false;
        bool needInitial = false;
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            const auto selected = conditionView.at(flat);
            if (!selected)
                return failure(&node, "Invalid SAMPLE IF TRUE condition");
            if (isMissingValue(*selected))
                return failure(&node, "NA is not supported as a SAMPLE IF TRUE condition");
            if (truth(*selected)) {
                needInput = true;
            } else if (!m_context.cachedValueInitialized->at(plan.base + flat)) {
                needInitial = true;
            }
        }

        EvaluationResult input;
        std::optional<ArrayElementView> inputView;
        if (needInput) {
            input = evaluate(node.argument(1));
            if (!input.value)
                return input;
            inputView.emplace(m_context, *input.value, plan.dimensions, plan.shape);
            if (!inputView->valid())
                return failure(&node, "Invalid SAMPLE IF TRUE input");
        }
        EvaluationResult initial;
        std::optional<ArrayElementView> initialView;
        if (needInitial) {
            initial = evaluate(node.argument(2));
            if (!initial.value)
                return initial;
            initialView.emplace(m_context, *initial.value, plan.dimensions, plan.shape);
            if (!initialView->valid())
                return failure(&node, "Invalid SAMPLE IF TRUE initial value");
        }

        const bool singleValue = currentElement || plan.dimensions.isEmpty();
        QVector<double> outputValues;
        if (!singleValue)
            outputValues.reserve(static_cast<int>(count));
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            const std::size_t slot = plan.base + flat;
            const auto selected = conditionView.at(flat);
            if (truth(*selected)) {
                const auto value = inputView->at(flat);
                if (!value)
                    return failure(&node, "Invalid SAMPLE IF TRUE input");
                (*m_context.cachedValues)[slot] = *value;
                (*m_context.cachedValueInitialized)[slot] = true;
            } else if (!m_context.cachedValueInitialized->at(slot)) {
                const auto value = initialView->at(flat);
                if (!value)
                    return failure(&node, "Invalid SAMPLE IF TRUE initial value");
                (*m_context.cachedValues)[slot] = *value;
                (*m_context.cachedValueInitialized)[slot] = true;
            }
            if (!singleValue)
                outputValues.push_back(m_context.cachedValues->at(slot));
        }
        if (singleValue)
            return success(m_context.cachedValues->at(plan.base + firstFlat));
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(outputValues)});
    }

    EvaluationResult previousValue(const CachedValueNode &node)
    {
        if (!m_context.cachedValuePlans || !m_context.cachedValues || !m_context.cachedValueInitialized
            || node.state() >= m_context.cachedValuePlans->size())
            return failure(&node, "Invalid PREVIOUS state binding");
        CachedValuePlan &plan = (*m_context.cachedValuePlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid PREVIOUS array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        std::size_t count = currentElement ? 1 : plan.count;
        bool initialize = false;
        for (std::size_t offset = 0; offset < count; ++offset)
            initialize = initialize || !m_context.cachedValueInitialized->at(plan.base + firstFlat + offset);
        if (initialize) {
            EvaluationResult initial = evaluate(node.argument(1));
            if (!initial.value)
                return initial;
            if (!ensureCachedShape(plan, *initial.value))
                return failure(&node, "PREVIOUS array shape is invalid or changed");
            count = currentElement ? 1 : plan.count;
            const ArrayElementView initialView(m_context, *initial.value, plan.dimensions, plan.shape);
            if (!initialView.valid())
                return failure(&node, "Invalid PREVIOUS initial value");
            for (std::size_t offset = 0; offset < count; ++offset) {
                const std::size_t flat = firstFlat + offset;
                const std::size_t slot = plan.base + flat;
                if (m_context.cachedValueInitialized->at(slot))
                    continue;
                const auto value = initialView.at(flat);
                if (!value)
                    return failure(&node, "Invalid PREVIOUS initial value");
                (*m_context.cachedValues)[slot] = *value;
                (*m_context.cachedValueInitialized)[slot] = true;
            }
        }
        if (currentElement || plan.dimensions.isEmpty())
            return success(m_context.cachedValues->at(plan.base + firstFlat));
        QVector<double> values;
        values.reserve(static_cast<int>(plan.count));
        for (std::size_t index = 0; index < plan.count; ++index)
            values.push_back(m_context.cachedValues->at(plan.base + index));
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(values)});
    }

    bool ensureCachedShape(CachedValuePlan &plan, const Value &value)
    {
        return qds::core::ensureCachedValueShape(plan, value, *m_context.cachedValuePlans,
            *m_context.cachedValues, *m_context.cachedValueInitialized);
    }

    EvaluationResult cachedValue(const CachedValueNode &node)
    {
        if (node.cachedValueKind() == CachedValueKind::Previous)
            return previousValue(node);
        if (node.cachedValueKind() == CachedValueKind::SampleIfTrue)
            return sampleIfTrue(node);
        if (node.cachedValueKind() != CachedValueKind::Initial
            && node.cachedValueKind() != CachedValueKind::Reinitial)
            return failure(&node, "Unsupported cached value function");
        if (!m_context.cachedValuePlans || !m_context.cachedValues || !m_context.cachedValueInitialized
            || node.state() >= m_context.cachedValuePlans->size())
            return failure(&node, "Invalid INITIAL state binding");
        CachedValuePlan &plan = (*m_context.cachedValuePlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid INITIAL array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        std::size_t count = currentElement ? 1 : plan.count;
        bool initialize = false;
        for (std::size_t offset = 0; offset < count; ++offset)
            initialize = initialize || !m_context.cachedValueInitialized->at(plan.base + firstFlat + offset);

        if (initialize) {
            if (!m_context.initialization)
                return failure(&node, "INITIAL state was not initialized");
            EvaluationResult input = evaluate(node.argument(0));
            if (!input.value)
                return input;
            if (!ensureCachedShape(plan, *input.value))
                return failure(&node, "INITIAL array shape is invalid or changed");
            count = currentElement ? 1 : plan.count;
            const ArrayElementView inputView(m_context, *input.value, plan.dimensions, plan.shape);
            if (!inputView.valid())
                return failure(&node, "Invalid INITIAL array element");
            for (std::size_t offset = 0; offset < count; ++offset) {
                const std::size_t flat = firstFlat + offset;
                const std::size_t slot = plan.base + flat;
                if (m_context.cachedValueInitialized->at(slot))
                    continue;
                const auto value = inputView.at(flat);
                if (!value)
                    return failure(&node, "Invalid INITIAL array element");
                (*m_context.cachedValues)[slot] = *value;
                (*m_context.cachedValueInitialized)[slot] = true;
            }
        }

        if (currentElement || plan.dimensions.isEmpty())
            return success(m_context.cachedValues->at(plan.base + firstFlat));
        QVector<double> values;
        values.reserve(static_cast<int>(plan.count));
        for (std::size_t index = 0; index < plan.count; ++index)
            values.push_back(m_context.cachedValues->at(plan.base + index));
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(values)});
    }

    bool ensureIntegratedShape(IntegratedStatePlan &plan, const Value &value)
    {
        return ensurePlanShape(plan, value, [&](std::size_t oldCount, std::size_t newCount) {
            auto &plans = *m_context.integratedStatePlans;
            const std::size_t target = plan.call->state();
            const QVector<double> oldValues = *m_context.integratedStateValues;
            const QVector<double> oldInputs = *m_context.integratedStateInputs;
            const QVector<double> oldTimes = *m_context.integratedStateAverageTimes;
            const QVector<double> oldDiscountFactors = m_context.integratedStateDiscountFactors
                ? *m_context.integratedStateDiscountFactors : QVector<double> {};
            const QVector<bool> oldInitialized = *m_context.integratedStateInitialized;
            QVector<std::size_t> oldBases;
            QVector<std::size_t> oldCounts;
            for (const IntegratedStatePlan &entry : plans) {
                oldBases.push_back(entry.base);
                oldCounts.push_back(entry.count);
            }
            std::size_t total = 0;
            for (IntegratedStatePlan &entry : plans) {
                entry.base = total;
                total += &entry == &plan ? newCount : entry.count;
            }
            m_context.integratedStateValues->fill(0.0, total);
            m_context.integratedStateInputs->fill(0.0, total);
            m_context.integratedStateAverageTimes->fill(0.0, total);
            if (m_context.integratedStateDiscountFactors)
                m_context.integratedStateDiscountFactors->fill(0.0, total);
            m_context.integratedStateInitialized->fill(false, total);
            for (std::size_t index = 0; index < plans.size(); ++index) {
                const std::size_t count = index == target ? newCount : oldCounts[index];
                for (std::size_t flat = 0; flat < count; ++flat) {
                    const std::size_t source = oldBases[index] + (oldCounts[index] == 1 ? 0 : flat);
                    const std::size_t targetSlot = plans[index].base + flat;
                    if (oldValues.isEmpty())
                        continue;
                    (*m_context.integratedStateValues)[targetSlot] = oldValues[source];
                    (*m_context.integratedStateInputs)[targetSlot] = oldInputs[source];
                    (*m_context.integratedStateAverageTimes)[targetSlot] = oldTimes[source];
                    if (m_context.integratedStateDiscountFactors && !oldDiscountFactors.isEmpty())
                        (*m_context.integratedStateDiscountFactors)[targetSlot] = oldDiscountFactors[source];
                    (*m_context.integratedStateInitialized)[targetSlot] = oldInitialized[source];
                }
            }
            return true;
        });
    }

    EvaluationResult arrayShift(const ArrayShiftNode &node)
    {
        if (!m_context.arrayShiftPlans || !m_context.arrayShiftOutputs
            || node.state() >= m_context.arrayShiftPlans->size())
            return failure(&node, "Invalid array shift state binding");
        const ArrayShiftPlan &plan = m_context.arrayShiftPlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid array shift output element");
        if (!m_context.scope.indices.isEmpty() || plan.dimensions.isEmpty())
            return success(m_context.arrayShiftOutputs->at(plan.base + m_context.scope.elementIndex));
        return success(ArrayValue {plan.dimensions, plan.shape,
            m_context.arrayShiftOutputs->mid(plan.base, plan.count)});
    }

    EvaluationResult netPresentValue(const IntegratedStateNode &node, IntegratedStatePlan &plan)
    {
        if (!m_context.integratedStateDiscountFactors)
            return failure(&node, "Invalid NPV state binding");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        bool initialize = false;
        const std::size_t initializedCount = currentElement ? 1 : plan.count;
        for (std::size_t offset = 0; offset < initializedCount; ++offset) {
            const std::size_t flat = currentElement ? m_context.scope.elementIndex : offset;
            initialize = initialize || !m_context.integratedStateInitialized->at(plan.base + flat);
        }
        if (initialize && !m_context.initialization)
            return failure(&node, "NPV state was not initialized");

        EvaluationResult input = evaluate(node.argument(0));
        if (!input.value)
            return input;
        EvaluationResult factor = evaluate(node.argument(3));
        if (!factor.value)
            return factor;
        EvaluationResult initial;
        EvaluationResult rate;
        if (initialize) {
            initial = evaluate(node.argument(2));
            if (!initial.value)
                return initial;
            rate = evaluate(node.argument(1));
            if (!rate.value)
                return rate;
        }
        if (!ensureIntegratedShape(plan, *input.value))
            return failure(&node, "NPV array shape is invalid or changed");
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        std::optional<ArrayElementView> initialView;
        std::optional<ArrayElementView> inputView;
        std::optional<ArrayElementView> factorView;
        std::optional<ArrayElementView> rateView;
        if (initial.value)
            initialView.emplace(m_context, *initial.value, plan.dimensions, plan.shape);
        inputView.emplace(m_context, *input.value, plan.dimensions, plan.shape);
        factorView.emplace(m_context, *factor.value, plan.dimensions, plan.shape);
        if (rate.value)
            rateView.emplace(m_context, *rate.value, plan.dimensions, plan.shape);
        if ((initialView && !initialView->valid()) || !inputView->valid() || !factorView->valid()
            || (rateView && !rateView->valid()))
            return failure(&node, "Invalid NPV array element");

        const bool singleValue = currentElement || plan.dimensions.isEmpty();
        double singleOutput = 0.0;
        QVector<double> outputValues;
        if (!singleValue)
            outputValues.reserve(static_cast<int>(count));
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            const std::size_t slot = plan.base + flat;
            const auto inputItem = inputView->at(flat);
            const auto factorItem = factorView->at(flat);
            if (!inputItem || !factorItem || !finiteStateValue(*inputItem) || !finiteStateValue(*factorItem))
                return failure(&node, "Invalid NPV stream or factor");
            if (!m_context.integratedStateInitialized->at(slot)) {
                const auto initialItem = initialView->at(flat);
                const auto rateItem = rateView->at(flat);
                if (!initialItem || !rateItem || !finiteStateValue(*initialItem) || !finiteStateValue(*rateItem)
                    || 1.0 + *rateItem * m_context.dt == 0.0)
                    return failure(&node, "Invalid NPV initial value or discount rate");
                (*m_context.integratedStateValues)[slot] = *initialItem;
                (*m_context.integratedStateDiscountFactors)[slot] = node.integratedStateKind() == IntegratedStateKind::Npv
                    ? 1.0 : 1.0 / (1.0 + *rateItem * m_context.dt);
                (*m_context.integratedStateInitialized)[slot] = true;
            }
            (*m_context.integratedStateInputs)[slot] = *inputItem;
            const double output = (m_context.integratedStateValues->at(slot)
                + *inputItem * m_context.integratedStateDiscountFactors->at(slot) * m_context.dt) * *factorItem;
            if (!finiteStateValue(output))
                return failure(&node, "NPV produced a non-finite value");
            if (singleValue)
                singleOutput = output;
            else
                outputValues.push_back(output);
        }
        if (singleValue)
            return success(singleOutput);
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(outputValues)});
    }

    EvaluationResult integratedState(const IntegratedStateNode &node)
    {
        if (!m_context.integratedStatePlans || !m_context.integratedStateValues
            || !m_context.integratedStateInputs || !m_context.integratedStateAverageTimes
            || !m_context.integratedStateInitialized
            || node.state() >= m_context.integratedStatePlans->size())
            return failure(&node, "Invalid integrated state binding");
        IntegratedStatePlan &plan = (*m_context.integratedStatePlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid integrated state array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        bool initialize = false;
        const std::size_t initializedCount = currentElement ? 1 : plan.count;
        for (std::size_t offset = 0; offset < initializedCount; ++offset) {
            const std::size_t flat = currentElement ? m_context.scope.elementIndex : offset;
            initialize = initialize || !m_context.integratedStateInitialized->at(plan.base + flat);
        }
        if (initialize && !m_context.initialization)
            return failure(&node, "Integrated state was not initialized");

        const IntegratedStateKind kind = node.integratedStateKind();
        if (kind == IntegratedStateKind::Npv || kind == IntegratedStateKind::Npve)
            return netPresentValue(node, plan);
        EvaluationResult initial;
        EvaluationResult input;
        EvaluationResult averageTime;
        EvaluationResult parameter;
        if (kind == IntegratedStateKind::Integral) {
            if (initialize) {
                initial = evaluate(node.argument(1));
                if (!initial.value)
                    return initial;
            }
        } else {
            input = evaluate(node.argument(0));
            if (!input.value)
                return input;
            averageTime = evaluate(node.argument(1));
            if (!averageTime.value)
                return averageTime;
            if (kind == IntegratedStateKind::Forecast && !m_context.initialization) {
                parameter = evaluate(node.argument(2));
                if (!parameter.value)
                    return parameter;
            } else if (kind == IntegratedStateKind::Trend && initialize) {
                parameter = evaluate(node.argument(2));
                if (!parameter.value)
                    return parameter;
            }
        }

        const Value *shapeValue = initial.value ? &*initial.value : input.value ? &*input.value
            : averageTime.value ? &*averageTime.value : parameter.value ? &*parameter.value : nullptr;
        if (shapeValue && !ensureIntegratedShape(plan, *shapeValue))
            return failure(&node, "Integrated state array shape is invalid or changed");
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        std::optional<ArrayElementView> initialView;
        std::optional<ArrayElementView> inputView;
        std::optional<ArrayElementView> averageTimeView;
        std::optional<ArrayElementView> parameterView;
        if (initial.value)
            initialView.emplace(m_context, *initial.value, plan.dimensions, plan.shape);
        if (input.value)
            inputView.emplace(m_context, *input.value, plan.dimensions, plan.shape);
        if (averageTime.value)
            averageTimeView.emplace(m_context, *averageTime.value, plan.dimensions, plan.shape);
        if (parameter.value)
            parameterView.emplace(m_context, *parameter.value, plan.dimensions, plan.shape);
        if ((initialView && !initialView->valid()) || (inputView && !inputView->valid())
            || (averageTimeView && !averageTimeView->valid()) || (parameterView && !parameterView->valid()))
            return failure(&node, "Invalid integrated state array element");

        const bool singleValue = currentElement || plan.dimensions.isEmpty();
        double singleOutput = 0.0;
        QVector<double> outputValues;
        if (!singleValue)
            outputValues.reserve(static_cast<int>(count));
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            const std::size_t slot = plan.base + flat;
            double output = 0.0;
            if (kind == IntegratedStateKind::Integral) {
                if (!m_context.integratedStateInitialized->at(slot)) {
                    const auto value = initialView->at(flat);
                    if (!value || !finiteStateValue(*value))
                        return failure(&node, "Invalid integrated state initial value");
                    (*m_context.integratedStateValues)[slot] = *value;
                    (*m_context.integratedStateInitialized)[slot] = true;
                }
                output = m_context.integratedStateValues->at(slot);
            } else {
                const auto inputItem = inputView->at(flat);
                const auto averageItem = averageTimeView->at(flat);
                if (!inputItem || !averageItem || !finiteStateValue(*inputItem) || !finiteStateValue(*averageItem))
                    return failure(&node, "Invalid integrated state parameters");
                const double currentInput = *inputItem;
                const double currentAverageTime = *averageItem;
                (*m_context.integratedStateInputs)[slot] = currentInput;
                (*m_context.integratedStateAverageTimes)[slot] = currentAverageTime;
                if (!m_context.integratedStateInitialized->at(slot)) {
                    double value = currentInput;
                    if (kind == IntegratedStateKind::Trend) {
                        const auto initialTrend = parameterView->at(flat);
                        if (!initialTrend || !finiteStateValue(*initialTrend))
                            return failure(&node, "Invalid initial trend");
                        value = currentInput / (1.0 + *initialTrend * currentAverageTime);
                    }
                    (*m_context.integratedStateValues)[slot] = value;
                    (*m_context.integratedStateInitialized)[slot] = true;
                }
                const double average = m_context.integratedStateValues->at(slot);
                if (kind == IntegratedStateKind::Forecast) {
                    if (m_context.initialization) {
                        output = currentInput;
                    } else {
                        const auto horizon = parameterView->at(flat);
                        if (!horizon || !finiteStateValue(*horizon))
                            return failure(&node, "Invalid forecast horizon");
                        output = currentInput * (1.0 + integratedRatio(currentInput - average, currentAverageTime * average)
                            * *horizon);
                    }
                } else {
                    output = integratedRatio(currentInput - average, currentAverageTime * std::abs(average));
                }
            }
            if (singleValue)
                singleOutput = output;
            else
                outputValues.push_back(output);
        }
        if (singleValue)
            return success(singleOutput);
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(outputValues)});
    }

    bool ensureDelayShape(DelayPlan &plan, const Value &value)
    {
        return ensurePlanShape(plan, value, [&](std::size_t oldCount, std::size_t newCount) {
            auto &plans = *m_context.delayPlans;
            const std::size_t target = static_cast<std::size_t>(&plan - plans.data());
            struct OldDelayState {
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
            const OldDelayState old {*m_context.delayLevels, *m_context.delayInputs, *m_context.delayTimes,
                *m_context.delayCurrentTimes, *m_context.delayOutputs, *m_context.delayOrders, *m_context.delayPointers,
                *m_context.delayInitialized, *m_context.delayTouched, *m_context.delayOutputValid};
            QVector<std::size_t> oldBases;
            QVector<std::size_t> oldCounts;
            for (const DelayPlan &entry : plans) {
                oldBases.push_back(entry.base);
                oldCounts.push_back(entry.count);
            }
            std::size_t total = 0;
            for (DelayPlan &entry : plans) {
                entry.base = total;
                total += (&entry == &plan ? newCount : entry.count) * delayCapacity(entry);
            }
            m_context.delayLevels->fill(0.0, total);
            m_context.delayInputs->fill(0.0, total);
            m_context.delayTimes->fill(0.0, total);
            m_context.delayCurrentTimes->fill(0.0, total);
            m_context.delayOutputs->fill(0.0, total);
            m_context.delayInitialized->fill(false, total);
            m_context.delayTouched->fill(false, total);
            m_context.delayOutputValid->fill(false, total);
            m_context.delayOrders->fill(0, total);
            m_context.delayPointers->fill(0, total);
            if (old.levels.isEmpty())
                return true;
            for (std::size_t index = 0; index < plans.size(); ++index) {
                const std::size_t count = index == target ? newCount : oldCounts[index];
                const std::size_t capacity = delayCapacity(plans[index]);
                for (std::size_t level = 0; level < capacity; ++level) {
                    for (std::size_t flat = 0; flat < count; ++flat) {
                        const std::size_t source = oldBases[index] + level * oldCounts[index]
                            + (oldCounts[index] == 1 ? 0 : flat);
                        const std::size_t slot = plans[index].base + level * count + flat;
                        (*m_context.delayLevels)[slot] = old.levels[source];
                        (*m_context.delayInputs)[slot] = old.inputs[source];
                        (*m_context.delayTimes)[slot] = old.times[source];
                        (*m_context.delayCurrentTimes)[slot] = old.currentTimes[source];
                        (*m_context.delayOutputs)[slot] = old.outputs[source];
                        (*m_context.delayInitialized)[slot] = old.initialized[source];
                        (*m_context.delayTouched)[slot] = old.touched[source];
                        (*m_context.delayOutputValid)[slot] = old.outputValid[source];
                    }
                }
                for (std::size_t flat = 0; flat < count; ++flat) {
                    const std::size_t source = oldBases[index] + (oldCounts[index] == 1 ? 0 : flat);
                    const std::size_t slot = plans[index].base + flat;
                    (*m_context.delayOrders)[slot] = old.orders[source];
                    (*m_context.delayPointers)[slot] = old.pointers[source];
                }
            }
            return true;
        });
    }

    std::optional<double> queueScalarAt(const EvaluationResult &value, const std::optional<ArrayElementView> &view,
        std::size_t flat, const QVector<QString> &dimensions, const QVector<std::size_t> &shape)
    {
        if (const auto *scalar = std::get_if<double>(&*value.value))
            return *scalar;
        const ArrayValue *array = arrayOf(*value.value);
        if (array && ArrayStorage::sameLayout(array->dimensions(), array->shape(), dimensions, shape))
            return array->values()[flat];
        return view->at(flat);
    }

    std::optional<double> conveyorTime(const ConveyorStateNode &node, ConveyorStatePlan &plan, std::size_t flat)
    {
        if (!plan.timeArgumentValid) {
            const EvaluationResult time = evaluate(node.argument(1));
            if (!time.value)
                return std::nullopt;
            plan.timeArgument = *time.value;
            plan.timeArgumentValid = true;
        }
        return queueScalarAt(success(plan.timeArgument), std::nullopt, flat, plan.dimensions, plan.shape);
    }

    std::optional<double> conveyorOutput(const ConveyorStateNode &node,
        ConveyorStatePlan &plan, std::size_t index)
    {
        const std::size_t base = plan.base + index * ConveyorStatePlan::maximumOrder;
        const int order = m_context.conveyorOrders->at(plan.base + index);
        if (order <= 0 || !m_context.conveyorInitialized->at(plan.base + index))
            return std::nullopt;
        const auto time = conveyorTime(node, plan, index);
        if (!time || !finiteStateValue(*time) || *time <= 0.0)
            return std::nullopt;
        return m_context.conveyorLevels->at(base + order - 1) / *time;
    }

    EvaluationResult conveyorState(const ConveyorStateNode &node)
    {
        if (!m_context.conveyorPlans || !m_context.conveyorLevels || !m_context.conveyorInputs
            || !m_context.conveyorTimes || !m_context.conveyorLeaks || !m_context.conveyorOrders
            || !m_context.conveyorInitialized || !m_context.conveyorTouched || node.state() >= m_context.conveyorPlans->size())
            return failure(&node, "Invalid conveyor state binding");
        ConveyorStatePlan &plan = (*m_context.conveyorPlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid conveyor array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t flat = m_context.scope.elementIndex;
        if (m_context.delaySampling) {
            EvaluationResult input = evaluate(node.argument(0));
            if (!input.value)
                return input;
            EvaluationResult leak = evaluate(node.argument(2));
            if (!leak.value)
                return leak;
            const auto inputScalar = queueScalarAt(input, std::nullopt, flat, plan.dimensions, plan.shape);
            const auto leakScalar = queueScalarAt(leak, std::nullopt, flat, plan.dimensions, plan.shape);
            const auto timeScalar = conveyorTime(node, plan, flat);
            if (!inputScalar || !leakScalar || !timeScalar || !finiteStateValue(*inputScalar)
                || !finiteStateValue(*leakScalar) || !finiteStateValue(*timeScalar) || *leakScalar < 0.0 || *timeScalar <= 0.0)
                return failure(&node, "Invalid conveyor input, time or leakage");
            const std::size_t base = plan.base + flat * ConveyorStatePlan::maximumOrder;
            const int order = m_context.conveyorOrders->at(plan.base + flat);
            if (order <= 0)
                return failure(&node, "Conveyor state was not initialized");
            (*m_context.conveyorInputs)[base + order - 1] = *inputScalar;
            (*m_context.conveyorTimes)[base + order - 1] = *timeScalar;
            (*m_context.conveyorLeaks)[base + order - 1] = *leakScalar;
            (*m_context.conveyorTouched)[base + order - 1] = true;
            return success(0.0);
        }
        if (m_context.initialization) {
            if (currentElement) {
                if (!m_context.conveyorInitialized->at(plan.base + flat))
                    return initializeConveyor(node, plan, flat);
            } else {
                for (std::size_t index = 0; index < plan.count; ++index) {
                    if (!m_context.conveyorInitialized->at(plan.base + index)) {
                        const EvaluationResult initialized = initializeConveyor(node, plan, index);
                        if (!initialized.value)
                            return initialized;
                    }
                }
            }
        }
        if (currentElement || plan.dimensions.isEmpty()) {
            const auto output = conveyorOutput(node, plan, flat);
            if (!output)
                return failure(&node, "Invalid conveyor state or time");
            return success(*output);
        }
        QVector<double> output;
        output.reserve(plan.count);
        for (std::size_t index = 0; index < plan.count; ++index) {
            const auto value = conveyorOutput(node, plan, index);
            if (!value)
                return failure(&node, "Invalid conveyor state or time");
            output.push_back(*value);
        }
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(output)});
    }

    EvaluationResult initializeConveyor(const ConveyorStateNode &node, ConveyorStatePlan &plan, std::size_t flat)
    {
        EvaluationResult initial = evaluate(node.argument(4));
        if (!initial.value)
            return initial;
        EvaluationResult initialTime = evaluate(node.argument(5));
        if (!initialTime.value)
            return initialTime;
        EvaluationResult currentTime = evaluate(node.argument(1));
        if (!currentTime.value)
            return currentTime;
        const auto initialScalar = queueScalarAt(initial, std::nullopt, flat, plan.dimensions, plan.shape);
        const auto initialTimeScalar = queueScalarAt(initialTime, std::nullopt, flat, plan.dimensions, plan.shape);
        const auto currentTimeScalar = queueScalarAt(currentTime, std::nullopt, flat, plan.dimensions, plan.shape);
        if (!initialScalar || !initialTimeScalar || !currentTimeScalar)
            return failure(&node, "Invalid conveyor initialization parameters");
        const double initialValue = *initialScalar;
        const double initialTimeValue = *initialTimeScalar;
        const double currentTimeValue = *currentTimeScalar;
        if (!finiteStateValue(initialValue) || !finiteStateValue(initialTimeValue) || !finiteStateValue(currentTimeValue)
            || initialTimeValue <= 0.0 || currentTimeValue <= 0.0 || m_context.dt <= 0.0)
            return failure(&node, "Invalid conveyor initialization parameters");
        const double orderValue = std::ceil(initialTimeValue / m_context.dt);
        if (orderValue <= 0.0 || orderValue > ConveyorStatePlan::maximumOrder)
            return failure(&node, "Conveyor order is invalid or too large");
        const int order = static_cast<int>(orderValue);
        const LookupDefinition *profile = plan.profile;
        if (!profile)
            return failure(&node, "Invalid conveyor initial profile");
        for (const double value : profile->y()) {
            if (!finiteStateValue(value) || value < 0.0)
                return failure(&node, "Conveyor profile values must be non-negative");
        }
        const double area = profile->area(0.0, initialTimeValue);
        if ((!std::isfinite(area) || area <= 0.0) && initialValue != 0.0)
            return failure(&node, "Conveyor profile area must be positive");
        const std::size_t base = plan.base + flat * ConveyorStatePlan::maximumOrder;
        for (int index = 0; index < order; ++index) {
            const double fraction = area > 0.0 ? profile->area(index * m_context.dt, (index + 1) * m_context.dt) / area : 0.0;
            (*m_context.conveyorLevels)[base + index] = initialValue * fraction;
        }
        for (int index = order; index < ConveyorStatePlan::maximumOrder; ++index)
            (*m_context.conveyorLevels)[base + index] = 0.0;
        const EvaluationResult input = evaluate(node.argument(0));
        if (!input.value)
            return input;
        const EvaluationResult leak = evaluate(node.argument(2));
        if (!leak.value)
            return leak;
        const auto inputScalar = queueScalarAt(input, std::nullopt, flat, plan.dimensions, plan.shape);
        const auto leakScalar = queueScalarAt(leak, std::nullopt, flat, plan.dimensions, plan.shape);
        if (!inputScalar || !leakScalar || !finiteStateValue(*inputScalar) || !finiteStateValue(*leakScalar) || *leakScalar < 0.0)
            return failure(&node, "Invalid conveyor input or leakage");
        (*m_context.conveyorOrders)[plan.base + flat] = order;
        (*m_context.conveyorInputs)[base + order - 1] = *inputScalar;
        (*m_context.conveyorTimes)[base + order - 1] = currentTimeValue;
        (*m_context.conveyorLeaks)[base + order - 1] = *leakScalar;
        (*m_context.conveyorTouched)[base + order - 1] = true;
        (*m_context.conveyorInitialized)[plan.base + flat] = true;
        return success(initialValue / initialTimeValue);
    }

    EvaluationResult delayBatchOutput(const QueueStateNode &node, QueueStatePlan &plan, std::size_t index,
        bool advance, const EvaluationResult &size, const EvaluationResult &duration,
        const std::optional<ArrayElementView> &sizeView, const std::optional<ArrayElementView> &durationView)
    {
        if (!m_context.queueInitialized->at(plan.base + index))
            return initializeDelayBatch(node, plan, index);
        DelayBatchState &state = (*m_context.delayBatchStates)[plan.base + index];
        if (advance) {
            const auto sizeValue = queueScalarAt(size, sizeView, index, plan.dimensions, plan.shape);
            const auto durationValue = queueScalarAt(duration, durationView, index, plan.dimensions, plan.shape);
            if (!sizeValue || !durationValue || !finiteStateValue(*sizeValue) || !finiteStateValue(*durationValue)
                || *sizeValue <= 0.0 || *durationValue < 0.0)
                return failure(&node, "Invalid DELAY BATCH runtime parameters");
            processDelayBatchBoundary(state, m_context.time, *sizeValue, *durationValue);
            if (!finiteStateValue(state.backlog) || !finiteStateValue(state.activeAmount)
                || !finiteStateValue(state.completionTime) || !finiteStateValue(state.outputAmount))
                return failure(&node, "DELAY BATCH produced a non-finite state");
        }
        return success(state.outputAmount / m_context.dt);
    }

    EvaluationResult queueState(const QueueStateNode &node)
    {
        if (!m_context.queuePlans || !m_context.queueContents || !m_context.queueTotals
            || !m_context.queueInitialized || node.state() >= m_context.queuePlans->size())
            return failure(&node, "Invalid queue state binding");
        QueueStatePlan &plan = (*m_context.queuePlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid queue array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t flat = m_context.scope.elementIndex;
        if (node.queueStateKind() == QueueStateKind::DelayBatch) {
            if (!m_context.delayBatchStates || m_context.dt <= 0.0)
                return failure(&node, "Invalid DELAY BATCH state binding");
            const bool advance = !m_context.initialization && m_context.discreteBoundary;
            EvaluationResult size;
            EvaluationResult duration;
            std::optional<ArrayElementView> sizeView;
            std::optional<ArrayElementView> durationView;
            if (advance) {
                size = evaluate(node.argument(1));
                if (!size.value)
                    return size;
                duration = evaluate(node.argument(2));
                if (!duration.value)
                    return duration;
                if (arrayOf(*size.value))
                    sizeView.emplace(m_context, *size.value, plan.dimensions, plan.shape);
                if (arrayOf(*duration.value))
                    durationView.emplace(m_context, *duration.value, plan.dimensions, plan.shape);
                if ((sizeView && !sizeView->valid()) || (durationView && !durationView->valid()))
                    return failure(&node, "Invalid DELAY BATCH runtime parameters");
            }
            if (currentElement)
                return delayBatchOutput(node, plan, flat, advance, size, duration, sizeView, durationView);
            QVector<double> output;
            output.reserve(plan.count);
            for (std::size_t index = 0; index < plan.count; ++index) {
                const EvaluationResult value = delayBatchOutput(node, plan, index, advance,
                    size, duration, sizeView, durationView);
                if (!value.value)
                    return value;
                output.push_back(std::get<double>(*value.value));
            }
            if (plan.dimensions.isEmpty())
                return success(output.first());
            return success(ArrayValue {plan.dimensions, plan.shape, std::move(output)});
        }
        if (node.queueStateKind() == QueueStateKind::Fifo) {
            if (currentElement) {
                if (!m_context.queueInitialized->at(plan.base + flat))
                    return initializeQueue(node, plan, flat);
                return success(m_context.queueTotals->at(plan.base + flat));
            }
            for (std::size_t index = 0; index < plan.count; ++index) {
                if (!m_context.queueInitialized->at(plan.base + index)) {
                    const EvaluationResult initialized = initializeQueue(node, plan, index);
                    if (!initialized.value)
                        return initialized;
                }
            }
            if (plan.dimensions.isEmpty())
                return success(m_context.queueTotals->at(plan.base));
            return success(ArrayValue {plan.dimensions, plan.shape, m_context.queueTotals->mid(plan.base, plan.count)});
        }
        if (node.queueStateKind() == QueueStateKind::AgeAverage) {
            EvaluationResult quant = evaluate(node.argument(1));
            if (!quant.value)
                return quant;
            std::optional<ArrayElementView> quantView;
            if (arrayOf(*quant.value))
                quantView.emplace(m_context, *quant.value, plan.dimensions, plan.shape);
            if (currentElement || plan.dimensions.isEmpty())
                return queueAgeAverage(node, plan, flat, quant, quantView);
            QVector<double> output;
            output.reserve(plan.count);
            for (std::size_t index = 0; index < plan.count; ++index) {
                EvaluationResult value = queueAgeAverage(node, plan, index, quant, quantView);
                if (!value.value)
                    return value;
                output.push_back(std::get<double>(*value.value));
            }
            return success(ArrayValue {plan.dimensions, plan.shape, std::move(output)});
        }
        if (node.queueStateKind() == QueueStateKind::AgeInRange) {
            EvaluationResult minimum = evaluate(node.argument(1));
            if (!minimum.value)
                return minimum;
            EvaluationResult maximum = evaluate(node.argument(2));
            if (!maximum.value)
                return maximum;
            std::optional<ArrayElementView> minimumView;
            std::optional<ArrayElementView> maximumView;
            if (arrayOf(*minimum.value))
                minimumView.emplace(m_context, *minimum.value, plan.dimensions, plan.shape);
            if (arrayOf(*maximum.value))
                maximumView.emplace(m_context, *maximum.value, plan.dimensions, plan.shape);
            if (currentElement || plan.dimensions.isEmpty())
                return queueAgeInRange(node, plan, flat, minimum, maximum, minimumView, maximumView);
            QVector<double> output;
            output.reserve(plan.count);
            for (std::size_t index = 0; index < plan.count; ++index) {
                EvaluationResult value = queueAgeInRange(node, plan, index, minimum, maximum, minimumView, maximumView);
                if (!value.value)
                    return value;
                output.push_back(std::get<double>(*value.value));
            }
            return success(ArrayValue {plan.dimensions, plan.shape, std::move(output)});
        }
        if (currentElement || plan.dimensions.isEmpty())
            return queueAgeOldest(node, plan, flat);
        QVector<double> output;
        output.reserve(plan.count);
        for (std::size_t index = 0; index < plan.count; ++index) {
            EvaluationResult value = queueAgeOldest(node, plan, index);
            if (!value.value)
                return value;
            output.push_back(std::get<double>(*value.value));
        }
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(output)});
    }

    EvaluationResult initializeDelayBatch(const QueueStateNode &node, QueueStatePlan &plan, std::size_t flat)
    {
        if (!m_context.initialization)
            return failure(&node, "DELAY BATCH state was not initialized");
        EvaluationResult initial = evaluate(node.argument(3));
        if (!initial.value)
            return initial;
        EvaluationResult initialTime = evaluate(node.argument(4));
        if (!initialTime.value)
            return initialTime;
        EvaluationResult backlog = evaluate(node.argument(5));
        if (!backlog.value)
            return backlog;
        EvaluationResult size = evaluate(node.argument(1));
        if (!size.value)
            return size;
        EvaluationResult duration = evaluate(node.argument(2));
        if (!duration.value)
            return duration;
        std::optional<ArrayElementView> initialView;
        std::optional<ArrayElementView> initialTimeView;
        std::optional<ArrayElementView> backlogView;
        std::optional<ArrayElementView> sizeView;
        std::optional<ArrayElementView> durationView;
        if (arrayOf(*initial.value))
            initialView.emplace(m_context, *initial.value, plan.dimensions, plan.shape);
        if (arrayOf(*initialTime.value))
            initialTimeView.emplace(m_context, *initialTime.value, plan.dimensions, plan.shape);
        if (arrayOf(*backlog.value))
            backlogView.emplace(m_context, *backlog.value, plan.dimensions, plan.shape);
        if (arrayOf(*size.value))
            sizeView.emplace(m_context, *size.value, plan.dimensions, plan.shape);
        if (arrayOf(*duration.value))
            durationView.emplace(m_context, *duration.value, plan.dimensions, plan.shape);
        if ((initialView && !initialView->valid()) || (initialTimeView && !initialTimeView->valid())
            || (backlogView && !backlogView->valid()) || (sizeView && !sizeView->valid())
            || (durationView && !durationView->valid()))
            return failure(&node, "Invalid DELAY BATCH initialization parameters");
        const auto initialValue = queueScalarAt(initial, initialView, flat, plan.dimensions, plan.shape);
        const auto initialTimeValue = queueScalarAt(initialTime, initialTimeView, flat, plan.dimensions, plan.shape);
        const auto backlogValue = queueScalarAt(backlog, backlogView, flat, plan.dimensions, plan.shape);
        const auto sizeValue = queueScalarAt(size, sizeView, flat, plan.dimensions, plan.shape);
        const auto durationValue = queueScalarAt(duration, durationView, flat, plan.dimensions, plan.shape);
        if (!initialValue || !initialTimeValue || !backlogValue || !sizeValue || !durationValue
            || !finiteStateValue(*initialValue) || !finiteStateValue(*initialTimeValue) || !finiteStateValue(*backlogValue)
            || !finiteStateValue(*sizeValue) || !finiteStateValue(*durationValue) || *initialValue < 0.0
            || *backlogValue < 0.0 || *sizeValue <= 0.0 || *durationValue < 0.0)
            return failure(&node, "Invalid DELAY BATCH initialization parameters");
        DelayBatchState &state = (*m_context.delayBatchStates)[plan.base + flat];
        state = {*backlogValue, *initialValue, *initialTimeValue, 0.0};
        processDelayBatchBoundary(state, m_context.time, *sizeValue, *durationValue);
        if (!finiteStateValue(state.backlog) || !finiteStateValue(state.activeAmount)
            || !finiteStateValue(state.completionTime) || !finiteStateValue(state.outputAmount))
            return failure(&node, "Invalid DELAY BATCH initialization state");
        (*m_context.queueInitialized)[plan.base + flat] = true;
        return success(state.outputAmount / m_context.dt);
    }

    EvaluationResult initializeQueue(const QueueStateNode &node, QueueStatePlan &plan, std::size_t flat)
    {
        if (!m_context.initialization)
            return failure(&node, "Queue state was not initialized");
        EvaluationResult initial = evaluate(node.argument(3));
        if (!initial.value)
            return initial;
        EvaluationResult range = evaluate(node.argument(4));
        if (!range.value)
            return range;
        std::optional<ArrayElementView> initialView;
        std::optional<ArrayElementView> rangeView;
        if (arrayOf(*initial.value))
            initialView.emplace(m_context, *initial.value, plan.dimensions, plan.shape);
        if (arrayOf(*range.value))
            rangeView.emplace(m_context, *range.value, plan.dimensions, plan.shape);
        if ((initialView && !initialView->valid()) || (rangeView && !rangeView->valid()))
            return failure(&node, "Invalid queue initialization parameters");
        const double initialValue = queueScalarAt(initial, initialView, flat, plan.dimensions, plan.shape).value_or(0.0);
        const double rangeValue = queueScalarAt(range, rangeView, flat, plan.dimensions, plan.shape).value_or(0.0);
        if (!finiteStateValue(initialValue) || !finiteStateValue(rangeValue) || rangeValue <= 0.0 || m_context.dt <= 0.0)
            return failure(&node, "Invalid queue initialization parameters");
        const double binCountValue = std::ceil(rangeValue / m_context.dt);
        if (binCountValue <= 0.0 || binCountValue > QueueStatePlan::maximumAgeBins)
            return failure(&node, "Queue age bin count is invalid or too large");
        const int binCount = static_cast<int>(binCountValue);
        const LookupDefinition *profile = plan.profile;
        if (!profile)
            return failure(&node, "Invalid queue age profile");
        for (const double value : profile->y()) {
            if (!finiteStateValue(value) || value < 0.0)
                return failure(&node, "Queue profile values must be non-negative");
        }
        const double area = profile->area(0.0, rangeValue);
        if ((!std::isfinite(area) || area <= 0.0) && initialValue != 0.0)
            return failure(&node, "Queue profile area must be positive");
        QVector<double> &contents = (*m_context.queueContents)[plan.base + flat];
        contents.fill(0.0, binCount);
        for (int index = 0; index < binCount; ++index) {
            const double fraction = area > 0.0 ? profile->area(index * m_context.dt, (index + 1) * m_context.dt) / area : 0.0;
            contents[index] = initialValue * fraction;
        }
        (*m_context.queueTotals)[plan.base + flat] = initialValue;
        (*m_context.queueInitialized)[plan.base + flat] = true;
        return success(initialValue);
    }

    EvaluationResult queueAgeAverage(const QueueStateNode &node, const QueueStatePlan &plan, std::size_t flat,
        const EvaluationResult &quant, const std::optional<ArrayElementView> &quantView)
    {
        std::optional<double> scalar;
        scalar = queueScalarAt(quant, quantView, flat, plan.dimensions, plan.shape);
        if (!scalar || !finiteStateValue(*scalar))
            return failure(&node, "QUEUE AGE AVERAGE quant must be finite and non-NA");
        const double total = m_context.queueTotals->at(plan.base + flat);
        if (total <= 0.0)
            return success(m_context.dt);
        const double target = *scalar <= 0.0 || *scalar > total ? total : *scalar;
        const QVector<double> &contents = m_context.queueContents->at(plan.base + flat);
        double remaining = target;
        double weighted = 0.0;
        for (int index = contents.size(); index-- > 0 && remaining > 0.0;) {
            const double amount = std::min(remaining, contents[index]);
            weighted += amount * (index + 1) * m_context.dt;
            remaining -= amount;
        }
        return success(weighted / target);
    }

    EvaluationResult queueAgeOldest(const QueueStateNode &node, const QueueStatePlan &plan, std::size_t flat)
    {
        Q_UNUSED(node);
        if (m_context.queueTotals->at(plan.base + flat) <= 0.0)
            return success(m_context.dt);
        const QVector<double> &contents = m_context.queueContents->at(plan.base + flat);
        for (int index = contents.size(); index-- > 0;) {
            if (contents[index] > 0.0)
                return success((index + 1) * m_context.dt);
        }
        return success(m_context.dt);
    }

    EvaluationResult queueAgeInRange(const QueueStateNode &node, const QueueStatePlan &plan, std::size_t flat,
        const EvaluationResult &minimum, const EvaluationResult &maximum,
        const std::optional<ArrayElementView> &minimumView, const std::optional<ArrayElementView> &maximumView)
    {
        std::optional<double> minScalar;
        std::optional<double> maxScalar;
        minScalar = queueScalarAt(minimum, minimumView, flat, plan.dimensions, plan.shape);
        maxScalar = queueScalarAt(maximum, maximumView, flat, plan.dimensions, plan.shape);
        if (!minScalar || !maxScalar
            || (!isMissingValue(*minScalar) && !finiteStateValue(*minScalar))
            || (!isMissingValue(*maxScalar) && !finiteStateValue(*maxScalar)))
            return failure(&node, "QUEUE AGE IN RANGE bounds must be finite, NA or scalar per element");
        double amount = 0.0;
        const QVector<double> &contents = m_context.queueContents->at(plan.base + flat);
        for (int index = 0; index < contents.size(); ++index) {
            const double age = (index + 1) * m_context.dt;
            if ((isMissingValue(*minScalar) || age >= *minScalar) && (isMissingValue(*maxScalar) || age <= *maxScalar))
                amount += contents[index];
        }
        return success(amount);
    }

    std::optional<double> delayOutputValue(const DelayPlan &plan, std::size_t flat, double timeValue)
    {
        if (!std::isfinite(timeValue) || timeValue <= 0.0)
            return std::nullopt;
        const int order = m_context.delayOrders->at(plan.base + flat);
        if (order <= 0)
            return std::nullopt;
        const std::size_t slot = plan.base + (order - 1) * plan.count + flat;
        if (!m_context.delayInitialized->at(slot))
            return std::nullopt;
        if (plan.discrete && m_context.delayOutputValid->at(slot))
            return m_context.delayOutputs->at(slot);
        double output = m_context.delayLevels->at(slot);
        if (plan.kind == DelayKind::Fixed) {
            const int pointer = m_context.delayPointers->at(plan.base + flat);
            output = m_context.delayLevels->at(plan.base + pointer * plan.count + flat);
        } else if (plan.kind == DelayKind::Material) {
            output = plan.discrete ? output / m_context.delayTimes->at(plan.base + flat) : output / timeValue;
            if (plan.pipeline)
                output *= order;
        }
        if (plan.discrete) {
            (*m_context.delayOutputs)[slot] = output;
            (*m_context.delayOutputValid)[slot] = true;
        }
        return output;
    }

    std::optional<EvaluationResult> writeDelayPipeline(const DelayNode &node, const DelayPlan &plan,
        Value *pipelineTarget, std::size_t flat)
    {
        if (!pipelineTarget)
            return std::nullopt;
        const int order = m_context.delayOrders->at(plan.base + flat);
        double pipeline = 0.0;
        for (int level = 0; level < order; ++level)
            pipeline += m_context.delayLevels->at(plan.base + level * plan.count + flat);
        if (plan.count > 1) {
            auto *array = std::get_if<ArrayValue>(pipelineTarget);
            if (!array || flat >= array->values().size())
                return failure(&node, "Invalid delay output target");
            array->values()[flat] = pipeline;
        } else {
            *pipelineTarget = pipeline;
        }
        return std::nullopt;
    }

    bool delayInitializedAt(const DelayPlan &plan, std::size_t index) const
    {
        const int order = std::max(1, m_context.delayOrders->at(plan.base + index));
        const std::size_t slot = plan.base + (order - 1) * plan.count + index;
        return m_context.delayInitialized->at(slot);
    }

    EvaluationResult delayOutput(const DelayNode &node)
    {
        QDS_DELAY_PROFILE(qds_delay_profile::Phase::DelayOutput);
        if (!m_context.delayPlans || !m_context.delayLevels || !m_context.delayCurrentTimes || !m_context.delayTimes
            || !m_context.delayOutputs || !m_context.delayOrders || !m_context.delayInitialized
            || !m_context.delayOutputValid || !m_context.delayPointers || node.state() >= m_context.delayPlans->size())
            return failure(&node, "Invalid delay state binding");
        DelayPlan &plan = (*m_context.delayPlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid delay array element");
        EvaluationResult time;
        if (plan.kind == DelayKind::Material) {
            if (plan.timeArgumentValid)
                time = success(plan.timeArgument);
            else {
                time = evaluate(node.argument(1));
                if (!time.value)
                    return time;
                plan.timeArgument = *time.value;
                plan.timeArgumentValid = true;
            }
        }
        Value *pipelineTarget = nullptr;
        if (node.boundOutputCount() > 0) {
            if (node.nameKey() != "delayp" || node.boundOutputCount() != 1)
                return failure(&node, "Invalid delay output count");
            pipelineTarget = m_context.writeStateSlot ? m_context.writeStateSlot(node.outputTarget(0).state) : nullptr;
            if (!pipelineTarget)
                return failure(&node, "Invalid delay output target");
        }
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        const bool singleValue = currentElement || plan.dimensions.isEmpty();
        double singleOutput = 0.0;
        QVector<double> outputValues(singleValue ? 0 : count);
        std::optional<ArrayElementView> timeView;
        if (time.value && !singleValue) {
            timeView.emplace(m_context, *time.value, plan.dimensions, plan.shape);
            if (!timeView->valid())
                return failure(&node, "Invalid delay parameters");
        }
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            const int currentOrder = std::max(1, m_context.delayOrders->at(plan.base + flat));
            double timeValue = m_context.delayCurrentTimes->at(plan.base + (currentOrder - 1) * plan.count + flat);
            if (time.value) {
                if (const auto *scalar = std::get_if<double>(&*time.value)) {
                    timeValue = *scalar;
                } else if (timeView) {
                    const auto item = timeView->at(flat);
                    if (!item)
                        return failure(&node, "Invalid delay parameters");
                    timeValue = *item;
                }
            }
            const auto output = delayOutputValue(plan, flat, timeValue);
            if (!output || !finiteStateValue(*output))
                return failure(&node, "Invalid delay state or parameters");
            if (const auto issue = writeDelayPipeline(node, plan, pipelineTarget, flat))
                return *issue;
            if (singleValue)
                singleOutput = *output;
            else
                outputValues[offset] = *output;
        }
        if (singleValue)
            return success(singleOutput);
        return success(ArrayValue {plan.dimensions, plan.shape, std::move(outputValues)});
    }

    std::optional<double> evaluateDelayOne(const DelayNode &node, DelayPlan &plan, bool sampleOnly,
        double inputValue, double timeValue, double initialValue, double orderValue, double minimumTime)
    {
        const std::size_t orderSlot = plan.base + m_context.scope.elementIndex;
        if (plan.kind == DelayKind::Fixed && !m_context.initialization) {
            const int currentOrder = std::max(1, m_context.delayOrders->at(orderSlot));
            timeValue = m_context.delayCurrentTimes->at(plan.base + (currentOrder - 1) * plan.count
                + m_context.scope.elementIndex);
        }
        if (!finiteStateValue(inputValue) || !finiteStateValue(timeValue) || !finiteStateValue(initialValue))
            return std::nullopt;
        if (plan.kind == DelayKind::Fixed)
            timeValue = std::max(timeValue, m_context.dt);
        if (timeValue <= 0.0)
            return std::nullopt;
        if (plan.initializeOrder && m_context.delayOrders->at(orderSlot) == 0) {
            if (!finiteStateValue(orderValue) || orderValue < 1.0 || orderValue > DelayPlan::maximumOrder)
                return std::nullopt;
            int order = static_cast<int>(orderValue);
            while (order > 0 && order * m_context.dt > minimumTime)
                --order;
            if (order == 0)
                return std::nullopt;
            (*m_context.delayOrders)[orderSlot] = order;
        }
        if (plan.kind == DelayKind::Fixed && m_context.delayOrders->at(orderSlot) == 0) {
            const int order = std::max(1, static_cast<int>(std::round(timeValue / m_context.dt + 1e-6)));
            if (order > DelayPlan::maximumOrder)
                return std::nullopt;
            (*m_context.delayOrders)[orderSlot] = order;
            (*m_context.delayPointers)[orderSlot] = 0;
        }
        const int order = m_context.delayOrders->at(orderSlot);
        const std::size_t slot = plan.base + (order - 1) * plan.count + m_context.scope.elementIndex;
        if (!m_context.delayInitialized->at(slot)) {
            const double initial = node.argumentCount() >= 3 ? initialValue : inputValue;
            for (int stage = 0; stage < order; ++stage) {
                const std::size_t state = plan.base + stage * plan.count + m_context.scope.elementIndex;
                (*m_context.delayLevels)[state] = plan.kind == DelayKind::Material
                    ? initial * timeValue / (plan.pipeline ? order : 1) : initial;
                if (plan.kind == DelayKind::Fixed)
                    (*m_context.delayLevels)[state] = initial;
                (*m_context.delayTimes)[state] = timeValue;
            }
            (*m_context.delayInitialized)[slot] = true;
            if (plan.kind == DelayKind::Fixed) {
                (*m_context.delayOutputs)[slot] = (*m_context.delayLevels)[plan.base + m_context.scope.elementIndex];
                (*m_context.delayOutputValid)[slot] = true;
            }
        }
        (*m_context.delayInputs)[slot] = inputValue;
        (*m_context.delayCurrentTimes)[slot] = timeValue;
        (*m_context.delayTouched)[slot] = true;
        if (sampleOnly)
            return 0.0;
        return delayOutputValue(plan, m_context.scope.elementIndex, timeValue);
    }

    EvaluationResult delay(const DelayNode &node)
    {
        const bool combined = m_context.combinedDelayState == static_cast<int>(node.state());
        if (!m_context.initialization && !m_context.delaySampling && !combined)
            return delayOutput(node);
        QDS_DELAY_PROFILE(qds_delay_profile::Phase::DelayCombined);
        const bool sampleOnly = m_context.delaySampling && !m_context.initialization && !combined;
        if (!m_context.delayPlans || !m_context.delayLevels || !m_context.delayInputs || !m_context.delayTimes
            || !m_context.delayCurrentTimes || !m_context.delayOutputs || !m_context.delayOrders
            || !m_context.delayInitialized || !m_context.delayTouched || !m_context.delayOutputValid
            || !m_context.delayPointers || node.state() >= m_context.delayPlans->size())
            return failure(&node, "Invalid delay state binding");
        DelayPlan &plan = (*m_context.delayPlans)[node.state()];
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid delay array element");
        Value *pipelineTarget = nullptr;
        if (!sampleOnly && node.boundOutputCount() > 0) {
            if (node.nameKey() != "delayp" || node.boundOutputCount() != 1)
                return failure(&node, "Invalid delay output count");
            pipelineTarget = m_context.writeStateSlot
                ? m_context.writeStateSlot(node.outputTarget(0).state) : nullptr;
            if (!pipelineTarget)
                return failure(&node, "Invalid delay output target");
        }

        EvaluationResult input;
        if (!m_context.initialization || node.argumentCount() < 3) {
            input = evaluate(node.argument(0));
            if (!input.value)
                return input;
        }
        EvaluationResult time;
        if (plan.timeArgumentValid) {
            time = success(plan.timeArgument);
        } else if (!m_context.initialization && plan.kind == DelayKind::Fixed) {
            time = success(0.0);
        } else {
            time = evaluate(node.argument(1));
            if (plan.kind == DelayKind::Material && time.value) {
                plan.timeArgument = *time.value;
                plan.timeArgumentValid = true;
            }
        }
        if (!time.value)
            return time;
        EvaluationResult initial;
        if (m_context.initialization && node.argumentCount() >= 3) {
            initial = evaluate(node.argument(2));
            if (!initial.value)
                return initial;
            input = initial;
        }
        if (!ensureDelayShape(plan, *input.value))
            return failure(&node, "Delay array shape is invalid or changed");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        bool initialize = currentElement && !delayInitializedAt(plan, m_context.scope.elementIndex);
        if (!currentElement) {
            for (std::size_t index = 0; index < plan.count; ++index)
                initialize = initialize || !delayInitializedAt(plan, index);
        }
        if (node.argumentCount() >= 3 && initialize && !initial.value) {
            initial = evaluate(node.argument(2));
            if (!initial.value)
                return initial;
        }
        EvaluationResult requestedOrder;
        if (plan.initializeOrder && initialize) {
            requestedOrder = evaluate(node.argument(3));
            if (!requestedOrder.value)
                return requestedOrder;
        }


        const ArrayValue *inputArray = arrayOf(*input.value);
        const ArrayValue *timeArray = arrayOf(*time.value);
        const ArrayValue *initialArray = initial.value ? arrayOf(*initial.value) : nullptr;
        const ArrayValue *orderArray = requestedOrder.value ? arrayOf(*requestedOrder.value) : nullptr;
        if (!inputArray && !timeArray && !initialArray && !orderArray) {
            const auto *inputScalar = std::get_if<double>(&*input.value);
            const auto *timeScalar = std::get_if<double>(&*time.value);
            if (!inputScalar || !timeScalar)
                return failure(&node, "Invalid delay parameters");
            const double initialScalar = initial.value ? *std::get_if<double>(&*initial.value) : *inputScalar;
            const double orderScalar = requestedOrder.value ? *std::get_if<double>(&*requestedOrder.value) : *inputScalar;
            const auto result = evaluateDelayOne(node, plan, sampleOnly, *inputScalar, *timeScalar, initialScalar, orderScalar, *timeScalar);
            if (!result)
                return failure(&node, "Invalid delay parameters");
            if (const auto issue = writeDelayPipeline(node, plan, pipelineTarget, m_context.scope.elementIndex))
                return *issue;
            return success(*result);
        }

        const QVector<QString> &dimensions = plan.dimensions;
        const QVector<std::size_t> &shape = plan.shape;
        if (dimensions.isEmpty() || shape.size() != dimensions.size())
            return failure(&node, "Invalid delay array layout");
        const Value &initialValue = initial.value ? *initial.value : *input.value;
        const Value &orderValue = requestedOrder.value ? *requestedOrder.value : *input.value;
        ArrayElementView inputView(m_context, *input.value, dimensions, shape);
        ArrayElementView timeView(m_context, *time.value, dimensions, shape);
        std::optional<ArrayElementView> initialView;
        std::optional<ArrayElementView> orderView;
        if (initialize) {
            if (node.argumentCount() >= 3)
                initialView.emplace(m_context, initialValue, dimensions, shape);
            if (plan.initializeOrder)
                orderView.emplace(m_context, orderValue, dimensions, shape);
        }
        if (!inputView.valid() || !timeView.valid()
            || (initialView && !initialView->valid()) || (orderView && !orderView->valid()))
            return failure(&node, "Invalid delay array element");
        double minimumTime = 0.0;
        if (plan.initializeOrder && initialize) {
            const auto value = timeView.minimum();
            if (!value)
                return failure(&node, "Invalid delay parameters");
            minimumTime = *value;
        }

        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : elementCount(shape);
        const std::size_t previousElement = m_context.scope.elementIndex;
        QVector<double> outputValues(currentElement || sampleOnly ? 0 : count);
        for (std::size_t offset = 0; offset < count; ++offset) {
            const std::size_t flat = firstFlat + offset;
            m_context.scope.elementIndex = flat;
            const auto inputItem = inputView.at(flat);
            const auto timeItem = timeView.at(flat);
            const auto initialItem = initialView ? initialView->at(flat) : inputItem;
            const auto orderItem = orderView ? orderView->at(flat) : inputItem;
            if (!inputItem || !timeItem || !initialItem || !orderItem) {
                m_context.scope.elementIndex = previousElement;
                return failure(&node, "Invalid delay array element");
            }
            const auto result = evaluateDelayOne(node, plan, sampleOnly, *inputItem, *timeItem, *initialItem, *orderItem, minimumTime);
            if (!result) {
                m_context.scope.elementIndex = previousElement;
                return failure(&node, "Invalid delay parameters");
            }
            if (const auto issue = writeDelayPipeline(node, plan, pipelineTarget, flat)) {
                m_context.scope.elementIndex = previousElement;
                return *issue;
            }
            if (currentElement) {
                m_context.scope.elementIndex = previousElement;
                return success(*result);
            }
            if (!sampleOnly)
                outputValues[offset] = *result;
        }
        m_context.scope.elementIndex = previousElement;
        if (sampleOnly)
            return success(0.0);
        return success(ArrayValue {dimensions, shape, std::move(outputValues)});
    }

    EvaluationResult randomLookup(const LookupCallNode &node)
    {
        if (!node.lookup())
            return failure(&node, "RANDOM LOOKUP requires a Lookup definition");
        const QVector<double> cumulative = random_functions::lookupCdf(*node.lookup());
        if (cumulative.isEmpty())
            return failure(&node, "RANDOM LOOKUP requires a finite nonnegative PDF with positive area");
        return mappedFunctionN<7>(node, FunctionId::RandomLookup,
            [this, &node, &cumulative](const std::array<double, 7> &values) -> std::optional<double> {
                for (int position = 1; position < node.argumentCount(); ++position) {
                    if (!std::isfinite(values[position]))
                        return std::nullopt;
                }
                const auto stream = streamId(values[5]);
                if (!stream)
                    return std::nullopt;
                return random_functions::transformed(values[1], values[2], values[3], values[4],
                    m_context.randomStreams.stream(*stream), [&node, &cumulative](std::mt19937 &engine) {
                        return random_functions::sampleLookupPdf(*node.lookup(), cumulative, engine);
                    });
            }, 1);
    }

    template <typename Call>
    std::optional<double> extendedRandomSample(const Call &node, FunctionId id,
        const std::array<double, 7> &values)
    {
        for (const double value : values) {
            if (!std::isfinite(value))
                return std::nullopt;
        }
        const auto stream = streamId(values[node.argumentCount() - 1]);
        if (!stream)
            return std::nullopt;
        std::mt19937 &engine = m_context.randomStreams.stream(*stream);
        switch (id) {
        case FunctionId::RandomExponential:
            return random_functions::transformed(values[0], values[1], values[2], values[3], engine,
                [](std::mt19937 &engine) { return std::exponential_distribution<double>(1.0)(engine); });
        case FunctionId::RandomGamma: {
            double order = values[2];
            if (order < 1.0) {
                qWarning("RANDOM GAMMA order below 1 is replaced by 1");
                order = 1.0;
            }
            return random_functions::transformed(values[0], values[1], values[3], values[4], engine,
                [order](std::mt19937 &engine) { return std::gamma_distribution<double>(order, 1.0)(engine); });
        }
        case FunctionId::RandomWeibull: {
            const double shape = values[2];
            if (shape <= 0.0)
                return std::nullopt;
            const double scale = 1.0 / std::tgamma(1.0 + 1.0 / shape);
            return random_functions::transformed(values[0], values[1], values[3], values[4], engine,
                [shape, scale](std::mt19937 &engine) { return std::weibull_distribution<double>(shape, scale)(engine); });
        }
        case FunctionId::RandomBinomial: {
            const double probability = values[2];
            const double rounded = std::round(values[3]);
            if (probability < 0.0 || probability > 1.0 || rounded < 0.0
                || rounded > static_cast<double>(std::numeric_limits<int>::max()))
                return std::nullopt;
            return random_functions::transformed(values[0], values[1], values[4], values[5], engine,
                [probability, rounded](std::mt19937 &engine) {
                    return static_cast<double>(std::binomial_distribution<int>(static_cast<int>(rounded), probability)(engine));
                });
        }
        case FunctionId::RandomNegativeBinomial: {
            const double probability = values[2];
            const double rounded = std::round(values[3]);
            if (probability <= 0.0 || probability > 1.0 || rounded < 1.0
                || rounded > static_cast<double>(std::numeric_limits<int>::max()))
                return std::nullopt;
            return random_functions::transformed(values[0], values[1], 0.0, 1.0, engine,
                [probability, rounded](std::mt19937 &engine) {
                    return static_cast<double>(std::negative_binomial_distribution<int>(static_cast<int>(rounded), probability)(engine))
                        + rounded;
                });
        }
        case FunctionId::RandomNormal: {
            const double standardDeviation = values[3];
            if (standardDeviation < 0.0)
                return std::nullopt;
            if (standardDeviation == 0.0)
                return random_functions::transformed(values[0], values[1], values[2], 0.0, engine,
                    [](std::mt19937 &) { return 0.0; });
            return random_functions::transformed(values[0], values[1], 0.0, 1.0, engine,
                [mean = values[2], standardDeviation](std::mt19937 &engine) {
                    return std::normal_distribution<double>(mean, standardDeviation)(engine);
                });
        }
        case FunctionId::RandomPoisson:
            if (values[2] < 0.0)
                return std::nullopt;
            return random_functions::transformed(values[0], values[1], values[3], values[4], engine,
                [mean = values[2]](std::mt19937 &engine) {
                    return static_cast<double>(std::poisson_distribution<int>(mean)(engine));
                });
        case FunctionId::RandomBeta: {
            const double alpha = values[2];
            const double beta = values[3];
            if (alpha <= 0.0 || beta <= 0.0)
                return std::nullopt;
            return random_functions::transformed(values[0], values[1], values[4], values[5], engine,
                [alpha, beta](std::mt19937 &engine) {
                    const double left = std::gamma_distribution<double>(alpha, 1.0)(engine);
                    const double right = std::gamma_distribution<double>(beta, 1.0)(engine);
                    return left + right > 0.0 ? left / (left + right) : std::numeric_limits<double>::quiet_NaN();
                });
        }
        case FunctionId::RandomTriangular: {
            const double start = values[2];
            const double peak = values[3];
            const double end = values[4];
            if (start >= end || peak < start || peak > end)
                return std::nullopt;
            const double split = (peak - start) / (end - start);
            return random_functions::transformed(values[0], values[1], 0.0, 1.0, engine,
                [start, peak, end, split](std::mt19937 &engine) {
                    const double unit = std::uniform_real_distribution<double>(0.0, 1.0)(engine);
                    return unit < split
                        ? start + std::sqrt(unit * (end - start) * (peak - start))
                        : end - std::sqrt((1.0 - unit) * (end - start) * (end - peak));
                });
        }
        default:
            return std::nullopt;
        }
    }

    template <typename Call>
    EvaluationResult extendedRandom(const Call &node, FunctionId id)
    {
        return mappedFunctionN<7>(node, id, [this, &node, id](const std::array<double, 7> &values) {
            return extendedRandomSample(node, id, values);
        });
    }

    template <typename Call>
    EvaluationResult builtin(const Call &node, const FunctionSignature &signature)
    {
        if (node.argumentCount() < signature.minArguments || node.argumentCount() > signature.maxArguments)
            return failure(&node, "Invalid argument count for function: " + node.nameKey());
        const FunctionId id = signature.id;
        switch (id) {
        case FunctionId::Time:
        case FunctionId::Dt:
        case FunctionId::StartTime:
        case FunctionId::StopTime:
        case FunctionId::Pi:
        case FunctionId::Infinity:
            return constant(node, id, node.nameKey());
        default:
            break;
        }
        if (id == FunctionId::IfThenElse) {
            EvaluationResult condition = evaluate(node.argument(0));
            if (!condition.value)
                return condition;
            return select(*condition.value, node.argument(1), node.argument(2), node);
        }
        if (id == FunctionId::ActiveInitial)
            return evaluate(node.argument(m_context.initialization ? 1 : 0));
        if (id == FunctionId::Step) {
            return mappedFunction(node, id, [this](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                return m_context.inputTime + m_context.inputDt / 2.0 > values[1] ? values[0] : 0.0;
            });
        }
        if (id == FunctionId::Pulse) {
            return mappedFunction(node, id, [this, &node](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                const double time = m_context.inputTime + m_context.inputDt / 2.0;
                if (time <= values[1])
                    return 0.0;
                double elapsed = time - values[1];
                const double interval = node.argumentCount() == 3 ? values[2] : 0.0;
                if (interval > 0.0)
                    elapsed = std::fmod(elapsed, interval);
                return elapsed < m_context.inputDt ? values[0] / m_context.inputDt : 0.0;
            });
        }
        if (id == FunctionId::VensimPulse) {
            return mappedFunction(node, id, [this](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                const double width = values[1] == 0.0 ? m_context.inputDt : values[1];
                const double time = m_context.inputTime + m_context.inputDt / 2.0;
                return time > values[0] && time < values[0] + width ? 1.0 : 0.0;
            });
        }
        if (id == FunctionId::PulseTrain) {
            return mappedFunction(node, id, [this](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                const double time = m_context.inputTime + m_context.inputDt / 2.0;
                const double width = values[1] <= m_context.inputDt ? m_context.inputDt : values[1];
                if (time <= values[0] || time > values[3])
                    return 0.0;
                if (values[2] <= 0.0)
                    return time < values[0] + width ? 1.0 : 0.0;
                if (width >= values[2])
                    return 1.0;
                const double phase = std::fmod(time - values[0], values[2]);
                return phase >= 0.0 && phase < width ? 1.0 : 0.0;
            });
        }
        if (id == FunctionId::Ramp) {
            return mappedFunction(node, id, [this](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                if (m_context.inputTime <= values[1])
                    return 0.0;
                if (m_context.inputTime < values[2])
                    return values[0] * (m_context.inputTime - values[1]);
                return values[0] * (values[2] - values[1]);
            });
        }
        if (id == FunctionId::Random || id == FunctionId::RandomUniform || id == FunctionId::Random01) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                const double minimum = id == FunctionId::Random01 ? 0.0 : values[0];
                const double maximum = id == FunctionId::Random01 ? 1.0 : values[1];
                if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum >= maximum)
                    return std::nullopt;
                const auto stream = streamId(node, values, id);
                if (!stream)
                    return std::nullopt;
                auto &random = m_context.randomStreams.stream(*stream);
                std::uniform_real_distribution<double> distribution(0.0, 1.0);
                for (int attempt = 0; attempt < maximumRandomAttempts; ++attempt) {
                    const double unit = distribution(random);
                    if (unit <= 0.0 || unit >= 1.0)
                        continue;
                    const double value = minimum + (maximum - minimum) * unit;
                    if (value > minimum && value < maximum)
                        return value;
                }
                return std::nullopt;
            });
        }
        if (id == FunctionId::Normal) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                if (!std::isfinite(values[0]) || !std::isfinite(values[1]) || values[1] < 0.0)
                    return std::nullopt;
                const auto stream = streamId(node, values, id);
                if (!stream)
                    return std::nullopt;
                if (values[1] == 0.0)
                    return values[0];
                return std::normal_distribution<double>(values[0], values[1])(m_context.randomStreams.stream(*stream));
            });
        }
        if (id == FunctionId::Lognormal) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                if (!std::isfinite(values[0]) || !std::isfinite(values[1]) || values[1] < 0.0
                    || values[0] < 0.0 || (values[0] == 0.0 && values[1] != 0.0))
                    return std::nullopt;
                const auto stream = streamId(node, values, id);
                if (!stream)
                    return std::nullopt;
                if (values[0] == 0.0 || values[1] == 0.0)
                    return values[0];
                const double ratio = values[1] / values[0];
                const double sigmaSquared = std::log1p(ratio * ratio);
                const double mu = std::log(values[0]) - sigmaSquared / 2.0;
                const double transformed = std::normal_distribution<double>(mu, std::sqrt(sigmaSquared))(
                    m_context.randomStreams.stream(*stream));
                return std::exp(transformed);
            });
        }
        if (id == FunctionId::Poisson) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                if (!std::isfinite(values[0]) || values[0] < 0.0)
                    return std::nullopt;
                const auto stream = streamId(node, values, id);
                if (!stream)
                    return std::nullopt;
                if (values[0] == 0.0)
                    return 0.0;
                return static_cast<double>(std::poisson_distribution<int>(values[0])(
                    m_context.randomStreams.stream(*stream)));
            });
        }
        if (id == FunctionId::Exprnd) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                if (!std::isfinite(values[0]) || values[0] <= 0.0)
                    return std::nullopt;
                const auto stream = streamId(node, values, id);
                if (!stream)
                    return std::nullopt;
                return std::exponential_distribution<double>(1.0 / values[0])(
                    m_context.randomStreams.stream(*stream));
            });
        }
        if (id == FunctionId::RandomExponential || id == FunctionId::RandomGamma || id == FunctionId::RandomWeibull
            || id == FunctionId::RandomBinomial || id == FunctionId::RandomNegativeBinomial
            || id == FunctionId::RandomNormal || id == FunctionId::RandomPoisson
            || id == FunctionId::RandomBeta || id == FunctionId::RandomTriangular)
            return extendedRandom(node, id);
        const bool arrayReduction = id == FunctionId::Sum || id == FunctionId::Prod || id == FunctionId::Mean
            || id == FunctionId::Stddev || id == FunctionId::Size;

        if (id == FunctionId::Elmcount) {
            const FormulaNode *argument = node.argument(0);
            if (argument->kind() != FormulaNodeKind::Reference)
                return failure(&node, "ELMCOUNT requires a dimension reference");
            const QString &name = static_cast<const ReferenceNode *>(argument)->nameKey();
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(name) : nullptr;
            if (!dimension)
                return failure(&node, "Unknown dimension for ELMCOUNT: " + name);
            return success(static_cast<double>(dimension->elements.size()));
        }

        QVector<Value> arguments;
        arguments.reserve(node.argumentCount());
        std::size_t vectorBase = 0;
        for (std::size_t position = 0; position < node.argumentCount(); ++position) {
            EvaluationResult value;
            if (position == 0 && id == FunctionId::VectorElmMap)
                value = vectorMapSource(node.argument(position), vectorBase);
            else if (position == 0 && id == FunctionId::VectorLookup)
                value = vectorLookupSource(node.argument(position));
            else if (position == 1 && (id == FunctionId::AllocateAvailable || id == FunctionId::DemandAtPrice
                || id == FunctionId::SupplyAtPrice)
                && node.argument(position)->kind() == FormulaNodeKind::Subscript)
                value = subscript(*static_cast<const SubscriptNode *>(node.argument(position)), true);
            else if (position < 2 && id == FunctionId::MarketP
                && node.argument(position)->kind() == FormulaNodeKind::Subscript)
                value = evaluate(static_cast<const SubscriptNode *>(node.argument(position))->target());
            else
                value = evaluate(node.argument(position));
            if (!value.value)
                return value;
            arguments.push_back(std::move(*value.value));
        }
        if (id == FunctionId::VectorElmMap)
            return vectorElmMap(node, arguments, vectorBase);
        if (id == FunctionId::VectorLookup)
            return vectorLookup(node, node.argument(0), arguments);
        if (id == FunctionId::VectorSelect)
            return vectorSelect(node, arguments);
        if (id == FunctionId::VectorSortOrder || id == FunctionId::VectorRank)
            return vectorSortOrder(node, arguments, id == FunctionId::VectorRank);
        if (id == FunctionId::VectorReorder)
            return vectorReorder(node, arguments);
        if (id == FunctionId::InvertMatrix)
            return invertMatrix(node, arguments);
        if (id == FunctionId::AllocateByPriority)
            return evaluateAllocateByPriority(node, arguments, m_context);
        if (id == FunctionId::AllocateAvailable)
            return evaluateAllocateAvailable(node, arguments, m_context);
        if (id == FunctionId::AllocP)
            return evaluateAllocP(node, arguments, m_context);
        if (id == FunctionId::MarketP)
            return evaluateMarketP(node, arguments, m_context);
        if (id == FunctionId::DemandAtPrice)
            return evaluateDemandAtPrice(node, arguments, m_context);
        if (id == FunctionId::SupplyAtPrice)
            return evaluateSupplyAtPrice(node, arguments, m_context);
        if (arrayReduction)
            return reduce(node, arguments[0], id);
        if (id == FunctionId::Xidz || id == FunctionId::Zidz) {
            EvaluationResult quotient = elementwise(arguments[0], arguments[1], node,
                [](double numerator, double denominator) { return numerator / denominator; });
            if (!quotient.value)
                return quotient;
            if (const auto *denominator = std::get_if<double>(&arguments[1])) {
                if (*denominator == 0.0)
                    return id == FunctionId::Zidz ? success(0.0) : success(arguments[2]);
                return quotient;
            }
            Value zero = 0.0;
            EvaluationResult missing = elementwise(arguments[1], zero, node,
                [](double denominator, double zeroValue) { return denominator == zeroValue ? 1.0 : 0.0; });
            if (!missing.value)
                return missing;
            return elementwise(*missing.value, id == FunctionId::Zidz ? zero : arguments[2], *quotient.value, node);
        }
        if (id == FunctionId::Rank)
            return rank(node, arguments);
        if ((id == FunctionId::Max || id == FunctionId::Min) && arguments.size() == 1 && arrayOf(arguments[0]))
            return reduce(node, arguments[0], id);
        const double first = std::get_if<double>(&arguments[0]) ? *std::get_if<double>(&arguments[0]) : 0.0;
        if (id == FunctionId::Max || id == FunctionId::Min) {
            const bool maximum = id == FunctionId::Max;
            return elementwise(arguments[0], arguments.size() == 1 ? arguments[0] : arguments[1], node,
                [maximum](double left, double right) { return maximum ? std::max(left, right) : std::min(left, right); });
        }
        if (id == FunctionId::Power)
            return elementwise(arguments[0], arguments[1], node, vensimPower);
        if (id == FunctionId::Modulo)
            return elementwise(arguments[0], arguments[1], node, vensimModulo);
        if (id == FunctionId::Log && arguments.size() == 2)
            return elementwise(arguments[0], arguments[1], node, vensimLog);
        if (id == FunctionId::Quantum) {
            return elementwise(arguments[0], arguments[1], node, [](double value, double quantum) {
                return quantum > 0.0 ? quantum * std::trunc(value / quantum) : value;
            });
        }
        return elementwise(arguments[0], node, [id, first](double value) {
            switch (id) {
            case FunctionId::Abs: return std::abs(value);
            case FunctionId::Arccos: return std::acos(value);
            case FunctionId::Arcsin: return std::asin(value);
            case FunctionId::Arctan: return std::atan(value);
            case FunctionId::Cos: return std::cos(value);
            case FunctionId::Cosh: return std::cosh(value);
            case FunctionId::Sinh: return std::sinh(value);
            case FunctionId::Tanh: return std::tanh(value);
            case FunctionId::GammaLn:
                return value > 0.0 ? std::lgamma(value) : std::numeric_limits<double>::quiet_NaN();
            case FunctionId::Exp: return std::exp(value);
            case FunctionId::Integer: return std::trunc(value);
            case FunctionId::Int: return std::floor(value);
            case FunctionId::Ln:
            case FunctionId::Log: return std::log(value);
            case FunctionId::Log10: return std::log10(value);
            case FunctionId::Sin: return std::sin(value);
            case FunctionId::Sqrt: return std::sqrt(value);
            case FunctionId::Tan: return std::tan(value);
            default: return first;
            }
        });
    }

    const EvaluationContext &m_context;
};

} // namespace

bool ensureCachedValueShape(CachedValuePlan &plan, const Value &value, QVector<CachedValuePlan> &plans,
    QVector<double> &values, QVector<bool> &initialized)
{
    return ensurePlanShape(plan, value, [&](std::size_t oldCount, std::size_t newCount) {
        const std::size_t target = static_cast<std::size_t>(&plan - plans.data());
        const QVector<double> oldValues = values;
        const QVector<bool> oldInitialized = initialized;
        QVector<std::size_t> oldBases;
        QVector<std::size_t> oldCounts;
        for (const CachedValuePlan &entry : plans) {
            oldBases.push_back(entry.base);
            oldCounts.push_back(entry.count);
        }
        std::size_t total = 0;
        for (CachedValuePlan &entry : plans) {
            entry.base = total;
            total += &entry == &plan ? newCount : entry.count;
        }
        values.fill(0.0, total);
        initialized.fill(false, total);
        for (std::size_t index = 0; index < plans.size(); ++index) {
            const std::size_t count = index == target ? newCount : oldCounts[index];
            for (std::size_t flat = 0; flat < count; ++flat) {
                if (oldValues.isEmpty())
                    continue;
                const std::size_t source = oldBases[index] + (oldCounts[index] == 1 ? 0 : flat);
                const std::size_t targetSlot = plans[index].base + flat;
                values[targetSlot] = oldValues[source];
                initialized[targetSlot] = oldInitialized[source];
            }
        }
        return true;
    });
}

ArraySelectionResult resolveArraySelection(const FormulaNode *target, const ArrayValue &input,
    const EvaluationContext &context, bool fullLastDimension)
{
    return Evaluator(context).selectArray(target, input, fullLastDimension);
}

EvaluationResult evaluateFormula(const FormulaNode *node, const EvaluationContext &context)
{
    return Evaluator(context).evaluate(node);
}

} // namespace qds::core
