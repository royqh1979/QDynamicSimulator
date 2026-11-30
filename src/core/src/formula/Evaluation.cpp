#include <core/formula/Evaluation.h>

#include <core/formula/Binding.h>
#include <core/formula/Function.h>
#include <core/Lookup.h>
#include <core/Macro.h>

#include <QHash>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <type_traits>
#include <utility>
#ifdef QDS_PROFILE_MACRO_TIMING
#include <x86intrin.h>
#endif

namespace qds::core {

constexpr int maximumRandomAttempts = 2000;

#ifdef QDS_PROFILE_MACRO_TIMING
std::array<quint64, static_cast<std::size_t>(MacroProfilePhase::Count)> macroTimes {};

void resetMacroProfileTimes()
{
    macroTimes.fill(0);
}

QVector<quint64> macroProfileTimes()
{
    return QVector<quint64>(macroTimes.begin(), macroTimes.end());
}

MacroProfileTimer::MacroProfileTimer(MacroProfilePhase phase)
    : m_phase(phase)
    , m_start(__rdtsc())
{
}

MacroProfileTimer::~MacroProfileTimer()
{
    macroTimes[static_cast<std::size_t>(m_phase)] += __rdtsc() - m_start;
}
#endif

ValueArena::ValueArena(std::size_t localValueCapacity)
    : m_localCapacity(localValueCapacity)
{
}

ValueArena::~ValueArena()
{
    restore(0);
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        m_values[slot].~Value();
    ::operator delete(m_values);
}

ValueArena::ValueArena(ValueArena &&other) noexcept
    : m_values(other.m_values)
    , m_globalCount(other.m_globalCount)
    , m_globalValueCount(other.m_globalValueCount)
    , m_localCapacity(other.m_localCapacity)
    , m_valueSP(other.m_valueSP)
{
    other.m_values = nullptr;
    other.m_globalCount = 0;
    other.m_globalValueCount = 0;
    other.m_valueSP = 0;
}

ValueArena &ValueArena::operator=(ValueArena &&other) noexcept
{
    if (this == &other)
        return *this;
    restore(0);
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        m_values[slot].~Value();
    ::operator delete(m_values);
    m_values = other.m_values;
    m_globalCount = other.m_globalCount;
    m_globalValueCount = other.m_globalValueCount;
    m_localCapacity = other.m_localCapacity;
    m_valueSP = other.m_valueSP;
    other.m_values = nullptr;
    other.m_globalCount = 0;
    other.m_globalValueCount = 0;
    other.m_valueSP = 0;
    return *this;
}

bool ValueArena::allocate()
{
    if (m_values)
        return true;
    if (m_localCapacity > std::numeric_limits<std::size_t>::max() - m_globalValueCount)
        return false;
    const std::size_t count = m_globalValueCount + m_localCapacity;
    if (count > std::numeric_limits<std::size_t>::max() / sizeof(Value))
        return false;
    m_values = static_cast<Value *>(::operator new(count * sizeof(Value)));
    for (StateSlot slot = 0; slot < m_globalValueCount; ++slot)
        new (m_values + slot) Value(0.0);
    return true;
}

bool ValueArena::setLocalValueCapacity(std::size_t capacity)
{
    if (m_values)
        return false;
    m_localCapacity = capacity;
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

std::optional<ValueSlot> ValueArena::pushValue(Value value)
{
    if (m_valueSP >= m_localCapacity || !allocate())
        return std::nullopt;
    const ValueSlot slot = m_globalValueCount + m_valueSP;
    new (m_values + slot) Value(std::move(value));
    ++m_valueSP;
    return slot;
}

void ValueArena::restore(std::size_t mark)
{
    Q_ASSERT(mark <= m_valueSP);
    while (m_valueSP > mark) {
        --m_valueSP;
        m_values[m_globalValueCount + m_valueSP].~Value();
    }
}

void ValueArena::copyGlobals(StateSlot sourceBase, StateSlot targetBase)
{
    for (StateSlot slot = 0; slot < m_globalCount; ++slot)
        m_values[targetBase + slot] = m_values[sourceBase + slot];
}

ExecutionStack::ExecutionStack(ValueArena &arena)
    : m_arena(&arena)
{
}

ExecutionStack::~ExecutionStack()
{
    restore({0, 0, 0});
    ::operator delete(m_values);
}

ExecutionStack::ExecutionStack(ExecutionStack &&other) noexcept
    : m_arena(other.m_arena)
    , m_values(other.m_values)
    , m_valueCount(other.m_valueCount)
    , m_frames(other.m_frames)
    , m_frameCount(other.m_frameCount)
{
    other.m_values = nullptr;
    other.m_valueCount = 0;
    other.m_frameCount = 0;
}

ExecutionStack &ExecutionStack::operator=(ExecutionStack &&other) noexcept
{
    if (this == &other)
        return *this;
    restore({0, 0, 0});
    ::operator delete(m_values);
    m_arena = other.m_arena;
    m_values = other.m_values;
    m_valueCount = other.m_valueCount;
    m_frames = other.m_frames;
    m_frameCount = other.m_frameCount;
    other.m_values = nullptr;
    other.m_valueCount = 0;
    other.m_frameCount = 0;
    return *this;
}

void ExecutionStack::restore(const Mark &mark)
{
    Q_ASSERT(mark.values <= m_valueCount && mark.frames <= m_frameCount);
    while (m_valueCount > mark.values) {
        --m_valueCount;
        m_values[m_valueCount].~StackEntry();
    }
    m_arena->restore(mark.arenaValues);
    m_frameCount = mark.frames;
}

bool ExecutionStack::pushValue(Value value)
{
    if (m_valueCount >= defaultEntryCapacity)
        return false;
    if (!m_values)
        m_values = static_cast<StackEntry *>(::operator new(defaultEntryCapacity * sizeof(StackEntry)));
    new (m_values + m_valueCount) StackEntry(std::move(value));
    ++m_valueCount;
    return true;
}

bool ExecutionStack::pushLocalValue(Value value)
{
    const auto slot = m_arena->pushValue(std::move(value));
    return slot && pushSlot(*slot);
}

bool ExecutionStack::pushSlot(ValueSlot slot)
{
    if (m_valueCount >= defaultEntryCapacity)
        return false;
    if (!m_values)
        m_values = static_cast<StackEntry *>(::operator new(defaultEntryCapacity * sizeof(StackEntry)));
    new (m_values + m_valueCount) StackEntry(slot);
    ++m_valueCount;
    return true;
}

Value &ExecutionStack::directValue(std::size_t index)
{
    Q_ASSERT(index < m_valueCount);
    return std::get<Value>(m_values[index]);
}

const Value &ExecutionStack::directValue(std::size_t index) const
{
    Q_ASSERT(index < m_valueCount);
    return std::get<Value>(m_values[index]);
}

Value &ExecutionStack::slotValue(std::size_t index)
{
    Q_ASSERT(index < m_valueCount);
    return m_arena->value(std::get<ValueSlot>(m_values[index]));
}

const Value &ExecutionStack::slotValue(std::size_t index) const
{
    Q_ASSERT(index < m_valueCount);
    return m_arena->value(std::get<ValueSlot>(m_values[index]));
}

Value &ExecutionStack::value(std::size_t index)
{
    if (auto *direct = std::get_if<Value>(&m_values[index]))
        return *direct;
    return m_arena->value(std::get<ValueSlot>(m_values[index]));
}

const Value &ExecutionStack::value(std::size_t index) const
{
    if (const auto *direct = std::get_if<Value>(&m_values[index]))
        return *direct;
    return m_arena->value(std::get<ValueSlot>(m_values[index]));
}

bool ExecutionStack::pushFrame(std::size_t base, const MacroDefinition *source)
{
    if (m_frameCount >= m_frames.size())
        return false;
    m_frames[m_frameCount++] = {base, source, nullptr};
    return true;
}

bool ExecutionStack::pushFrame(std::size_t base, const CompiledMacroDefinition *compiled)
{
    if (m_frameCount >= m_frames.size())
        return false;
    m_frames[m_frameCount++] = {base, nullptr, compiled};
    return true;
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

EvaluationContext::EvaluationContext()
    : executionStack(valueArena)
{
}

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
    arrayStorageOrder = other.arrayStorageOrder;
    initialization = other.initialization;
    readVariable = std::move(other.readVariable);
    readState = std::move(other.readState);
    writeStateSlot = std::move(other.writeStateSlot);
    readLookup = std::move(other.readLookup);
    readDimension = std::move(other.readDimension);
    readMacro = std::move(other.readMacro);
    executionStack = std::move(other.executionStack);
    valueArena = std::move(other.valueArena);
    executionStack.bindArena(valueArena);
    stateBase = other.stateBase;
    randomStreams = std::move(other.randomStreams);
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
    integratedStateValues = other.integratedStateValues;
    integratedStateInputs = other.integratedStateInputs;
    integratedStateAverageTimes = other.integratedStateAverageTimes;
    integratedStateInitialized = other.integratedStateInitialized;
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
    result.arrayStorageOrder = arrayStorageOrder;
    result.initialization = initialization;
    result.stateBase = stateBase;
    result.readVariable = readVariable;
    result.readState = readState;
    result.writeStateSlot = writeStateSlot;
    result.readLookup = readLookup;
    result.readDimension = readDimension;
    result.readMacro = readMacro;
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
    result.integratedStateValues = integratedStateValues;
    result.integratedStateInputs = integratedStateInputs;
    result.integratedStateAverageTimes = integratedStateAverageTimes;
    result.integratedStateInitialized = integratedStateInitialized;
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
            if (!m_array || !validArray(*m_array) || m_array->dimensions().size() != m_dimensions.size()) {
                m_valid = false;
                return;
            }
            m_direct = (m_array->dimensions() == m_dimensions && m_array->shape() == m_shape)
                || ArrayStorage::sameLayout(m_array->dimensions(), m_array->shape(),
                    m_dimensions, m_shape, context.arrayStorageOrder);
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
            m_positions.reserve(m_dimensions.size());
            for (const QString &name : m_dimensions) {
                const auto found = std::find(m_array->dimensions().begin(), m_array->dimensions().end(), name);
                if (found == m_array->dimensions().end()) {
                    m_valid = false;
                    return;
                }
                m_positions.push_back(static_cast<std::size_t>(found - m_array->dimensions().begin()));
            }
            m_steps = ArrayStorage::storageStrides(m_array->dimensions(), m_array->shape(), context.arrayStorageOrder);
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
            return atCoordinates(ArrayStorage::coordinates(flat, m_dimensions, m_shape, m_context.arrayStorageOrder));
        }

        std::optional<double> atCoordinates(const QVector<std::size_t> &coordinates) const
        {
            if (const auto *scalar = std::get_if<double>(&m_value))
                return *scalar;
            if (!m_valid || coordinates.size() != m_shape.size())
                return std::nullopt;
            std::size_t flat = 0;
            if (m_direct) {
                if (m_context.arrayStorageOrder == ArrayStorage::Order::Logical
                    || std::is_sorted(m_dimensions.begin(), m_dimensions.end())) {
                    for (std::size_t index = 0; index < coordinates.size(); ++index)
                        flat = flat * m_shape[index] + coordinates[index];
                } else {
                    flat = ArrayStorage::flatIndex(coordinates, m_dimensions, m_shape, m_context.arrayStorageOrder);
                }
            } else {
                for (std::size_t index = 0; index < coordinates.size(); ++index)
                    flat += coordinates[index] * m_steps[m_positions[index]];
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
            case ReferenceTargetKind::MacroParameter:
            case ReferenceTargetKind::MacroLocal:
                return localReference(*static_cast<const LocalReferenceNode *>(node));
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

    struct LocalReference {
        std::size_t slot;
        ReferenceTargetKind kind;
    };

    std::optional<LocalReference> localIndex(const QString &nameKey) const
    {
        ExecutionStack &stack = m_context.executionStack;
        if (stack.frameCount() == 0)
            return std::nullopt;
        const ExecutionStack::Frame &frame = stack.currentFrame();
        if (frame.source) {
            for (std::size_t index = 0; index < frame.source->parameters().size(); ++index) {
                if (frame.source->parameters()[index].nameKey() == nameKey)
                    return LocalReference {index, ReferenceTargetKind::MacroParameter};
            }
            const std::size_t base = frame.source->parameters().size();
            const std::size_t main = mainEquation(*frame.source);
            for (std::size_t index = 0; index < frame.source->equations().size(); ++index) {
                if (index != main && frame.source->equations()[index].nameKey() == nameKey) {
                    return LocalReference {base + index - (index > main ? 1 : 0),
                        ReferenceTargetKind::MacroLocal};
                }
            }
        } else if (frame.compiled) {
            for (std::size_t index = 0; index < frame.compiled->parameters().size(); ++index) {
                if (frame.compiled->parameters()[index].nameKey() == nameKey)
                    return LocalReference {index, ReferenceTargetKind::MacroParameter};
            }
        }
        return std::nullopt;
    }

    bool hasLocal(const QString &nameKey) const
    {
        return localIndex(nameKey).has_value();
    }

    EvaluationResult boundReference(const BoundReferenceNode &node)
    {
        switch (node.targetKind()) {
        case ReferenceTargetKind::ModelVariable:
            if (!m_context.readState)
                return failure(&node, "No variable reader for: " + node.nameKey());
            return checkedValue(m_context.readState(node.stateSlot()), node.nameKey(), node);
        case ReferenceTargetKind::Dimension:
            for (std::size_t index = 0; index < m_context.scope.dimensions.size(); ++index) {
                if (m_context.scope.dimensions[index] == node.nameKey()
                    && index < m_context.scope.indices.size())
                    return success(static_cast<double>(m_context.scope.indices[index] + 1));
            }
            return failure(&node, "Dimension requires a current array element: " + node.nameKey());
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

    Value &localValue(ExecutionStack &stack, const ExecutionStack::Frame &frame, const LocalReference &reference)
    {
#ifdef QT_DEBUG
        const std::size_t parameters = frame.source ? frame.source->parameters().size()
            : frame.compiled->parameters().size();
        const std::size_t equations = frame.source ? frame.source->equations().size()
            : frame.compiled->equations().size();
        Q_ASSERT(reference.slot < parameters + (equations > 0 ? equations - 1 : 0));
        if (reference.kind == ReferenceTargetKind::MacroParameter)
            Q_ASSERT(reference.slot < parameters);
        else
            Q_ASSERT(reference.kind == ReferenceTargetKind::MacroLocal && reference.slot >= parameters);
#endif
        return stack.value(frame.base + reference.slot);
    }

    EvaluationResult localReference(std::size_t slot, const ReferenceNode &node)
    {
        ExecutionStack &stack = m_context.executionStack;
        if (stack.frameCount() == 0)
            return failure(&node, "Unresolved macro parameter: " + node.nameKey());
        const ExecutionStack::Frame &frame = stack.currentFrame();
#ifdef QT_DEBUG
        const std::size_t parameters = frame.source ? frame.source->parameters().size()
            : frame.compiled->parameters().size();
        const std::size_t equations = frame.source ? frame.source->equations().size()
            : frame.compiled->equations().size();
        Q_ASSERT(slot < parameters + (equations > 0 ? equations - 1 : 0));
        if (node.targetKind() == ReferenceTargetKind::MacroParameter)
            Q_ASSERT(slot < parameters);
        else if (node.targetKind() == ReferenceTargetKind::MacroLocal)
            Q_ASSERT(slot >= parameters);
#endif
        return success(stack.value(frame.base + slot));
    }

    EvaluationResult localReference(const LocalReferenceNode &node)
    {
        return localReference(node.slot(), node);
    }

    EvaluationResult reference(const ReferenceNode &node)
    {
        if (const auto index = localIndex(node.nameKey())) {
            const ExecutionStack::Frame &frame = m_context.executionStack.currentFrame();
            return success(localValue(m_context.executionStack, frame, *index));
        }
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
                for (std::size_t index = 0; index < m_context.scope.dimensions.size(); ++index) {
                    if (m_context.scope.dimensions[index] == dimension->nameKey
                        && index < m_context.scope.indices.size())
                        return success(static_cast<double>(m_context.scope.indices[index] + 1));
                }
                return failure(&node, "Dimension requires a current array element: " + node.nameKey());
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
        if (const auto *scalar = std::get_if<double>(&value))
            return success(ArrayValue {dimensions, shape, QVector<double>(count, *scalar)});

        const ArrayValue &input = *arrayOf(value);
        if (!validArray(input) || input.dimensions().size() != dimensions.size())
            return failure(&node, "Array dimensions are incompatible");
        if ((input.dimensions() == dimensions && input.shape() == shape)
            || ArrayStorage::sameLayout(input.dimensions(), input.shape(), dimensions, shape, m_context.arrayStorageOrder))
            return success(input);
        QVector<std::size_t> inputPositions;
        inputPositions.reserve(dimensions.size());
        for (const QString &name : dimensions) {
            const auto found = std::find(input.dimensions().begin(), input.dimensions().end(), name);
            if (found == input.dimensions().end())
                return failure(&node, "Array dimensions are incompatible");
            inputPositions.push_back(static_cast<std::size_t>(found - input.dimensions().begin()));
        }
        for (std::size_t index = 0; index < input.shape().size(); ++index) {
            const Dimension *dimension = m_context.readDimension ? m_context.readDimension(input.dimensions()[index]) : nullptr;
            if (!dimension || input.shape()[index] != dimension->elements.size())
                return failure(&node, "Array shape does not match its dimensions");
        }
        QVector<double> outputValues(count);
        const QVector<std::size_t> inputSteps = ArrayStorage::storageStrides(
            input.dimensions(), input.shape(), m_context.arrayStorageOrder);
        for (std::size_t flat = 0; flat < count; ++flat) {
            const QVector<std::size_t> outputCoordinates = m_context.arrayStorageOrder == ArrayStorage::Order::Logical
                ? coordinates(flat, shape)
                : ArrayStorage::coordinates(flat, dimensions, shape, m_context.arrayStorageOrder);
            std::size_t inputFlat = 0;
            for (std::size_t index = 0; index < dimensions.size(); ++index)
                inputFlat += outputCoordinates[index] * inputSteps[inputPositions[index]];
            outputValues[flat] = input.values()[inputFlat];
        }
        return success(ArrayValue {dimensions, shape, std::move(outputValues)});
    }

    template <typename Operation>
    EvaluationResult elementwise(const Value &left, const Value &right, const FormulaNode &node, Operation operation)
    {
        if (const auto *lhs = std::get_if<double>(&left)) {
            if (const auto *rhs = std::get_if<double>(&right))
                return success(operation(*lhs, *rhs));
        }
        QVector<QString> dimensions = m_context.scope.indices.isEmpty()
            ? m_context.scope.dimensions : QVector<QString> {};
        if (dimensions.isEmpty()) {
            if (arrayOf(left))
                dimensions = arrayOf(left)->dimensions();
            else if (arrayOf(right))
                dimensions = arrayOf(right)->dimensions();
        }
        const auto *leftScalar = std::get_if<double>(&left);
        const auto *rightScalar = std::get_if<double>(&right);
        if ((leftScalar && arrayOf(right)) || (rightScalar && arrayOf(left))) {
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
    EvaluationResult elementwise(const Value &input, const FormulaNode &node, Operation operation)
    {
        if (const auto *scalar = std::get_if<double>(&input))
            return success(operation(*scalar));
        EvaluationResult value = broadcast(input, m_context.scope.dimensions.isEmpty() || !m_context.scope.indices.isEmpty()
                ? arrayOf(input)->dimensions() : m_context.scope.dimensions, node);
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
        if (const auto *scalar = std::get_if<double>(&*left.value)) {
            if (node.op() == BinaryOperator::And && !truth(*scalar))
                return success(0.0);
            if (node.op() == BinaryOperator::Or && truth(*scalar))
                return success(1.0);
        }
        EvaluationResult right = evaluate(node.right());
        if (!right.value)
            return right;
        return elementwise(*left.value, *right.value, node, [&node](double lhs, double rhs) {
            switch (node.op()) {
            case BinaryOperator::Power: return std::pow(lhs, rhs);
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
        });
    }

    EvaluationResult select(const Value &condition, const FormulaNode *thenNode, const FormulaNode *elseNode,
        const FormulaNode &node)
    {
        if (const auto *scalar = std::get_if<double>(&condition))
            return evaluate(truth(*scalar) ? thenNode : elseNode);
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
        const QVector<double> inputValues = ArrayStorage::logicalValues(
            input.values(), input.dimensions(), input.shape(), m_context.arrayStorageOrder);
        QVector<double> values = inputValues;
        std::reverse(dimensions.begin(), dimensions.end());
        std::reverse(shape.begin(), shape.end());
        const QVector<std::size_t> outputSteps = strides(shape);
        for (std::size_t flat = 0; flat < input.values().size(); ++flat) {
            const QVector<std::size_t> inputCoordinates = coordinates(flat, input.shape());
            std::size_t outputFlat = 0;
            for (std::size_t index = 0; index < inputCoordinates.size(); ++index)
                outputFlat += inputCoordinates[index] * outputSteps[shape.size() - 1 - index];
            values[outputFlat] = inputValues[flat];
        }
        return success(ArrayValue {dimensions, shape, ArrayStorage::physicalValues(
            std::move(values), dimensions, shape, m_context.arrayStorageOrder)});
    }

    EvaluationResult subscript(const SubscriptNode &node)
    {
        EvaluationResult target = evaluate(node.target());
        if (!target.value)
            return target;
        const ArrayValue *input = arrayOf(*target.value);
        if (!input)
            return failure(&node, "Subscript target is not an array");
        if (node.indexCount() > input->dimensions().size())
            return failure(&node, "Too many array subscripts");

        struct Selection {
            std::size_t begin = 0;
            std::size_t end = 0;
            bool preserve = false;
        };
        QVector<Selection> selections(input->dimensions().size());
        for (std::size_t position = 0; position < selections.size(); ++position) {
            selections[position].end = input->shape()[position] - 1;
            selections[position].preserve = true;
        }
        for (std::size_t position = 0; position < node.indexCount(); ++position) {
            Selection selection {0, input->shape()[position] - 1, false};
            const FormulaNode *indexNode = node.index(position);
            if (indexNode->kind() == FormulaNodeKind::Wildcard) {
                selection.preserve = true;
            } else if (indexNode->kind() == FormulaNodeKind::Range) {
                const auto *range = static_cast<const RangeNode *>(indexNode);
                EvaluationResult first = evaluate(range->begin());
                EvaluationResult last = evaluate(range->end());
                if (!first.value)
                    return first;
                if (!last.value)
                    return last;
                const auto *begin = std::get_if<double>(&*first.value);
                const auto *end = std::get_if<double>(&*last.value);
                if (!begin || !end || !subscriptIndex(*begin, input->shape()[position], selection.begin)
                    || !subscriptIndex(*end, input->shape()[position], selection.end)
                    || selection.begin > selection.end)
                    return success(0.0);
                selection.preserve = true;
            } else {
                bool resolved = false;
                bool preserve = false;
                QString dimensionName;
                if (indexNode->kind() == FormulaNodeKind::DimensionPosition) {
                    const auto *dimensionPosition = static_cast<const DimensionPositionNode *>(indexNode);
                    if (dimensionPosition->position() == 0
                        || dimensionPosition->position() > m_context.scope.dimensions.size())
                        return success(0.0);
                    dimensionName = m_context.scope.dimensions[dimensionPosition->position() - 1];
                    resolved = true;
                } else if (indexNode->kind() == FormulaNodeKind::Reference) {
                    const auto *referenceNode = static_cast<const ReferenceNode *>(indexNode);
                    if (referenceNode->targetKind() == ReferenceTargetKind::Dimension) {
                        dimensionName = referenceNode->nameKey();
                        resolved = true;
                    } else if (referenceNode->targetKind() == ReferenceTargetKind::Unresolved) {
                        if (hasLocal(referenceNode->nameKey())) {
                            EvaluationResult value = reference(*referenceNode);
                            if (!value.value)
                                return value;
                            const auto *number = std::get_if<double>(&*value.value);
                            if (!number || !subscriptIndex(*number, input->shape()[position], selection.begin))
                                return success(0.0);
                            selection.end = selection.begin;
                            resolved = true;
                        } else {
                            const Dimension *dimension = m_context.readDimension
                                ? m_context.readDimension(input->dimensions()[position]) : nullptr;
                            if (!dimension)
                                return failure(indexNode, "Unknown array dimension: " + input->dimensions()[position]);
                            if (referenceNode->nameKey() == dimension->nameKey) {
                                dimensionName = dimension->nameKey;
                                resolved = true;
                            } else if (const DimensionElement *element = dimension->findElement(referenceNode->nameKey())) {
                                selection.begin = selection.end = static_cast<std::size_t>(element - dimension->elements.data());
                                resolved = true;
                            } else if (referenceNode->nameKey().contains(QChar('.'))) {
                                EvaluationResult value = reference(*referenceNode);
                                if (!value.value)
                                    return value;
                                const double number = *std::get_if<double>(&*value.value);
                                if (!subscriptIndex(number, input->shape()[position], selection.begin))
                                    return success(0.0);
                                selection.end = selection.begin;
                                resolved = true;
                            }
                        }
                    }
                }
                if (resolved && !dimensionName.isEmpty()) {
                    const auto scope = std::find(m_context.scope.dimensions.begin(), m_context.scope.dimensions.end(), dimensionName);
                    if (scope != m_context.scope.dimensions.end()) {
                        const std::size_t scopeIndex = static_cast<std::size_t>(scope - m_context.scope.dimensions.begin());
                        if (scopeIndex < m_context.scope.indices.size()) {
                            selection.begin = selection.end = m_context.scope.indices[scopeIndex];
                            if (selection.begin >= input->shape()[position])
                                return success(0.0);
                        } else {
                            preserve = true;
                        }
                    } else {
                        preserve = true;
                    }
                    selection.preserve = preserve;
                } else if (!resolved) {
                    EvaluationResult value = evaluate(indexNode);
                    if (!value.value)
                        return value;
                    const auto *number = std::get_if<double>(&*value.value);
                    if (!number || !subscriptIndex(*number, input->shape()[position], selection.begin))
                        return success(0.0);
                    selection.end = selection.begin;
                }
            }
            selections[position] = selection;
        }

        const QVector<std::size_t> inputSteps = ArrayStorage::storageStrides(
            input->dimensions(), input->shape(), m_context.arrayStorageOrder);
        const bool sliced = std::any_of(selections.begin(), selections.end(), [](const Selection &selection) {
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
        return success(ArrayValue {dimensions, shape, ArrayStorage::physicalValues(
            std::move(values), dimensions, shape, m_context.arrayStorageOrder)});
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
        return success(ArrayValue {m_context.scope.dimensions, shape, ArrayStorage::physicalValues(
            std::move(values), m_context.scope.dimensions, shape, m_context.arrayStorageOrder)});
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
        const QVector<double> values = ArrayStorage::logicalValues(
            array->values(), array->dimensions(), array->shape(), m_context.arrayStorageOrder);
        switch (id) {
        case FunctionId::Sum:
            return success(std::accumulate(values.begin(), values.end(), 0.0));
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
        const QVector<double> primaryValues = primary ? ArrayStorage::logicalValues(
            primary->values(), primary->dimensions(), primary->shape(), m_context.arrayStorageOrder)
            : QVector<double> {};
        const auto number = [&arguments, &primaryValues](std::size_t index) {
            if (arrayOf(arguments[0]))
                return primaryValues[index];
            return *std::get_if<double>(&arguments[0]);
        };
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
        const QVector<double> secondaryValues = secondary ? ArrayStorage::logicalValues(
            secondary->values(), secondary->dimensions(), secondary->shape(), m_context.arrayStorageOrder)
            : QVector<double> {};
        std::sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
            if (number(left) != number(right))
                return number(left) < number(right);
            if (secondary && secondaryValues[left] != secondaryValues[right])
                return secondaryValues[left] < secondaryValues[right];
            return left < right;
        });
        return success(static_cast<double>(order[rankIndex] + 1));
    }

    std::size_t outputCount(const MacroDefinition &definition) const { return definition.outputs().size(); }
    std::size_t outputCount(const CompiledMacroDefinition &definition) const { return definition.outputCount(); }

    const FormulaNode *equationRoot(const MacroDefinition &definition, std::size_t index) const
    {
        return definition.equations()[index].formula().root();
    }
    const FormulaNode *equationRoot(const CompiledMacroDefinition &definition, std::size_t index) const
    {
        return definition.equations()[index].root();
    }

    QVector<std::size_t> evaluationOrder(const MacroDefinition &definition) const
    {
        return macroExecutionOrder(definition).equations;
    }
    const QVector<std::size_t> &evaluationOrder(const CompiledMacroDefinition &definition) const
    {
        return definition.evaluationOrder();
    }

    std::size_t mainEquation(const MacroDefinition &definition) const
    {
        for (std::size_t index = 0; index < definition.equations().size(); ++index) {
            if (definition.equations()[index].nameKey() == definition.nameKey())
                return index;
        }
        return 0;
    }
    std::size_t mainEquation(const CompiledMacroDefinition &definition) const
    {
        return definition.mainEquation();
    }

    std::size_t entrySlot(const MacroDefinition &definition, std::size_t equation) const
    {
        const std::size_t main = mainEquation(definition);
        return definition.parameters().size() + equation - (equation > main ? 1 : 0);
    }
    std::size_t entrySlot(const CompiledMacroDefinition &definition, std::size_t equation) const
    {
        const std::size_t main = mainEquation(definition);
        return definition.parameters().size() + equation - (equation > main ? 1 : 0);
    }

    std::optional<std::size_t> outputPosition(const MacroDefinition &definition, std::size_t equation) const
    {
        for (std::size_t position = 0; position < definition.outputs().size(); ++position) {
            if (definition.equations()[equation].nameKey() == definition.outputs()[position].nameKey())
                return position;
        }
        return std::nullopt;
    }
    std::optional<std::size_t> outputPosition(const CompiledMacroDefinition &definition, std::size_t equation) const
    {
        return definition.outputPosition(equation);
    }

    std::optional<ValueSlot> resolveOutput(const BoundOutputTarget &target, std::size_t callerBase)
    {
        if (target.kind == OutputTargetKind::ModelVariable) {
            if (!m_context.writeStateSlot || !m_context.writeStateSlot(target.state))
                return std::nullopt;
            return m_context.stateBase + target.state;
        }
        return m_context.executionStack.slot(callerBase + target.slot);
    }

    bool assignStackValue(ExecutionStack &stack, std::size_t slot, EvaluationResult result)
    {
        if (!result.value)
            return false;
        if (m_context.scope.indices.isEmpty()) {
            stack.slotValue(slot) = std::move(*result.value);
            return true;
        }
        Value &target = stack.slotValue(slot);
        if (std::holds_alternative<ArrayValue>(*result.value)) {
            target = std::move(*result.value);
        } else if (!m_context.scope.indices.isEmpty()) {
            auto *array = std::get_if<ArrayValue>(&target);
            const auto *value = std::get_if<double>(&*result.value);
            if (!array || !value || m_context.scope.elementIndex >= array->values().size())
                return false;
            array->values()[m_context.scope.elementIndex] = *value;
        } else {
            target = std::move(*result.value);
        }
        return true;
    }

    bool pushLocalValue(ExecutionStack &stack)
    {
        if (m_context.scope.indices.isEmpty())
            return stack.pushLocalValue(0.0);
        const auto shape = shapeFor(m_context.scope.dimensions);
        if (!shape)
            return false;
        return stack.pushLocalValue(ArrayValue {m_context.scope.dimensions, *shape,
            QVector<double>(elementCount(*shape), 0.0)});
    }

    template <bool WithOutputs, bool WithDefinitions, typename Call, typename Definition>
    EvaluationResult invokeMacroImpl(const Call &node, const Definition &definition)
    {
#ifdef QDS_PROFILE_MACRO_TIMING
        MacroProfileTimer invokeTimer(MacroProfilePhase::Invoke);
#endif
        ExecutionStack &stack = m_context.executionStack;
        if (stack.frameCount() >= ExecutionStack::maximumFrameDepth)
            return failure(&node, "Macro recursion depth limit exceeded");
        if constexpr (WithOutputs && std::is_base_of_v<BoundCallNode, Call>) {
            if (node.boundOutputCount() != outputCount(definition))
                return failure(&node, "Invalid macro output count");
        }
        const std::size_t callerBase = stack.frameCount() > 0 ? stack.currentFrame().base : 0;
        const ExecutionStackGuard guard(stack);
        const std::size_t base = stack.mark().values;
        {
#if defined(QDS_PROFILE_MACRO_TIMING) && !defined(QDS_PROFILE_MACRO_TIMING_INVOKE_ONLY)
            MacroProfileTimer timer(MacroProfilePhase::Arguments);
#endif
        for (int position = 0; position < node.argumentCount(); ++position) {
            EvaluationResult value = evaluate(node.argument(position));
            if (!value.value)
                return value;
            if (!stack.pushValue(std::move(*value.value)))
                return failure(&node, "Execution stack overflow");
        }
        }

        const std::size_t main = mainEquation(definition);
        {
#if defined(QDS_PROFILE_MACRO_TIMING) && !defined(QDS_PROFILE_MACRO_TIMING_INVOKE_ONLY)
            MacroProfileTimer timer(MacroProfilePhase::Setup);
#endif
        if (!stack.pushFrame(base, &definition))
            return failure(&node, "Execution stack frame overflow");
        for (int index = int(node.argumentCount()); index < definition.parameters().size(); ++index) {
            EvaluationResult evaluated = evaluate(definition.parameters()[index].defaultFormula().root());
            if (!evaluated.value)
                return evaluated;
            if (!stack.pushValue(std::move(*evaluated.value)))
                return failure(&node, "Execution stack overflow");
        }
        if constexpr (!WithDefinitions)
            return evaluate(equationRoot(definition, main));
        for (std::size_t index = 0; index < definition.equations().size(); ++index) {
            if (index == main)
                continue;
            std::optional<std::size_t> output;
            if constexpr (WithOutputs)
                output = outputPosition(definition, index);
            if (output) {
                if constexpr (std::is_base_of_v<BoundCallNode, Call>) {
                    const auto target = resolveOutput(node.outputTarget(*output), callerBase);
                    if (!target || !stack.pushSlot(*target))
                        return failure(&node, "Invalid output target or execution stack overflow");
                } else {
                    return failure(&node, "Output arguments require bound evaluation");
                }
            } else if (!pushLocalValue(stack)) {
                return failure(&node, "Execution stack overflow");
            }
        }
        }
        const QVector<std::size_t> &order = evaluationOrder(definition);
        if (order.size() != definition.equations().size())
            return failure(&node, "Macro contains an algebraic dependency cycle");
        EvaluationResult mainResult;
        for (const std::size_t index : order) {
            if (index == main) {
                if constexpr (WithOutputs) {
                    {
#if defined(QDS_PROFILE_MACRO_TIMING) && !defined(QDS_PROFILE_MACRO_TIMING_INVOKE_ONLY)
                        MacroProfileTimer timer(MacroProfilePhase::Main);
#endif
                    mainResult = evaluate(equationRoot(definition, index));
                    }
                    if (!mainResult.value)
                        return std::move(mainResult);
                } else {
                    return evaluate(equationRoot(definition, index));
                }
                continue;
            }
            EvaluationResult evaluated;
            {
#if defined(QDS_PROFILE_MACRO_TIMING) && !defined(QDS_PROFILE_MACRO_TIMING_INVOKE_ONLY)
                MacroProfileTimer timer(MacroProfilePhase::Outputs);
#endif
            evaluated = evaluate(equationRoot(definition, index));
            }
            if (!evaluated.value)
                return evaluated;
            {
#if defined(QDS_PROFILE_MACRO_TIMING) && !defined(QDS_PROFILE_MACRO_TIMING_INVOKE_ONLY)
                MacroProfileTimer timer(MacroProfilePhase::Assignment);
#endif
            if (!assignStackValue(stack, base + entrySlot(definition, index), std::move(evaluated)))
                return failure(&node, "Invalid macro local or output value");
            }
        }
        if constexpr (WithOutputs)
            return std::move(mainResult);
        return failure(&node, "Macro main equation was not evaluated");
    }

    template <typename Call, typename Definition>
    EvaluationResult invokeMacro(const Call &node, const Definition &definition)
    {
        if constexpr (std::is_base_of_v<BoundCallNode, Call>) {
            if (node.boundOutputCount() != 0 || outputCount(definition) != 0)
                return invokeMacroImpl<true, true>(node, definition);
        }
        if (definition.equations().size() == 1)
            return invokeMacroImpl<false, false>(node, definition);
        return invokeMacroImpl<false, true>(node, definition);
    }

    template <typename Call, typename Reader>
    EvaluationResult lookup(const Call &node, Reader evaluateOne)
    {
        EvaluationResult input = evaluate(node.argument(0));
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

    EvaluationResult mappedResult(const FormulaNode &node, double value)
    {
        return success(value);
    }

    EvaluationResult mappedResult(const FormulaNode &node, const std::optional<double> &value)
    {
        return value ? success(*value) : failure(&node, "Invalid random distribution parameters");
    }

    template <typename Call, typename Operation>
    EvaluationResult mappedFunction(const Call &node, FunctionId id, Operation operation)
    {
        ExecutionStack &stack = m_context.executionStack;
        const ExecutionStackGuard guard(stack);
        const std::size_t base = stack.mark().values;
        QVector<QString> dimensions;
        for (int position = 0; position < node.argumentCount(); ++position) {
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
        std::array<double, ExecutionStack::maximumTimeFunctionArguments> values {};
        if (dimensions.isEmpty()) {
            for (int position = 0; position < node.argumentCount(); ++position)
                values[position] = std::get<double>(stack.directValue(base + position));
            return mappedResult(node, operation(values));
        }
        const auto shape = shapeFor(dimensions);
        if (!shape)
            return failure(&node, "Unknown function array dimension");
        QVector<ArrayElementView> arguments;
        arguments.reserve(node.argumentCount());
        for (int position = 0; position < node.argumentCount(); ++position) {
            ArrayElementView view(m_context, stack.directValue(base + position), dimensions, *shape);
            if (!view.valid())
                return failure(&node, "Array dimensions are incompatible");
            arguments.push_back(std::move(view));
        }
        QVector<double> outputValues(elementCount(*shape));
        const auto evaluateItem = [&](std::size_t outputFlat,
            const QVector<std::size_t> *outputCoordinates) -> EvaluationResult {
            for (int position = 0; position < node.argumentCount(); ++position) {
                const auto item = outputCoordinates ? arguments[position].atCoordinates(*outputCoordinates)
                    : arguments[position].at(outputFlat);
                if (!item)
                    return failure(&node, "Invalid function array element");
                values[position] = *item;
            }
            EvaluationResult mapped = mappedResult(node, operation(values));
            if (!mapped.value)
                return mapped;
            outputValues[outputFlat] = std::get<double>(*mapped.value);
            return success(0.0);
        };
        const bool ordered = id == FunctionId::Random || id == FunctionId::Normal
            || id == FunctionId::Lognormal || id == FunctionId::Poisson || id == FunctionId::Exprnd;
        if (ordered) {
            const QVector<std::size_t> mapping = m_context.arrayStorageOrder == ArrayStorage::Order::Canonical
                    && !std::is_sorted(dimensions.begin(), dimensions.end())
                ? ArrayStorage::logicalToPhysicalMapping(dimensions, *shape, m_context.arrayStorageOrder)
                : QVector<std::size_t> {};
            for (std::size_t flat = 0; flat < outputValues.size(); ++flat) {
                const QVector<std::size_t> outputCoordinates = coordinates(flat, *shape);
                const std::size_t outputFlat = mapping.isEmpty() ? flat : mapping[flat];
                EvaluationResult result = evaluateItem(outputFlat, &outputCoordinates);
                if (!result.value)
                    return result;
            }
        } else {
            for (std::size_t flat = 0; flat < outputValues.size(); ++flat) {
                EvaluationResult result = evaluateItem(flat, nullptr);
                if (!result.value)
                    return result;
            }
        }
        return success(ArrayValue {dimensions, *shape, std::move(outputValues)});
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

    EvaluationResult call(const CallNode &node)
    {
        if (node.targetKind() == CallTargetKind::Unresolved) {
            if (const FunctionSignature *signature = findFunctionSignature(node.nameKey())) {
                if (signature->stateKind == FunctionStateKind::None && signature->id != FunctionId::Self
                    && signature->id != FunctionId::Lookup)
                    return builtin(node, *signature);
                return failure(&node, "Function is not supported: " + node.nameKey());
            }
            if (node.outputCount() > 0)
                return failure(&node, "Output arguments require bound evaluation");
            if (m_context.readMacro) {
                const auto macro = m_context.readMacro(node.nameKey(), node.argumentCount(), 1 + int(node.outputCount()));
                if (macro) {
                    if (!macro->definition)
                        return failure(&node, "Invalid macro definition");
                    return invokeMacro(node, *macro->definition);
                }
            }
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
            }
            break;
        case CallTargetKind::Macro: {
            const auto &macro = static_cast<const MacroCallNode &>(node);
            return macro.macro() ? invokeMacro(macro, *macro.macro()) : failure(&node, "Invalid macro definition");
        }
        case CallTargetKind::Lookup: {
            const auto &lookupCall = static_cast<const LookupCallNode &>(node);
            if (!lookupCall.lookup())
                return failure(&node, "Invalid Lookup definition");
            return lookup(lookupCall, [&lookupCall](double value) -> std::optional<double> {
                return lookupCall.lookup()->evaluate(value);
            });
        }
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
        const CachedValuePlan &plan = m_context.cachedValuePlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid SAMPLE IF TRUE array element");
        EvaluationResult condition = evaluate(node.argument(0));
        if (!condition.value)
            return condition;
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
        const CachedValuePlan &plan = m_context.cachedValuePlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid PREVIOUS array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        bool initialize = false;
        for (std::size_t offset = 0; offset < count; ++offset)
            initialize = initialize || !m_context.cachedValueInitialized->at(plan.base + firstFlat + offset);
        if (initialize) {
            EvaluationResult initial = evaluate(node.argument(1));
            if (!initial.value)
                return initial;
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
        const CachedValuePlan &plan = m_context.cachedValuePlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid INITIAL array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        bool initialize = false;
        for (std::size_t offset = 0; offset < count; ++offset)
            initialize = initialize || !m_context.cachedValueInitialized->at(plan.base + firstFlat + offset);

        if (initialize) {
            if (!m_context.initialization)
                return failure(&node, "INITIAL state was not initialized");
            EvaluationResult input = evaluate(node.argument(0));
            if (!input.value)
                return input;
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

    EvaluationResult integratedState(const IntegratedStateNode &node)
    {
        if (!m_context.integratedStatePlans || !m_context.integratedStateValues
            || !m_context.integratedStateInputs || !m_context.integratedStateAverageTimes
            || !m_context.integratedStateInitialized
            || node.state() >= m_context.integratedStatePlans->size())
            return failure(&node, "Invalid integrated state binding");
        const IntegratedStatePlan &plan = m_context.integratedStatePlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid integrated state array element");
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const std::size_t firstFlat = currentElement ? m_context.scope.elementIndex : 0;
        const std::size_t count = currentElement ? 1 : plan.count;
        bool initialize = false;
        for (std::size_t offset = 0; offset < count; ++offset)
            initialize = initialize || !m_context.integratedStateInitialized->at(plan.base + firstFlat + offset);
        if (initialize && !m_context.initialization)
            return failure(&node, "Integrated state was not initialized");

        const IntegratedStateKind kind = node.integratedStateKind();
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

        const auto ratio = [](double numerator, double denominator) {
            return denominator == 0.0 ? 0.0 : numerator / denominator;
        };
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
                    if (!value)
                        return failure(&node, "Invalid integrated state initial value");
                    (*m_context.integratedStateValues)[slot] = *value;
                    (*m_context.integratedStateInitialized)[slot] = true;
                }
                output = m_context.integratedStateValues->at(slot);
            } else {
                const auto inputItem = inputView->at(flat);
                const auto averageItem = averageTimeView->at(flat);
                if (!inputItem || !averageItem)
                    return failure(&node, "Invalid integrated state parameters");
                const double currentInput = *inputItem;
                const double currentAverageTime = *averageItem;
                (*m_context.integratedStateInputs)[slot] = currentInput;
                (*m_context.integratedStateAverageTimes)[slot] = currentAverageTime;
                if (!m_context.integratedStateInitialized->at(slot)) {
                    double value = currentInput;
                    if (kind == IntegratedStateKind::Trend) {
                        const auto initialTrend = parameterView->at(flat);
                        if (!initialTrend)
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
                        if (!horizon)
                            return failure(&node, "Invalid forecast horizon");
                        output = currentInput * (1.0 + ratio(currentInput - average, currentAverageTime * average)
                            * *horizon);
                    }
                } else {
                    output = ratio(currentInput - average, currentAverageTime * std::abs(average));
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

    EvaluationResult delay(const DelayNode &node)
    {
        if (!m_context.delayPlans || !m_context.delayLevels || !m_context.delayInputs || !m_context.delayTimes
            || !m_context.delayCurrentTimes || !m_context.delayOutputs || !m_context.delayOrders
            || !m_context.delayInitialized || !m_context.delayTouched || !m_context.delayOutputValid
            || !m_context.delayPointers || node.state() >= m_context.delayPlans->size())
            return failure(&node, "Invalid delay state binding");
        const DelayPlan &plan = m_context.delayPlans->at(node.state());
        if (m_context.scope.elementIndex >= plan.count)
            return failure(&node, "Invalid delay array element");
        Value *pipelineTarget = nullptr;
        if (node.boundOutputCount() > 0) {
            if (node.nameKey() != "delayp" || node.boundOutputCount() != 1
                || node.outputTarget(0).kind != OutputTargetKind::ModelVariable)
                return failure(&node, "Invalid delay output count");
            pipelineTarget = m_context.writeStateSlot
                ? m_context.writeStateSlot(node.outputTarget(0).state) : nullptr;
            if (!pipelineTarget)
                return failure(&node, "Invalid delay output target");
        }

        EvaluationResult input = evaluate(node.argument(0));
        if (!input.value)
            return input;
        EvaluationResult time = evaluate(node.argument(1));
        if (!time.value)
            return time;
        const bool currentElement = !m_context.scope.indices.isEmpty();
        const auto initialized = [this, &plan](std::size_t index) {
            const int order = std::max(1, m_context.delayOrders->at(plan.base + index));
            const std::size_t slot = plan.base + (order - 1) * plan.count + index;
            return m_context.delayInitialized->at(slot);
        };
        bool initialize = currentElement && !initialized(m_context.scope.elementIndex);
        if (!currentElement) {
            for (std::size_t index = 0; index < plan.count; ++index)
                initialize = initialize || !initialized(index);
        }
        EvaluationResult initial;
        if (node.argumentCount() >= 3 && initialize) {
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

        const auto evaluateOne = [this, &node, &plan](double inputValue, double timeValue,
            double initialValue, double orderValue, double minimumTime) -> std::optional<double> {
            const std::size_t orderSlot = plan.base + m_context.scope.elementIndex;
            if (!std::isfinite(inputValue) || !std::isfinite(timeValue) || !std::isfinite(initialValue))
                return std::nullopt;
            if (plan.kind == DelayKind::Fixed)
                timeValue = std::max(timeValue, m_context.dt);
            if (timeValue <= 0.0)
                return std::nullopt;
            if (plan.initializeOrder && m_context.delayOrders->at(orderSlot) == 0) {
                if (!std::isfinite(orderValue) || orderValue < 1.0 || orderValue > DelayPlan::maximumOrder)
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
            if (plan.discrete && m_context.delayOutputValid->at(slot))
                return m_context.delayOutputs->at(slot);
            const double level = m_context.delayLevels->at(slot);
            double output = level;
            if (plan.kind == DelayKind::Fixed) {
                const int pointer = m_context.delayPointers->at(orderSlot);
                output = m_context.delayLevels->at(plan.base + pointer * plan.count + m_context.scope.elementIndex);
            } else if (plan.kind == DelayKind::Material) {
                output = plan.discrete ? level / m_context.delayTimes->at(plan.base + m_context.scope.elementIndex)
                    : level / timeValue;
                if (plan.pipeline)
                    output *= order;
            }
            if (plan.discrete) {
                (*m_context.delayOutputs)[slot] = output;
                (*m_context.delayOutputValid)[slot] = true;
            }
            return output;
        };
        const auto writePipeline = [&](std::size_t flat) -> std::optional<EvaluationResult> {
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
        };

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
            const auto result = evaluateOne(*inputScalar, *timeScalar, initialScalar, orderScalar, *timeScalar);
            if (!result)
                return failure(&node, "Invalid delay parameters");
            if (const auto issue = writePipeline(m_context.scope.elementIndex))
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
        QVector<double> outputValues(currentElement ? 0 : count);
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
            const auto result = evaluateOne(*inputItem, *timeItem, *initialItem, *orderItem, minimumTime);
            if (!result) {
                m_context.scope.elementIndex = previousElement;
                return failure(&node, "Invalid delay parameters");
            }
            if (const auto issue = writePipeline(flat)) {
                m_context.scope.elementIndex = previousElement;
                return *issue;
            }
            if (currentElement) {
                m_context.scope.elementIndex = previousElement;
                return success(*result);
            }
            outputValues[offset] = *result;
        }
        m_context.scope.elementIndex = previousElement;
        return success(ArrayValue {dimensions, shape, std::move(outputValues)});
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
        if (id == FunctionId::Step) {
            return mappedFunction(node, id, [this](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values) {
                return m_context.inputTime + m_context.inputDt / 2.0 > values[1] ? values[0] : 0.0;
            });
        }
        if (id == FunctionId::Pulse) {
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
        if (id == FunctionId::Random) {
            return mappedFunction(node, id, [this, &node, id](const std::array<double, ExecutionStack::maximumTimeFunctionArguments> &values)
                -> std::optional<double> {
                if (!std::isfinite(values[0]) || !std::isfinite(values[1]) || values[0] >= values[1])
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
                    const double value = values[0] + (values[1] - values[0]) * unit;
                    if (value > values[0] && value < values[1])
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
        const bool arrayReduction = id == FunctionId::Sum || id == FunctionId::Mean || id == FunctionId::Stddev
            || id == FunctionId::Size;

        QVector<Value> arguments;
        arguments.reserve(node.argumentCount());
        for (std::size_t position = 0; position < node.argumentCount(); ++position) {
            EvaluationResult value = evaluate(node.argument(position));
            if (!value.value)
                return value;
            arguments.push_back(std::move(*value.value));
        }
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
        return elementwise(arguments[0], node, [id, first](double value) {
            switch (id) {
            case FunctionId::Abs: return std::abs(value);
            case FunctionId::Arccos: return std::acos(value);
            case FunctionId::Arcsin: return std::asin(value);
            case FunctionId::Arctan: return std::atan(value);
            case FunctionId::Cos: return std::cos(value);
            case FunctionId::Exp: return std::exp(value);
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

EvaluationResult evaluateFormula(const FormulaNode *node, const EvaluationContext &context)
{
    return Evaluator(context).evaluate(node);
}

} // namespace qds::core
