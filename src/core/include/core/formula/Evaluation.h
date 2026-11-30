#pragma once

#include <core/ArrayStorage.h>
#include <core/Dimension.h>
#include <core/Element.h>
#include <core/formula/Formula.h>

#include <array>
#include <cassert>
#include <functional>
#include <memory>
#include <new>
#include <optional>
#include <QString>
#include <variant>
#include <QVector>
#include <QHash>
#include <random>
#include <utility>

namespace qds::core {

struct MacroDefinition;
class CompiledMacroDefinition;

struct ArrayData {
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
    QVector<double> values;
};

class ArrayValue
{
public:
    ArrayValue() : ArrayValue({}, {}, {}) {}
    ArrayValue(QVector<QString> dimensions, QVector<std::size_t> shape, QVector<double> values);

    const QVector<QString> &dimensions() const { return m_data->dimensions; }
    const QVector<std::size_t> &shape() const { return m_data->shape; }
    const QVector<double> &values() const { return m_data->values; }
    QVector<double> &values();

    bool operator==(const ArrayValue &other) const;

private:
    std::shared_ptr<ArrayData> m_data;
};

using Value = std::variant<double, ArrayValue>;
using VariableReader = std::function<std::optional<Value>(const QString &nameKey)>;
using StateReader = std::function<std::optional<Value>(StateSlot slot)>;
using StateSlotWriter = std::function<Value *(StateSlot slot)>;
using LookupReader = std::function<std::optional<double>(const QString &nameKey, double input)>;
using DimensionReader = std::function<const Dimension *(const QString &)>;

struct MacroEvaluation {
    const MacroDefinition *definition = nullptr;
};
using MacroReader = std::function<std::optional<MacroEvaluation>(const QString &, int, int)>;

class ValueArena
{
public:
    static constexpr std::size_t defaultLocalValueCapacity = 100000;

    explicit ValueArena(std::size_t localValueCapacity = defaultLocalValueCapacity);
    ~ValueArena();
    ValueArena(const ValueArena &) = delete;
    ValueArena &operator=(const ValueArena &) = delete;
    ValueArena(ValueArena &&other) noexcept;
    ValueArena &operator=(ValueArena &&other) noexcept;

    bool setLocalValueCapacity(std::size_t capacity);
    bool configureGlobals(StateSlot variableCount, StateSlot regionCount);
    StateSlot globalBase(StateSlot region) const { return region * m_globalCount; }
    StateSlot globalCount() const { return m_globalCount; }
    std::size_t mark() const { return m_valueSP; }
    std::optional<ValueSlot> pushValue(Value value);
    void restore(std::size_t mark);
    void copyGlobals(StateSlot sourceBase, StateSlot targetBase);
    Value &value(ValueSlot slot) { return m_values[slot]; }
    const Value &value(ValueSlot slot) const { return m_values[slot]; }

private:
    bool allocate();

    Value *m_values = nullptr;
    StateSlot m_globalCount = 0;
    StateSlot m_globalValueCount = 0;
    std::size_t m_localCapacity;
    std::size_t m_valueSP = 0;
};

using StackEntry = std::variant<Value, ValueSlot>;

class ExecutionStack
{
public:
    static constexpr int maximumFrameDepth = 64;
    static constexpr std::size_t defaultEntryCapacity = 100000;
    static constexpr std::size_t maximumTimeFunctionArguments = 4;

    struct Mark {
        std::size_t values = 0;
        std::size_t arenaValues = 0;
        std::size_t frames = 0;
    };
    struct Frame {
        std::size_t base = 0;
        const MacroDefinition *source = nullptr;
        const CompiledMacroDefinition *compiled = nullptr;
    };

    explicit ExecutionStack(ValueArena &arena);
    ~ExecutionStack();
    ExecutionStack(const ExecutionStack &) = delete;
    ExecutionStack &operator=(const ExecutionStack &) = delete;
    ExecutionStack(ExecutionStack &&other) noexcept;
    ExecutionStack &operator=(ExecutionStack &&other) noexcept;

    Mark mark() const { return {m_valueCount, m_arena->mark(), m_frameCount}; }
    void restore(const Mark &mark);
    bool pushValue(Value value);
    bool pushSlot(ValueSlot slot);
    Value &value(std::size_t index);
    const Value &value(std::size_t index) const;
    bool pushFrame(std::size_t base, const MacroDefinition *source);
    bool pushFrame(std::size_t base, const CompiledMacroDefinition *compiled);
    std::size_t frameCount() const { return m_frameCount; }
    const Frame &currentFrame() const { return m_frames[m_frameCount - 1]; }
    void bindArena(ValueArena &arena) { m_arena = &arena; }

private:
    ValueArena *m_arena;
    StackEntry *m_values = nullptr;
    std::size_t m_valueCount = 0;
    std::array<Frame, maximumFrameDepth> m_frames {};
    std::size_t m_frameCount = 0;
};

struct OutputReference {
    Value *target = nullptr;
    std::size_t element = 0;
    bool hasElement = false;
};

class OutputReferenceStack
{
public:
    static constexpr std::size_t bytesPerMebibyte = 1024 * 1024;
    static constexpr std::size_t storageBytes = bytesPerMebibyte;
    static constexpr std::size_t capacity = storageBytes / sizeof(OutputReference);

