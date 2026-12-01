#pragma once

#include <core/formula/Evaluation.h>

namespace qds::core {

EvaluationResult evaluateAllocateByPriority(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);
EvaluationResult evaluateAllocateAvailable(const FormulaNode &node, const QVector<Value> &arguments,
    const EvaluationContext &context);

} // namespace qds::core
