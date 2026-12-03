#include "Irr.h"

#include "../../../tests/profile/IrrProfile.h"

#include <core/MissingValue.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace qds::core {
namespace {

EvaluationResult irrFailure(const IrrNode &node, const QString &message)
{
    return {std::nullopt, message, node.span()};
}

bool finiteNumber(double value)
{
    return std::isfinite(value) && !isMissingValue(value);
}

bool flattenArgument(const Value &value, const IrrPlan &plan, QVector<double> &result)
{
    if (const auto *scalar = std::get_if<double>(&value)) {
        result = QVector<double>(static_cast<int>(plan.count), *scalar);
        return true;
    }
    const auto *array = std::get_if<ArrayValue>(&value);
    if (!array || !ArrayStorage::broadcastableDimensions(array->dimensions(), array->shape(),
            plan.dimensions, plan.shape))
        return false;
    result = ArrayStorage::sameLayout(array->dimensions(), array->shape(), plan.dimensions, plan.shape)
        ? array->values() : ArrayStorage::reorderedValues(array->values(), array->dimensions(), array->shape(),
            plan.dimensions, plan.shape);
    return result.size() == static_cast<int>(plan.count);
}

bool validValues(const QVector<double> &values)
{
    for (const double value : values) {
        if (!finiteNumber(value))
            return false;
    }
    return true;
}

double npv(const IrrElementState &state, double currentCash, double rate)
{
    ++qds_irr_profile::npvEvaluations;
    const double base = 1.0 + rate;
    double result = state.initialAmount * std::exp(
        -(state.initialTime - state.anchorTime) / state.fiscalPeriod * std::log(base));
    int period = 1;
    for (const double cash : state.fiscalCash) {
        result += cash * std::exp(-double(period) * std::log(base));
        ++period;
    }
    result += currentCash * std::exp(-double(period) * std::log(base));
    return result;
}

double solveIrr(const IrrElementState &state, double currentCash)
{
    ++qds_irr_profile::solves;
    bool positive = state.initialAmount > 0.0;
    bool negative = state.initialAmount < 0.0;
    for (const double cash : state.fiscalCash) {
        positive = positive || cash > 0.0;
        negative = negative || cash < 0.0;
    }
    positive = positive || currentCash > 0.0;
    negative = negative || currentCash < 0.0;
    if (!positive || !negative) {
        ++qds_irr_profile::naResults;
        return missingValue();
    }
    const double zero = npv(state, currentCash, 0.0);
    if (zero == 0.0)
        return 0.0;
    double low = -1.0 + 1e-9;
    double high = 1.0;
    double lowValue = npv(state, currentCash, low);
    const double highValue = npv(state, currentCash, high);
    if (std::isnan(lowValue) || std::isnan(highValue) || (lowValue < 0.0) == (highValue < 0.0)) {
        ++qds_irr_profile::naResults;
        return missingValue();
    }
    if (highValue == 0.0)
        return high;
    for (int iteration = 0; iteration < 100; ++iteration) {
        const double middle = (low + high) / 2.0;
        const double value = npv(state, currentCash, middle);
        if (std::isnan(value))
            break;
        if (value == 0.0 || high - low <= 1e-10)
            return middle;
        if ((value < 0.0) == (lowValue < 0.0)) {
            low = middle;
            lowValue = value;
        } else {
            high = middle;
        }
    }
    if (high - low <= 1e-8)
        return (low + high) / 2.0;
    ++qds_irr_profile::naResults;
    return missingValue();
}

} // namespace