    struct Mark {
        std::size_t values = 0;
        std::size_t frameBase = 0;
        std::size_t previousFrameBase = 0;
    };

    OutputReferenceStack() = default;
    ~OutputReferenceStack();
    OutputReferenceStack(const OutputReferenceStack &) = delete;
    OutputReferenceStack &operator=(const OutputReferenceStack &) = delete;
    OutputReferenceStack(OutputReferenceStack &&other) noexcept;
    OutputReferenceStack &operator=(OutputReferenceStack &&other) noexcept;

    Mark mark() const { return {m_count, m_frameBase, m_previousFrameBase}; }
    void restore(Mark mark);
    void pushFrame() {
        m_previousFrameBase = m_frameBase;
        m_frameBase = m_count;
    }
    bool push(OutputReference value);
    const OutputReference &reference(std::size_t index) const { return m_values[index]; }
    const OutputReference &output(std::size_t position) const { return m_values[m_frameBase + position]; }
    const OutputReference &outerOutput(std::size_t position) const { return m_values[m_previousFrameBase + position]; }
    std::size_t count() const { return m_count; }

private:
    OutputReference *m_values = nullptr;
    std::size_t m_count = 0;
    std::size_t m_frameBase = 0;
    std::size_t m_previousFrameBase = 0;
};

class RandomStreamState
{
public:
    static constexpr quint32 defaultNoiseSeed = 4487556;

    void setDefaultSeed(quint32 seed);
    quint32 defaultSeed() const { return m_defaultSeed; }
    std::mt19937 &stream(quint32 id);
    std::size_t streamCount() const { return m_streams.size(); }

private:
    quint32 m_defaultSeed = defaultNoiseSeed;
    QHash<quint32, std::mt19937> m_streams;
};

enum class DelayKind {
    Fixed,
    Material,
    Information
};

struct CachedValuePlan {
    std::size_t count = 1;
    std::size_t base = 0;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

class IntegratedStateNode;

struct IntegratedStatePlan {
    EntityId owner = 0;
    const IntegratedStateNode *call = nullptr;
    StateSlot ownerSlot = 0;
    std::size_t count = 1;
    std::size_t base = 0;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

struct DelayPlan {
    static constexpr int maximumOrder = 64;

    DelayKind kind = DelayKind::Material;
    std::size_t count = 1;
    std::size_t base = 0;
    int order = 1;
    bool initializeOrder = false;
    bool discrete = false;
    bool pipeline = false;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

struct EvaluationScope {
    QVector<QString> dimensions;
    QVector<std::size_t> indices;
    QString self;
    std::size_t elementIndex = 0;
};

struct EvaluationContext {
    EvaluationContext();
    ~EvaluationContext() = default;
    EvaluationContext(const EvaluationContext &) = delete;
    EvaluationContext &operator=(const EvaluationContext &) = delete;
    EvaluationContext(EvaluationContext &&other) noexcept;
    EvaluationContext &operator=(EvaluationContext &&other) noexcept;

    EvaluationContext derive() const;

    double time = 0.0;
    double dt = 1.0;
    double inputTime = 0.0;
    double inputDt = 1.0;
    double startTime = 0.0;
    double stopTime = 0.0;
    ArrayStorage::Order arrayStorageOrder = ArrayStorage::Order::Logical;
    bool initialization = false;
    VariableReader readVariable;
    StateReader readState;
    StateSlotWriter writeStateSlot;
    LookupReader readLookup;
    DimensionReader readDimension;
    MacroReader readMacro;
    mutable ValueArena valueArena;
    mutable ExecutionStack executionStack;
    mutable OutputReferenceStack outputReferences;
    mutable RandomStreamState randomStreams;
    const QVector<DelayPlan> *delayPlans = nullptr;
    QVector<double> *delayLevels = nullptr;
    QVector<double> *delayInputs = nullptr;
    QVector<double> *delayTimes = nullptr;
    QVector<double> *delayCurrentTimes = nullptr;
    QVector<double> *delayOutputs = nullptr;
    QVector<int> *delayOrders = nullptr;
    QVector<int> *delayPointers = nullptr;
    QVector<bool> *delayInitialized = nullptr;
    QVector<bool> *delayTouched = nullptr;
    QVector<bool> *delayOutputValid = nullptr;
    const QVector<CachedValuePlan> *cachedValuePlans = nullptr;
    QVector<double> *cachedValues = nullptr;
    QVector<bool> *cachedValueInitialized = nullptr;
    const QVector<IntegratedStatePlan> *integratedStatePlans = nullptr;
    QVector<double> *integratedStateValues = nullptr;
    QVector<double> *integratedStateInputs = nullptr;
    QVector<double> *integratedStateAverageTimes = nullptr;
    QVector<bool> *integratedStateInitialized = nullptr;
    mutable EvaluationScope scope;
};

struct EvaluationResult {
    std::optional<Value> value;
    QString error;
    SourceSpan errorSpan;
};

EvaluationResult evaluateFormula(const FormulaNode *node, const EvaluationContext &context);

} // namespace qds::core
