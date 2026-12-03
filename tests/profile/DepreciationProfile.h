#pragma once

#include <QtGlobal>

namespace qds_depreciation_profile {

inline quint64 evaluations = 0;
inline quint64 inputSamples = 0;
inline quint64 rollovers = 0;
inline quint64 initializations = 0;

inline void reset()
{
    evaluations = 0;
    inputSamples = 0;
    rollovers = 0;
    initializations = 0;
}

} // namespace qds_depreciation_profile
