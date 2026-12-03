#include "Depreciation.h"

#include "../../../tests/profile/DepreciationProfile.h"

#include <core/MissingValue.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace qds::core {
namespace {

EvaluationResult depreciationFailure(const DepreciationNode &node, const QString &message)
{
    return {std::nullopt, message, node.span()};
}

bool finiteNumber(double value)
{
    return std::isfinite(value) && !isMissingValue(value);
}

bool flattenArgument(const Value &value, const DepreciationPlan &plan, QVector<double> &result)
{
    if (const auto *scalar = std::get_if<double>(&value)) {
        result = QVector<double>(static_cast<int>(plan.count), *scalar);
        return true;
    }
    const auto *array = std::get_if<ArrayValue>(&value);
    if (!array || !ArrayStorage::broadcastableDimensions(array->dimensions(), array->shape(),
            plan.dimensions, plan.shape))
        return false;
    if (ArrayStorage::sameLayout(array->dimensions(), array->shape(), plan.dimensions, plan.shape)) {
        result = array->values();
    } else {
        result = ArrayStorage::reorderedValues(array->values(), array->dimensions(), array->shape(),
            plan.dimensions, plan.shape);
    }
    return result.size() == static_cast<int>(plan.count);
}

std::optional<Value> readStateValue(const EvaluationContext &context, StateSlot slot)
{
    return context.readState ? context.readState(slot) : std::nullopt;
}

bool referencedValues(const EvaluationContext &context, StateSlot slot, QVector<double> &values)
{
    const std::optional<Value> value = readStateValue(context, slot);
    const auto *array = value ? std::get_if<ArrayValue>(&*value) : nullptr;
    if (!array || array->values().isEmpty())
        return false;
    values = array->values();
    return true;
}

bool validValues(const QVector<double> &values)
{
    for (const double value : values) {
        if (!finiteNumber(value))
            return false;
    }
    return true;
}

bool initializeSchedule(DepreciationElementState &state, const QVector<double> &schedule, QString &error)
{
    if (schedule.isEmpty() || schedule.size() > 100000) {
        error = QStringLiteral("DEPRECIATE schedule size is invalid");
        return false;
    }
    double sum = 0.0;
    for (const double value : schedule) {
        if (!finiteNumber(value) || value < 0.0) {
            error = QStringLiteral("DEPRECIATE schedule must be finite and non-negative");
            return false;
        }
        sum += value;
    }
    if (!std::isfinite(sum) || sum <= 0.0) {
        error = QStringLiteral("DEPRECIATE schedule must have a positive sum");
        return false;
    }
    state.schedule = schedule;
    for (double &value : state.schedule)
        value /= sum;
    state.weights = QVector<double>(state.schedule.size(), 0.0);
    double remaining = 1.0;
    for (int index = 0; index < state.schedule.size(); ++index) {
        remaining -= state.schedule[index];
        if (index + 1 < state.schedule.size()) {
            state.weights[index] = remaining > 1e-15 ? state.schedule[index + 1] / remaining : 0.0;
        } else {
            state.weights[index] = 1.0;
        }
    }
    return true;
}

bool initializeElement(DepreciationElementState &state, const DepreciationNode &node,
    const EvaluationContext &context, const QVector<double> &schedule, const QVector<double> &initialAssets,
    double scalarInitial, double dtime, double fisc, double fiscalStart, QString &error)
{
    if (!finiteNumber(dtime) || !finiteNumber(fisc) || !finiteNumber(fiscalStart)
        || dtime <= 0.0 || fisc <= 0.0) {
        error = QStringLiteral("DEPRECIATE time arguments must be finite and positive");
        return false;
    }
    if (node.depreciationKind() == DepreciationKind::Straightline) {
        const double ratio = dtime / fisc;
        if (!std::isfinite(ratio) || ratio > 100000.0) {
            error = QStringLiteral("DEPRECIATE fiscal period count is invalid");
            return false;
        }
        const int count = std::max(1, static_cast<int>(std::lround(ratio)));
        state.fiscalPeriod = dtime / count;
        initializeSchedule(state, QVector<double>(count, 1.0), error);
        state.assets = QVector<double>(count, 0.0);
        for (int index = 0; index < count; ++index)
            state.assets[index] = scalarInitial * state.fiscalPeriod * (count - index - 1) / count;
    } else {
        if (!initializeSchedule(state, schedule, error))
            return false;
        const int count = state.schedule.size();
        state.fiscalPeriod = dtime / count;
        if (initialAssets.isEmpty()) {
            if (!finiteNumber(scalarInitial) || scalarInitial != 0.0) {
                error = QStringLiteral("DEPRECIATE BY SCHEDULE scalar initial value must be zero");
                return false;
            }
            state.assets = QVector<double>(count, 0.0);
        } else {
            if (initialAssets.size() != count || !validValues(initialAssets)) {
                error = QStringLiteral("DEPRECIATE initial assets must match the schedule");
                return false;
            }
            state.assets = initialAssets;
        }
    }
    if (!validValues(state.assets) || !finiteNumber(scalarInitial)) {
        error = QStringLiteral("DEPRECIATE initial value is not finite");
        return false;
    }
    state.currentInvestment = 0.0;
    state.nextBoundary = fiscalStart
        + (std::floor((context.time - fiscalStart) / state.fiscalPeriod) + 1.0) * state.fiscalPeriod;
    if (state.nextBoundary <= context.time)
        state.nextBoundary += state.fiscalPeriod;
    state.assetRate = depreciationAssetRate(state);
    state.initialized = true;
    ++qds_depreciation_profile::initializations;
    return true;
}

void rollFiscalPeriod(DepreciationElementState &state)
{
    const int count = state.schedule.size();
    QVector<double> assets(count, 0.0);
    assets[0] = state.currentInvestment * (1.0 - state.schedule[0]);
    for (int index = 1; index < count; ++index)
        assets[index] = state.assets[index - 1] * (1.0 - state.weights[index - 1]);
    state.assets = std::move(assets);
    state.currentInvestment = 0.0;
    state.nextBoundary += state.fiscalPeriod;
    state.assetRate = depreciationAssetRate(state);
    ++qds_depreciation_profile::rollovers;
}

} // namespace

