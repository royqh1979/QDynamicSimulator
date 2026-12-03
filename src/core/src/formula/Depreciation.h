#pragma once

#include <core/formula/Binding.h>
#include <core/formula/Evaluation.h>

namespace qds::core {

EvaluationResult evaluateDepreciation(const DepreciationNode &node, const EvaluationContext &context);
QString advanceDepreciationElement(DepreciationElementState &state, double time, double dt);
double depreciationAssetRate(const DepreciationElementState &state);

} // namespace qds::core
