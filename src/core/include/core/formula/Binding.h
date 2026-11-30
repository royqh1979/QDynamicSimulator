#pragma once

#include <core/Element.h>
#include <core/formula/Formula.h>
#include <core/formula/Function.h>

#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <QString>
#include <QVector>
#include <utility>
#include <vector>

namespace qds::core {

class CompiledMacroDefinition;
class LookupDefinition;

class BoundReferenceNode final : public ReferenceNode
{
public:
    BoundReferenceNode(ReferenceTargetKind targetKind, QString nameKey, StateSlot stateSlot, std::size_t element,
        SourceSpan span)
        : ReferenceNode(targetKind, std::move(nameKey), span)
        , m_stateSlot(stateSlot)
        , m_element(element)
    {
    }

    StateSlot stateSlot() const { return m_stateSlot; }
    std::size_t element() const { return m_element; }

private:
    StateSlot m_stateSlot;
    std::size_t m_element;
};

class LocalReferenceNode final : public ReferenceNode
{
public:
    LocalReferenceNode(ReferenceTargetKind targetKind, QString nameKey, std::size_t slot, SourceSpan span)
        : ReferenceNode(targetKind, std::move(nameKey), span)
        , m_slot(slot)
    {
    }

    std::size_t slot() const { return m_slot; }

private:
    std::size_t m_slot;
};

enum class OutputTargetKind {
    ModelVariable,
    MacroLocal
};

struct BoundOutputTarget {
    OutputTargetKind kind = OutputTargetKind::ModelVariable;
    StateSlot state = 0;
    std::size_t slot = 0;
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

class MacroCallNode final : public BoundCallNode
{
public:
    MacroCallNode(QString nameKey, const CompiledMacroDefinition *macro,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span,
        QVector<BoundOutputTarget> outputTargets = {})
        : BoundCallNode(CallTargetKind::Macro, FunctionStateKind::None, std::move(nameKey), std::move(arguments), span,
            std::move(outputTargets))
        , m_macro(macro)
    {
    }

    const CompiledMacroDefinition *macro() const { return m_macro; }

private:
    const CompiledMacroDefinition *m_macro;
};

class LookupCallNode final : public BoundCallNode
{
public:
    LookupCallNode(QString nameKey, const LookupDefinition *lookup,
        std::vector<std::unique_ptr<FormulaNode>> arguments, SourceSpan span)
        : BoundCallNode(CallTargetKind::Lookup, FunctionStateKind::None, std::move(nameKey), std::move(arguments), span)
        , m_lookup(lookup)
    {
    }

    const LookupDefinition *lookup() const { return m_lookup; }

private:
    const LookupDefinition *m_lookup;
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
    Trend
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
    friend class SimulationCompiler;

    std::unique_ptr<FormulaNode> m_root;
    QVector<const CachedValueNode *> m_initialCalls;
    QVector<const CachedValueNode *> m_previousCalls;
};

class CompiledMacroParameter
{
public:
    const QString &nameKey() const { return m_nameKey; }
    const CompiledFormula &defaultFormula() const { return m_defaultFormula; }

private:
    friend class SimulationCompiler;

    QString m_nameKey;
    CompiledFormula m_defaultFormula;
};

class CompiledMacroDefinition
{
public:
    const std::vector<CompiledMacroParameter> &parameters() const { return m_parameters; }
    const std::vector<CompiledFormula> &equations() const { return m_equations; }
    const QVector<std::size_t> &evaluationOrder() const { return m_evaluationOrder; }
    std::size_t mainEquation() const { return m_mainEquation; }
    std::size_t outputCount() const { return m_outputCount; }
    std::optional<std::size_t> outputPosition(std::size_t equation) const
    {
        const std::size_t position = m_outputPositions[equation];
        return position == noOutput ? std::nullopt : std::optional<std::size_t>(position);
    }

private:
    friend class SimulationCompiler;

    static constexpr std::size_t noOutput = std::numeric_limits<std::size_t>::max();

    std::vector<CompiledMacroParameter> m_parameters;
    std::vector<CompiledFormula> m_equations;
    QVector<std::size_t> m_evaluationOrder;
    std::size_t m_mainEquation = 0;
    std::size_t m_outputCount = 0;
    QVector<std::size_t> m_outputPositions;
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
