#pragma once

#include <core/SimulationSettings.h>
#include <core/Lookup.h>
#include <core/Macro.h>
#include <core/MacroExpansion.h>
#include <core/Validation.h>
#include <core/formula/Binding.h>
#include <core/formula/Evaluation.h>

#include <QHash>
#include <QSet>
#include <QVector>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>

namespace qds::core {

class Document;
struct SimulationCompileResult;

using RunId = quint64;
using SimulationLiteralValues = QHash<EntityId, double>;

class RunVariableInfo
{
public:
    RunVariableInfo(EntityId id, QString displayName, QString nameKey, QString unit, ElementKind kind, bool literal);

    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }
    const QString &unit() const { return m_unit; }
    ElementKind kind() const { return m_kind; }
    bool isLiteral() const { return m_literal; }

private:
    friend class SimulationRun;

    EntityId id() const { return m_id; }

    EntityId m_id;
    QString m_displayName;
    QString m_nameKey;
    QString m_unit;
    ElementKind m_kind;
    bool m_literal;
};

struct SimulationRunMetadata {
    RunId id = 0;
    QString name;
    quint64 modelRevision = 0;
    QVector<RunVariableInfo> variables;
    QHash<EntityId, QVector<EntityId>> causes;
};

class ArrayLayout
{
public:
    const QVector<QString> &dimensions() const { return m_dimensions; }
    const QVector<std::size_t> &shape() const { return m_shape; }
    std::size_t count() const { return m_count; }
    std::size_t flatIndex(std::size_t logicalFlat) const { return logicalFlat; }
    std::optional<std::size_t> flatIndex(const QVector<std::size_t> &indices) const;

private:
    friend SimulationCompileResult compileSimulation(const Document &document, quint64 compilationRevision,
        const QHash<EntityId, DataSeries> *externalSeries);
    ArrayLayout(QVector<QString> dimensions, QVector<std::size_t> shape);

    QVector<QString> m_dimensions;
    QVector<std::size_t> m_shape;
    QVector<std::size_t> m_strides;
    std::size_t m_count;
};

struct FlowRatePlan {
    StateSlot flow = 0;
    bool subtract = false;
    bool compatible = true;
    QVector<std::size_t> valueMapping;
};

struct StockFlows {
    EntityId stock = 0;
    StateSlot stockSlot = 0;
    QVector<FlowRatePlan> flows;
};

enum class SimulationTaskKind {
    EvaluateVariable,
    SampleDelayInput,
    EvaluateAndSampleDelay,
    SampleConveyorInput,
    SolveSimultaneous,
    SolveFindZero
};

struct SimulationTask {
    SimulationTaskKind kind = SimulationTaskKind::EvaluateVariable;
    StateSlot variable = 0;
    std::size_t delay = 0;
    std::size_t group = 0;
};

struct SimultaneousGroupPlan {
    static constexpr double absoluteTolerance = 1e-10;
    static constexpr double relativeTolerance = 1e-9;
    static constexpr int maximumIterations = 1000;

    QVector<SimulationTask> initializationTasks;
    QVector<SimulationTask> evaluationTasks;
    QVector<StateSlot> drivers;
    QVector<StateSlot> observed;
    EntityId owner = 0;
};

struct FindZeroGroupPlan {
    QVector<SimulationTask> initializationTasks;
    QVector<SimulationTask> evaluationTasks;
    QVector<StateSlot> members;
    StateSlot ownerSlot = 0;
    StateSlot residualSlot = 0;
    EntityId owner = 0;
};

class SimulationPlan
{
public:
    SimulationPlan(SimulationPlan &&) noexcept = default;
    SimulationPlan &operator=(SimulationPlan &&) noexcept = default;
    SimulationPlan(const SimulationPlan &) = delete;
    SimulationPlan &operator=(const SimulationPlan &) = delete;

    const SimulationSettings &settings() const { return m_settings; }
    const QVector<EntityId> &outputOrder() const { return m_outputOrder; }
    const ExpandedModel &model() const { return m_model; }
    quint64 compilationRevision() const { return m_compilationRevision; }
    bool isLiteralVariable(EntityId id) const { return m_literalVariables.contains(id); }
    bool isScalarLiteralVariable(EntityId id) const { return m_scalarLiteralVariables.contains(id); }
    bool requiresSplitScheduling() const { return m_requiresSplitScheduling; }
    const QVector<SimulationTask> &evaluationTasks() const { return m_evaluationTasks; }
    QVector<EntityId> references(EntityId dependent) const;

private:
    friend SimulationCompileResult compileSimulation(const Document &document, quint64 compilationRevision,
        const QHash<EntityId, DataSeries> *externalSeries);
    friend class SimulationBinder;
    friend class SimulationScheduler;
    friend class SimulationRunner;
    SimulationPlan() = default;

