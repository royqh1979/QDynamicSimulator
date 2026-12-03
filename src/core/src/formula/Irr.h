#pragma once

#include <core/formula/Binding.h>
#include <core/formula/Evaluation.h>

namespace qds::core {

EvaluationResult evaluateIrr(const IrrNode &node, const EvaluationContext &context);
QString advanceIrrElement(IrrElementState &state, double time, double dt);

} // namespace qds::core