double depreciationAssetRate(const DepreciationElementState &state)
{
    if (state.fiscalPeriod <= 0.0)
        return 0.0;
    double result = 0.0;
    for (int index = 0; index < state.assets.size(); ++index)
        result += state.assets[index] * state.weights[index];
    return result / state.fiscalPeriod;
}

EvaluationResult evaluateDepreciation(const DepreciationNode &node, const EvaluationContext &context)
{
    if (!context.depreciationPlans || !context.depreciationStates
        || node.state() >= static_cast<std::size_t>(context.depreciationPlans->size())
        || node.state() >= static_cast<std::size_t>(context.depreciationStates->size())) {
        return depreciationFailure(node, QStringLiteral("Invalid DEPRECIATE state binding"));
    }
    DepreciationPlan &plan = (*context.depreciationPlans)[node.state()];
    DepreciationState &runState = (*context.depreciationStates)[node.state()];
    if (plan.call != &node)
        return depreciationFailure(node, QStringLiteral("Invalid DEPRECIATE plan binding"));
    if (runState.elements.isEmpty())
        runState.elements.resize(static_cast<int>(plan.count));
    const bool currentElement = !context.scope.indices.isEmpty();
    const std::size_t firstFlat = currentElement ? context.scope.elementIndex : 0;
    const std::size_t count = currentElement ? 1 : plan.count;
    if (firstFlat + count > plan.count)
        return depreciationFailure(node, QStringLiteral("Invalid DEPRECIATE array element"));

    EvaluationResult input = evaluateFormula(node.argument(0), context);
    if (!input.value)
        return input;
    QVector<double> inputs;
    if (!flattenArgument(*input.value, plan, inputs) || !validValues(inputs))
        return depreciationFailure(node, QStringLiteral("DEPRECIATE stream is invalid"));

    bool initialize = false;
    for (std::size_t offset = 0; offset < count; ++offset)
        initialize = initialize || !runState.elements[firstFlat + offset].initialized;
    if (initialize && !context.initialization)
        return depreciationFailure(node, QStringLiteral("DEPRECIATE state was not initialized"));

    QVector<double> schedule;
    QVector<double> initialAssets;
    QVector<double> dtime;
    QVector<double> fisc;
    QVector<double> initial;
    QVector<double> fiscalStart;
    if (initialize) {
        if (node.depreciationKind() == DepreciationKind::BySchedule) {
            if (!node.scheduleSlot() || !referencedValues(context, *node.scheduleSlot(), schedule))
                return depreciationFailure(node, QStringLiteral("DEPRECIATE schedule reference is invalid"));
            if (node.initialSlot() && !referencedValues(context, *node.initialSlot(), initialAssets))
                return depreciationFailure(node, QStringLiteral("DEPRECIATE initial asset reference is invalid"));
        }
        const int dtimePosition = node.depreciationKind() == DepreciationKind::BySchedule ? 3 : 1;
        EvaluationResult evaluatedDtime = evaluateFormula(node.argument(dtimePosition), context);
        if (!evaluatedDtime.value)
            return evaluatedDtime;
        if (!flattenArgument(*evaluatedDtime.value, plan, dtime))
            return depreciationFailure(node, QStringLiteral("DEPRECIATE dtime dimensions are invalid"));
        if (node.depreciationKind() == DepreciationKind::Straightline) {
            EvaluationResult evaluatedFisc = evaluateFormula(node.argument(2), context);
            if (!evaluatedFisc.value)
                return evaluatedFisc;
            if (!flattenArgument(*evaluatedFisc.value, plan, fisc))
                return depreciationFailure(node, QStringLiteral("DEPRECIATE fiscal dimensions are invalid"));
        } else {
            EvaluationResult evaluatedStart = evaluateFormula(node.argument(4), context);
            if (!evaluatedStart.value)
                return evaluatedStart;
            if (!flattenArgument(*evaluatedStart.value, plan, fiscalStart))
                return depreciationFailure(node, QStringLiteral("DEPRECIATE fiscal start dimensions are invalid"));
        }
        const int initialPosition = node.depreciationKind() == DepreciationKind::BySchedule ? 2 : 3;
        EvaluationResult evaluatedInitial = evaluateFormula(node.argument(initialPosition), context);
        if (!evaluatedInitial.value)
            return evaluatedInitial;
        if (!flattenArgument(*evaluatedInitial.value, plan, initial))
            return depreciationFailure(node, QStringLiteral("DEPRECIATE initial dimensions are invalid"));
    }

    QVector<double> outputValues;
    if (!currentElement && !plan.dimensions.isEmpty())
        outputValues = QVector<double>(static_cast<int>(plan.count), 0.0);
    double scalarOutput = 0.0;
    for (std::size_t offset = 0; offset < count; ++offset) {
        const std::size_t flat = firstFlat + offset;
        DepreciationElementState &state = runState.elements[flat];
        if (!state.initialized) {
            QString error;
            const bool bySchedule = node.depreciationKind() == DepreciationKind::BySchedule;
            const double period = bySchedule ? 1.0 : fisc[flat];
            const double start = bySchedule ? fiscalStart[flat] : context.startTime;
            if (!initializeElement(state, node, context, schedule, initialAssets, initial[flat],
                    dtime[flat], period, start, error)) {
                return depreciationFailure(node, error);
            }
        }
        const double output = state.assetRate + inputs[flat] * state.schedule[0];
        if (!finiteNumber(output))
            return depreciationFailure(node, QStringLiteral("DEPRECIATE produced a non-finite value"));
        if (context.depreciationSampling) {
            state.input = inputs[flat];
            ++qds_depreciation_profile::inputSamples;
        }
        ++qds_depreciation_profile::evaluations;
        if (currentElement || plan.dimensions.isEmpty())
            scalarOutput = output;
        else
            outputValues[flat] = output;
    }
    if (currentElement || plan.dimensions.isEmpty())
        return {Value(scalarOutput), {}, {}};
    return {Value(ArrayValue {plan.dimensions, plan.shape, std::move(outputValues)}), {}, {}};
}