    ExpandedModel m_model;
    SimulationSettings m_settings;
    quint64 m_compilationRevision = 0;
    quint32 m_noiseSeed = RandomStreamState::defaultNoiseSeed;
    QVector<StateSlot> m_initializationOrder;
    QVector<SimulationTask> m_initializationTasks;
    QVector<StateSlot> m_evaluationOrder;
    QVector<SimulationTask> m_evaluationTasks;
    QVector<EntityId> m_outputOrder;
    QVector<EntityId> m_outputOnly;
    QSet<EntityId> m_assignmentTargets;
    QSet<EntityId> m_literalVariables;
    QSet<EntityId> m_scalarLiteralVariables;
    QHash<EntityId, StateSlot> m_stateSlots;
    bool m_requiresSplitScheduling = false;
    QHash<EntityId, QSet<EntityId>> m_references;
    QHash<EntityId, QSet<EntityId>> m_sourceReferences;
    QVector<StockFlows> m_stockFlows;
    QHash<EntityId, ArrayLayout> m_arrayLayouts;
    QVector<DataPlan> m_data;
    QVector<DelayPlan> m_delays;
    std::size_t m_delaySlots = 0;
    QVector<CachedValuePlan> m_cachedValues;
    std::size_t m_cachedValueSlots = 0;
    QVector<IntegratedStatePlan> m_integratedStates;
    QVector<DepreciationPlan> m_depreciations;
    QVector<IrrPlan> m_irrs;
    std::size_t m_integratedStateSlots = 0;
    QVector<ArrayShiftPlan> m_arrayShifts;
    std::size_t m_arrayShiftSlots = 0;
    QVector<ConveyorStatePlan> m_conveyors;
    std::size_t m_conveyorSlots = 0;
    QVector<QueueStatePlan> m_queues;
    std::size_t m_queueSlots = 0;
    QVector<SimultaneousGroupPlan> m_simultaneousGroups;
    QVector<FindZeroGroupPlan> m_findZeroGroups;
    std::unordered_map<EntityId, CompiledElementFormula> m_formulas;
};

struct SimulationCompileResult {
    std::optional<SimulationPlan> plan;
    QVector<ModelIssue> issues;
    bool cancelled = false;
};

SimulationCompileResult compileSimulation(const Document &document, quint64 compilationRevision = 0,
    const QHash<EntityId, DataSeries> *externalSeries = nullptr);

enum class SimulationRunStatus {
    Completed,
    Cancelled,
    Failed
};

class SimulationRun
{
public:
    RunId id() const { return m_id; }
    const QString &name() const { return m_name; }
    quint64 modelRevision() const { return m_modelRevision; }
    const QVector<RunVariableInfo> &variables() const { return m_variables; }
    QVector<QString> causes(const QString &nameKey) const;
    SimulationRun withMetadata(SimulationRunMetadata metadata) const;

    SimulationRunStatus status() const { return m_status; }
    const SimulationSettings &settings() const { return m_settings; }
    const QVector<double> &times() const { return m_times; }
    const QVector<ModelIssue> &issues() const { return m_issues; }
    std::optional<double> endTime() const { return m_endTime; }
    QVector<double> series(const QString &nameKey) const;
    QVector<ArrayValue> arraySeries(const QString &nameKey) const;
    std::optional<double> scalarLiteralValue(const QString &nameKey) const;

private:
    friend class SimulationRunner;
    SimulationRun() = default;

    const RunVariableInfo *variable(const QString &nameKey) const;
    const RunVariableInfo *variable(EntityId id) const;
    QVector<double> series(EntityId id) const;
    QVector<ArrayValue> arraySeries(EntityId id) const;
    QVector<EntityId> causes(EntityId dependent) const { return m_causes.value(dependent); }

    RunId m_id = 0;
    QString m_name;
    quint64 m_modelRevision = 0;
    QVector<RunVariableInfo> m_variables;
    QHash<EntityId, QVector<EntityId>> m_causes;
    SimulationRunStatus m_status = SimulationRunStatus::Failed;
    SimulationSettings m_settings;
    QVector<double> m_times;
    struct VariableHistory {
        QVector<double> scalar;
        QVector<ArrayValue> array;
    };

    QHash<EntityId, StateSlot> m_stateSlots;
    QVector<VariableHistory> m_histories;
    QVector<ModelIssue> m_issues;
    std::optional<double> m_endTime;
    QHash<QString, double> m_scalarLiteralValues;
};

#ifdef QDS_PROFILE_SIMULATION_TIMING
enum class SimulationProfilePhase {
    Run,
    Setup,
    Initialization,
    Evaluation,
    Rates,
    History,
    Advance,
    Count
};

void resetSimulationProfileTimes();
QVector<quint64> simulationProfileTimes();
#endif

class SimulationRunner
{
public:
    using Cancellation = std::function<bool()>;

    explicit SimulationRunner(const SimulationPlan &plan);
    SimulationRunner(const SimulationPlan &plan, SimulationLiteralValues literalValues);
    SimulationRun run(const Cancellation &cancelled = {});

private:
    SimulationRun stopWithIssue(SimulationRun run, SimulationRunStatus status, EntityId id,
        QString message, QString code, SourceSpan span, double currentTime) const;
    SimulationRun failEvaluation(SimulationRun run, const ModelIssue &issue, double evaluationTime) const;

    const SimulationPlan &m_plan;
    SimulationLiteralValues m_literalValues;
};

} // namespace qds::core
