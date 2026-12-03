#pragma once

#include <QtGlobal>

namespace qds_simultaneous_profile {

inline quint64 iterations = 0;
inline quint64 evaluations = 0;
inline quint64 previousTimeRestores = 0;

inline void reset()
{
    iterations = 0;
    evaluations = 0;
    previousTimeRestores = 0;
}

} // namespace qds_simultaneous_profile