QString advanceDepreciationElement(DepreciationElementState &state, double time, double dt)
{
    if (!state.initialized || !finiteNumber(state.input) || !finiteNumber(dt) || dt < 0.0)
        return QStringLiteral("Invalid DEPRECIATE state or time step");
    double remaining = dt;
    double current = time;
    int boundaries = 0;
    while (remaining > 0.0) {
        if (++boundaries > 100001)
            return QStringLiteral("DEPRECIATE crossed too many fiscal periods");
        const double untilBoundary = state.nextBoundary - current;
        const double segment = std::max(0.0, std::min(remaining, untilBoundary));
        state.currentInvestment += state.input * segment;
        current += segment;
        remaining -= segment;
        if (!finiteNumber(state.currentInvestment))
            return QStringLiteral("DEPRECIATE investment accumulation is not finite");
        const double tolerance = std::numeric_limits<double>::epsilon()
            * std::max(1.0, std::abs(state.nextBoundary)) * 16.0;
        if (current + tolerance >= state.nextBoundary) {
            rollFiscalPeriod(state);
            current = state.nextBoundary - state.fiscalPeriod;
        } else if (segment <= 0.0) {
            return QStringLiteral("DEPRECIATE fiscal period did not advance");
        }
        if (remaining <= tolerance)
            break;
    }
    return {};
}

} // namespace qds::core
