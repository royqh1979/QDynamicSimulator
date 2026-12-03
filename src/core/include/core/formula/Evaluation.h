#pragma once

#include <core/ArrayStorage.h>
#include <core/Data.h>
#include <core/Dimension.h>
#include <core/Element.h>
#include <core/Value.h>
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

using VariableReader = std::function<std::optional<Value>(const QString &nameKey)>;
using StateReader = std::function<std::optional<Value>(StateSlot slot)>;
using DataReader = std::function<std::optional<Value>(std::size_t index, double time)>;
using StateSlotWriter = std::function<Value *(StateSlot slot)>;
using LookupReader = std::function<std::optional<double>(const QString &nameKey, double input)>;
using DimensionReader = std::function<const Dimension *(const QString &)>;

class ValueArena
{
public:
    ValueArena() = default;
    ~ValueArena();
    ValueArena(const ValueArena &) = delete;
    ValueArena &operator=(const ValueArena &) = delete;
    ValueArena(ValueArena &&other) noexcept;
    ValueArena &operator=(ValueArena &&other) noexcept;

    bool configureGlobals(StateSlot variableCount, StateSlot regionCount);
    StateSlot globalBase(StateSlot region) const { return region * m_globalCount; }
    StateSlot globalCount() const { return m_globalCount; }
    void copyGlobals(StateSlot sourceBase, StateSlot targetBase);
    Value &value(StateSlot slot) { return m_values[slot]; }
    const Value &value(StateSlot slot) const { return m_values[slot]; }

private:
    bool allocate();

    Value *m_values = nullptr;
    StateSlot m_globalCount = 0;
    StateSlot m_globalValueCount = 0;
};

class ExecutionStack
{
public:
    static constexpr std::size_t defaultEntryCapacity = 100000;
    static constexpr std::size_t maximumTimeFunctionArguments = 4;

    struct Mark {
        std::size_t values = 0;
    };

    ExecutionStack() = default;
    ~ExecutionStack();
    ExecutionStack(const ExecutionStack &) = delete;
    ExecutionStack &operator=(const ExecutionStack &) = delete;
    ExecutionStack(ExecutionStack &&other) noexcept;
    ExecutionStack &operator=(ExecutionStack &&other) noexcept;

    Mark mark() const { return {m_valueCount}; }
    void restore(Mark mark);
    bool pushValue(Value value);
    Value &directValue(std::size_t index);
    const Value &directValue(std::size_t index) const;

private:
    Value *m_values = nullptr;
    std::size_t m_valueCount = 0;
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
    bool shapeLocked = false;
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
    bool shapeLocked = false;
};

class DepreciationNode;

struct DepreciationPlan {
    EntityId owner = 0;
    const DepreciationNode *call = nullptr;
    StateSlot ownerSlot = 0;
    std::size_t count = 1;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

struct DepreciationElementState {
    QVector<double> schedule;
    QVector<double> weights;
    QVector<double> assets;
    double fiscalPeriod = 0.0;
    double nextBoundary = 0.0;
    double currentInvestment = 0.0;
    double input = 0.0;
    double assetRate = 0.0;
    bool initialized = false;
};

struct DepreciationState {
    QVector<DepreciationElementState> elements;
};

class IrrNode;

struct IrrPlan {
    EntityId owner = 0;
    const IrrNode *call = nullptr;
    StateSlot ownerSlot = 0;
    std::size_t count = 1;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

struct IrrElementState {
    QVector<double> fiscalCash;
    double fiscalPeriod = 0.0;
    double initialAmount = 0.0;
    double initialTime = 0.0;
    double anchorTime = 0.0;
    double nextBoundary = 0.0;
    double currentCash = 0.0;
    double input = 0.0;
    double output = 0.0;
    bool initialized = false;
    bool outputValid = false;
};

struct IrrState {
    QVector<IrrElementState> elements;
};

class ArrayShiftNode;

struct ArrayShiftPlan {
    EntityId owner = 0;
    EntityId target = 0;
    const ArrayShiftNode *call = nullptr;
    StateSlot ownerSlot = 0;
    StateSlot targetSlot = 0;
    bool targetIntegrated = false;
    std::size_t count = 1;
    std::size_t base = 0;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
    QVector<QString> targetDimensions;
    QVector<std::size_t> targetShape;
};

class DelayNode;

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
    bool shapeLocked = false;
    Value timeArgument = 0.0;
    bool timeArgumentValid = false;
    EntityId owner = 0;
    StateSlot ownerSlot = 0;
    const DelayNode *call = nullptr;
};

class ConveyorStateNode;
class LookupDefinition;
class QueueStateNode;

struct ConveyorStatePlan {
    static constexpr int maximumOrder = 64;

