#pragma once

#include <core/Element.h>
#include <core/formula/Formula.h>
#include <core/formula/Function.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <QString>
#include <QVector>
#include <utility>
#include <vector>

namespace qds::core {

class LookupDefinition;

class BoundReferenceNode final : public ReferenceNode
{
public:
    BoundReferenceNode(ReferenceTargetKind targetKind, QString nameKey, StateSlot stateSlot, std::size_t element,
        SourceSpan span, EntityId entityId = 0)
        : ReferenceNode(targetKind, std::move(nameKey), span)
        , m_stateSlot(stateSlot)
        , m_element(element)
        , m_entityId(entityId)
    {
    }

    StateSlot stateSlot() const { return m_stateSlot; }
    std::size_t element() const { return m_element; }
    EntityId entityId() const { return m_entityId; }

private:
    StateSlot m_stateSlot;
    std::size_t m_element;
    EntityId m_entityId;
};

struct BoundOutputTarget {
    StateSlot state = 0;
};

class BoundCallNode : public CallNode
{
public:
    FunctionStateKind stateKind() const { return m_stateKind; }
    std::size_t boundOutputCount() const { return m_outputTargets.size(); }
    const BoundOutputTarget &outputTarget(std::size_t position) const { return m_outputTargets[position]; }

protected:
    BoundCallNode(CallTargetKind targetKind, FunctionStateKind stateKind, QString nameKey,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span,
        QVector<BoundOutputTarget> outputTargets = {})
        : CallNode(targetKind, std::move(nameKey), std::move(arguments), {}, span)
        , m_stateKind(stateKind)
        , m_outputTargets(std::move(outputTargets))
    {
    }

private:
    FunctionStateKind m_stateKind;
    QVector<BoundOutputTarget> m_outputTargets;
};

class BuiltinCallNode final : public BoundCallNode
{
public:
    BuiltinCallNode(QString nameKey, FunctionSignature signature,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, signature.stateKind, std::move(nameKey), std::move(arguments), span)
        , m_signature(signature)
    {
    }

    const FunctionSignature &signature() const { return m_signature; }

private:
    FunctionSignature m_signature;
};

class DataQueryNode final : public BoundCallNode
{
public:
    DataQueryNode(QString nameKey, FunctionId operation, std::optional<std::size_t> dataIndex, EntityId data,
        QVector<QString> dataDimensions, QVector<std::size_t> dataShape,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::DataQuery, FunctionStateKind::None, std::move(nameKey), std::move(arguments), span)
        , m_operation(operation)
        , m_dataIndex(dataIndex)
        , m_data(data)
        , m_dataDimensions(std::move(dataDimensions))
        , m_dataShape(std::move(dataShape))
    {
    }

    FunctionId operation() const { return m_operation; }
    std::optional<std::size_t> dataIndex() const { return m_dataIndex; }
    EntityId data() const { return m_data; }
    const QVector<QString> &dataDimensions() const { return m_dataDimensions; }
    const QVector<std::size_t> &dataShape() const { return m_dataShape; }

private:
    FunctionId m_operation = FunctionId::Unknown;
    std::optional<std::size_t> m_dataIndex;
    EntityId m_data = 0;
    QVector<QString> m_dataDimensions;
    QVector<std::size_t> m_dataShape;
};

class LookupCallNode final : public BoundCallNode
{
public:
    LookupCallNode(QString nameKey, const LookupDefinition *lookup,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span,
        FunctionId operation = FunctionId::Lookup)
        : BoundCallNode(CallTargetKind::Lookup, FunctionStateKind::None, std::move(nameKey), std::move(arguments), span)
        , m_lookup(lookup)
        , m_operation(operation)
    {
    }

    const LookupDefinition *lookup() const { return m_lookup; }
    FunctionId operation() const { return m_operation; }

private:
    const LookupDefinition *m_lookup;
    FunctionId m_operation = FunctionId::Lookup;
};

class DelayNode final : public BoundCallNode
{
public:
    DelayNode(QString nameKey, std::size_t state,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span,
        QVector<BoundOutputTarget> outputTargets = {})
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::Delay, std::move(nameKey), std::move(arguments), span,
            std::move(outputTargets))
        , m_state(state)
    {
    }

    std::size_t state() const { return m_state; }

private:
    std::size_t m_state;
};

enum class CachedValueKind {
    Initial,
    Reinitial,
    SampleIfTrue,
    Previous
};

class CachedValueNode final : public BoundCallNode
{
public:
    CachedValueNode(QString nameKey, CachedValueKind kind, std::size_t state,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::CachedValue, std::move(nameKey),
            std::move(arguments), span)
        , m_kind(kind)
        , m_state(state)
    {
    }

    CachedValueKind cachedValueKind() const { return m_kind; }
    std::size_t state() const { return m_state; }

private:
    CachedValueKind m_kind;
    std::size_t m_state;
};

enum class IntegratedStateKind {
    Integral,
    Forecast,
    Trend,
    Npv,
    Npve
};

class IntegratedStateNode final : public BoundCallNode
{
public:
    IntegratedStateNode(QString nameKey, IntegratedStateKind kind, std::size_t state,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::IntegratedState, std::move(nameKey),
            std::move(arguments), span)
        , m_kind(kind)
        , m_state(state)
    {
    }