EvaluationResult evaluateIrr(const IrrNode &node, const EvaluationContext &context)
{
    if (!context.irrPlans || !context.irrStates || node.state() >= static_cast<std::size_t>(context.irrPlans->size())
        || node.state() >= static_cast<std::size_t>(context.irrStates->size()))
        return irrFailure(node, QStringLiteral("Invalid INTERNAL RATE OF RETURN state binding"));
    IrrPlan &plan = (*context.irrPlans)[node.state()];
    IrrState &runState = (*context.irrStates)[node.state()];
    if (plan.call != &node)
        return irrFailure(node, QStringLiteral("Invalid INTERNAL RATE OF RETURN plan binding"));
    if (runState.elements.isEmpty())
        runState.elements.resize(static_cast<int>(plan.count));
    const bool currentElement = !context.scope.indices.isEmpty();
    const std::size_t firstFlat = currentElement ? context.scope.elementIndex : 0;
    const std::size_t count = currentElement ? 1 : plan.count;
    if (firstFlat + count > plan.count)
        return irrFailure(node, QStringLiteral("Invalid INTERNAL RATE OF RETURN array element"));

    if (!context.irrSampling) {
        QVector<double> cached;
        if (!currentElement && !plan.dimensions.isEmpty())
            cached = QVector<double>(static_cast<int>(plan.count), 0.0);
        double scalar = 0.0;
        for (std::size_t offset = 0; offset < count; ++offset) {
            const IrrElementState &state = runState.elements[firstFlat + offset];
            if (!state.outputValid)
                return irrFailure(node, QStringLiteral("INTERNAL RATE OF RETURN output was not initialized"));
            if (currentElement || plan.dimensions.isEmpty())
                scalar = state.output;
            else
                cached[firstFlat + offset] = state.output;
            ++qds_irr_profile::evaluations;
        }
        if (currentElement || plan.dimensions.isEmpty())
            return {Value(scalar), {}, {}};
        return {Value(ArrayValue {plan.dimensions, plan.shape, std::move(cached)}), {}, {}};
    }

    EvaluationResult input = evaluateFormula(node.argument(0), context);
    if (!input.value)
        return input;
    QVector<double> inputs;
    if (!flattenArgument(*input.value, plan, inputs) || !validValues(inputs))
        return irrFailure(node, QStringLiteral("INTERNAL RATE OF RETURN stream is invalid"));

    bool initialize = false;
    for (std::size_t offset = 0; offset < count; ++offset)
        initialize = initialize || !runState.elements[firstFlat + offset].initialized;
    if (initialize && !context.initialization)
        return irrFailure(node, QStringLiteral("INTERNAL RATE OF RETURN state was not initialized"));
    QVector<double> fiscal;
    QVector<double> initial;
    QVector<double> initialTime;
    if (initialize) {
        EvaluationResult evaluatedFiscal = evaluateFormula(node.argument(1), context);
        EvaluationResult evaluatedInitial = evaluateFormula(node.argument(2), context);
        EvaluationResult evaluatedTime = evaluateFormula(node.argument(3), context);
        if (!evaluatedFiscal.value)
            return evaluatedFiscal;
        if (!evaluatedInitial.value)
            return evaluatedInitial;
        if (!evaluatedTime.value)
            return evaluatedTime;
        if (!flattenArgument(*evaluatedFiscal.value, plan, fiscal)
            || !flattenArgument(*evaluatedInitial.value, plan, initial)
            || !flattenArgument(*evaluatedTime.value, plan, initialTime)
            || !validValues(fiscal) || !validValues(initial) || !validValues(initialTime))
            return irrFailure(node, QStringLiteral("INTERNAL RATE OF RETURN initialization arguments are invalid"));
    }

    QVector<double> outputs;
    if (!currentElement && !plan.dimensions.isEmpty())
        outputs = QVector<double>(static_cast<int>(plan.count), 0.0);
    double scalarOutput = 0.0;
    for (std::size_t offset = 0; offset < count; ++offset) {
        const std::size_t flat = firstFlat + offset;
        IrrElementState &state = runState.elements[flat];
        if (!state.initialized) {
            if (fiscal[flat] <= 0.0)
                return irrFailure(node, QStringLiteral("INTERNAL RATE OF RETURN fiscal period must be positive"));
            state.fiscalPeriod = std::max(fiscal[flat], context.dt);
            state.initialAmount = initial[flat];
            state.initialTime = initialTime[flat];
            state.anchorTime = context.startTime;
            state.nextBoundary = context.startTime + state.fiscalPeriod;
            state.initialized = true;
        }
        const double projectedCash = state.currentCash + (context.initialization ? 0.0 : inputs[flat] * context.dt);
        state.output = solveIrr(state, projectedCash);
        state.outputValid = true;
        state.input = inputs[flat];
        ++qds_irr_profile::inputSamples;
        ++qds_irr_profile::evaluations;
        if (currentElement || plan.dimensions.isEmpty())
            scalarOutput = state.output;
        else
            outputs[flat] = state.output;
    }
    if (currentElement || plan.dimensions.isEmpty())
        return {Value(scalarOutput), {}, {}};
    return {Value(ArrayValue {plan.dimensions, plan.shape, std::move(outputs)}), {}, {}};
}

QString advanceIrrElement(IrrElementState &state, double time, double dt)
{
    if (!state.initialized || !finiteNumber(state.input) || !finiteNumber(dt) || dt < 0.0)
        return QStringLiteral("Invalid INTERNAL RATE OF RETURN state or time step");
    double remaining = dt;
    double current = time;
    int boundaries = 0;
    while (remaining > 0.0) {
        if (++boundaries > 100001)
            return QStringLiteral("INTERNAL RATE OF RETURN crossed too many fiscal periods");
        const double segment = std::max(0.0, std::min(remaining, state.nextBoundary - current));
        state.currentCash += state.input * segment;
        current += segment;
        remaining -= segment;
        if (!finiteNumber(state.currentCash))
            return QStringLiteral("INTERNAL RATE OF RETURN cash accumulation is not finite");
        const double tolerance = std::numeric_limits<double>::epsilon()
            * std::max(1.0, std::abs(state.nextBoundary)) * 16.0;
        if (current + tolerance >= state.nextBoundary) {
            state.fiscalCash.push_back(state.currentCash);
            state.currentCash = 0.0;
            state.nextBoundary += state.fiscalPeriod;
            current = state.nextBoundary - state.fiscalPeriod;
            ++qds_irr_profile::rollovers;
        } else if (segment <= 0.0) {
            return QStringLiteral("INTERNAL RATE OF RETURN fiscal period did not advance");
        }
        if (remaining <= tolerance)
            break;
    }
    return {};
}

} // namespace qds::core
