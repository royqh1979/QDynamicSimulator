#pragma once

#include <QtGlobal>

namespace qds_find_zero_profile {

inline quint64 solves = 0;
inline quint64 iterations = 0;
inline quint64 residualEvaluations = 0;
inline quint64 finiteDifferenceColumns = 0;
inline quint64 previousTimeRestores = 0;
inline quint64 failures = 0;

inline void reset()
{
    solves = 0;
    iterations = 0;
    residualEvaluations = 0;
    finiteDifferenceColumns = 0;
    previousTimeRestores = 0;
    failures = 0;
}

} // namespace qds_find_zero_profile