    IntegratedStateKind integratedStateKind() const { return m_kind; }
    std::size_t state() const { return m_state; }

private:
    IntegratedStateKind m_kind;
    std::size_t m_state;
};

class ArrayShiftNode final : public BoundCallNode
{
public:
    ArrayShiftNode(QString nameKey, std::size_t state, EntityId target, StateSlot targetSlot,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::ArrayShift, std::move(nameKey),
            std::move(arguments), span)
        , m_state(state)
        , m_target(target)
        , m_targetSlot(targetSlot)
    {
    }

    std::size_t state() const { return m_state; }
    EntityId target() const { return m_target; }
    StateSlot targetSlot() const { return m_targetSlot; }

private:
    std::size_t m_state;
    EntityId m_target;
    StateSlot m_targetSlot;
};

class ConveyorStateNode final : public BoundCallNode
{
public:
    ConveyorStateNode(QString nameKey, std::size_t state,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::ConveyorState, std::move(nameKey),
            std::move(arguments), span)
        , m_state(state)
    {
    }

    std::size_t state() const { return m_state; }

private:
    std::size_t m_state;
};

enum class QueueStateKind {
    Fifo,
    DelayBatch,
    AgeAverage,
    AgeOldest,
    AgeInRange
};

class QueueStateNode final : public BoundCallNode
{
public:
    QueueStateNode(QString nameKey, QueueStateKind kind, std::size_t state,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::QueueState, std::move(nameKey),
            std::move(arguments), span)
        , m_kind(kind)
        , m_state(state)
    {
    }

    QueueStateKind queueStateKind() const { return m_kind; }
    std::size_t state() const { return m_state; }

private:
    QueueStateKind m_kind;
    std::size_t m_state;
};

class SimultaneousNode final : public BoundCallNode
{
public:
    SimultaneousNode(QString nameKey, std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::Simultaneous, std::move(nameKey),
            std::move(arguments), span)
    {
    }

    std::optional<std::size_t> group() const { return m_group; }
    void setGroup(std::size_t group) { m_group = group; }

private:
    std::optional<std::size_t> m_group;
};

class FindZeroNode final : public BoundCallNode
{
public:
    FindZeroNode(QString nameKey, EntityId residual, std::vector<std::unique_ptr<FormulaNode>> arguments,
        SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::FindZero, std::move(nameKey),
            std::move(arguments), span)
        , m_residual(residual)
    {
    }

    EntityId residual() const { return m_residual; }
    std::optional<std::size_t> group() const { return m_group; }
    void setGroup(std::size_t group) { m_group = group; }

private:
    EntityId m_residual = 0;
    std::optional<std::size_t> m_group;
};

enum class DepreciationKind {
    BySchedule,
    Straightline
};

class DepreciationNode final : public BoundCallNode
{
public:
    DepreciationNode(QString nameKey, DepreciationKind kind, std::size_t state,
        std::optional<StateSlot> scheduleSlot, std::optional<StateSlot> initialSlot,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::Depreciation, std::move(nameKey),
            std::move(arguments), span)
        , m_kind(kind)
        , m_state(state)
        , m_scheduleSlot(scheduleSlot)
        , m_initialSlot(initialSlot)
    {
    }

    DepreciationKind depreciationKind() const { return m_kind; }
    std::size_t state() const { return m_state; }
    std::optional<StateSlot> scheduleSlot() const { return m_scheduleSlot; }
    std::optional<StateSlot> initialSlot() const { return m_initialSlot; }

private:
    DepreciationKind m_kind = DepreciationKind::Straightline;
    std::size_t m_state = 0;
    std::optional<StateSlot> m_scheduleSlot;
    std::optional<StateSlot> m_initialSlot;
};

class IrrNode final : public BoundCallNode
{
public:
    IrrNode(QString nameKey, std::size_t state, std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Builtin, FunctionStateKind::Irr, std::move(nameKey), std::move(arguments), span)
        , m_state(state)
    {
    }

    std::size_t state() const { return m_state; }

private:
    std::size_t m_state = 0;
};

class CompiledFormula
{
public:
    CompiledFormula() = default;
    explicit CompiledFormula(std::unique_ptr<FormulaNode> root)
        : m_root(std::move(root))
    {
    }

    CompiledFormula(CompiledFormula &&) noexcept = default;
    CompiledFormula &operator=(CompiledFormula &&) noexcept = default;
    CompiledFormula(const CompiledFormula &) = delete;
    CompiledFormula &operator=(const CompiledFormula &) = delete;

    const FormulaNode *root() const { return m_root.get(); }
    const QVector<const CachedValueNode *> &initialCalls() const { return m_initialCalls; }
    const QVector<const CachedValueNode *> &previousCalls() const { return m_previousCalls; }

private:
    friend class SimulationBinder;

    std::unique_ptr<FormulaNode> m_root;
    QVector<const CachedValueNode *> m_initialCalls;
    QVector<const CachedValueNode *> m_previousCalls;
};

struct CompiledArrayElementFormula {
    QVector<std::size_t> indices;
    CompiledFormula formula;
};

struct CompiledElementFormula {
    CompiledFormula formula;
    std::vector<CompiledArrayElementFormula> elements;
};

} // namespace qds::core