    EntityId owner = 0;
    const ConveyorStateNode *call = nullptr;
    StateSlot ownerSlot = 0;
    const LookupDefinition *profile = nullptr;
    std::size_t count = 1;
    std::size_t base = 0;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
    Value timeArgument = 0.0;
    bool timeArgumentValid = false;
};

class LookupDefinition;
class QueueStateNode;

struct QueueStatePlan {
    static constexpr std::size_t maximumAgeBins = 100000;

    EntityId owner = 0;
    const QueueStateNode *call = nullptr;
    StateSlot ownerSlot = 0;
    const LookupDefinition *profile = nullptr;
    std::size_t count = 1;
    std::size_t base = 0;
    QVector<QString> dimensions;
    QVector<std::size_t> shape;
};

struct DelayBatchState {
    double backlog = 0.0;
    double activeAmount = 0.0;
    double completionTime = 0.0;
    double outputAmount = 0.0;
};

void processDelayBatchBoundary(DelayBatchState &state, double time, double size, double duration);

struct DataPlan {
    EntityId owner = 0;
    StateSlot ownerSlot = 0;
    DataSeries series;
    DataInterpolationMode interpolationMode = DataInterpolationMode::Interpolate;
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
    bool initialization = false;
    bool delaySampling = false;
    bool discreteBoundary = false;
    bool simultaneousIteration = false;
    bool findZeroIteration = false;
    bool depreciationSampling = false;
    bool irrSampling = false;
    int simultaneousGroup = -1;
    const std::function<bool()> *cancelled = nullptr;
    int combinedDelayState = -1;
    VariableReader readVariable;
    StateReader readState;
    DataReader readData;
    StateSlotWriter writeStateSlot;
    LookupReader readLookup;
    DimensionReader readDimension;
    mutable ValueArena valueArena;
    mutable ExecutionStack executionStack;
    StateSlot stateBase = 0;
    mutable RandomStreamState randomStreams;
    const QVector<DataPlan> *dataPlans = nullptr;
    QVector<DelayPlan> *delayPlans = nullptr;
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
    QVector<CachedValuePlan> *cachedValuePlans = nullptr;
    QVector<double> *cachedValues = nullptr;
    QVector<bool> *cachedValueInitialized = nullptr;
    QVector<IntegratedStatePlan> *integratedStatePlans = nullptr;
    QVector<DepreciationPlan> *depreciationPlans = nullptr;
    QVector<DepreciationState> *depreciationStates = nullptr;
    QVector<IrrPlan> *irrPlans = nullptr;
    QVector<IrrState> *irrStates = nullptr;
    QVector<ArrayShiftPlan> *arrayShiftPlans = nullptr;
    QVector<double> *arrayShiftOutputs = nullptr;
    QVector<double> *integratedStateValues = nullptr;
    QVector<double> *integratedStateInputs = nullptr;
    QVector<double> *integratedStateAverageTimes = nullptr;
    QVector<double> *integratedStateDiscountFactors = nullptr;
    QVector<bool> *integratedStateInitialized = nullptr;
    QVector<ConveyorStatePlan> *conveyorPlans = nullptr;
    QVector<double> *conveyorLevels = nullptr;
    QVector<double> *conveyorInputs = nullptr;
    QVector<double> *conveyorTimes = nullptr;
    QVector<double> *conveyorLeaks = nullptr;
    QVector<int> *conveyorOrders = nullptr;
    QVector<bool> *conveyorInitialized = nullptr;
    QVector<bool> *conveyorTouched = nullptr;
    QVector<QueueStatePlan> *queuePlans = nullptr;
    QVector<QVector<double>> *queueContents = nullptr;
    QVector<double> *queueTotals = nullptr;
    QVector<DelayBatchState> *delayBatchStates = nullptr;
    QVector<bool> *queueInitialized = nullptr;
    mutable EvaluationScope scope;
};

struct EvaluationResult {
    std::optional<Value> value;
    QString error;
    SourceSpan errorSpan;
};

struct ArraySelectionItem {
    std::size_t begin = 0;
    std::size_t end = 0;
    bool preserve = false;
};

struct ArraySelectionResult {
    QVector<ArraySelectionItem> selections;
    bool valid = true;
    QString error;
    SourceSpan errorSpan;
};

ArraySelectionResult resolveArraySelection(const FormulaNode *target, const ArrayValue &input,
    const EvaluationContext &context, bool fullLastDimension = false);

bool ensureCachedValueShape(CachedValuePlan &plan, const Value &value, QVector<CachedValuePlan> &plans,
    QVector<double> &values, QVector<bool> &initialized);
EvaluationResult evaluateFormula(const FormulaNode *node, const EvaluationContext &context);

} // namespace qds::core
