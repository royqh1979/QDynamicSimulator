#pragma once

#include <QtGlobal>

namespace qds_irr_profile {

inline quint64 evaluations = 0;
inline quint64 solves = 0;
inline quint64 npvEvaluations = 0;
inline quint64 inputSamples = 0;
inline quint64 rollovers = 0;
inline quint64 naResults = 0;

inline void reset()
{
    evaluations = 0;
    solves = 0;
    npvEvaluations = 0;
    inputSamples = 0;
    rollovers = 0;
    naResults = 0;
}

} // namespace qds_irr_profile
