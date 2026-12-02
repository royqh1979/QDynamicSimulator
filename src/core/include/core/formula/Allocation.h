#pragma once

#include <core/formula/Evaluation.h>

namespace qds::core {

EvaluationResult evaluateAllocateByPriority(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateAllocateAvailable(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateAllocP(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateMarketP(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateDemandAtPrice(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateSupplyAtPrice(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);

} // namespace qds::core
