#pragma once

#include <core/MissingValue.h>

#include <cmath>
#include <initializer_list>
#include <optional>
#include <random>

namespace qds::core::random_functions {

inline bool finiteArguments(std::initializer_list<double> values)
{
    for (const double value : values) {
        if (!std::isfinite(value))
            return false;
    }
    return true;
}

template<typename Sample>
std::optional<double> transformed(double minimum, double maximum, double shift, double stretch,
    std::mt19937 &engine, Sample sample)
{
    if (!finiteArguments({minimum, maximum, shift, stretch}) || minimum >= maximum || stretch < 0.0)
        return std::nullopt;
    if (stretch == 0.0)
        return shift >= minimum && shift <= maximum ? std::optional<double>(shift) : std::optional<double>(missingValue());
    for (int attempt = 0; attempt < 2000; ++attempt) {
        const double value = sample(engine) * stretch + shift;
        if (std::isfinite(value) && value >= minimum && value <= maximum)
            return value;
    }
    return missingValue();
}

} // namespace qds::core::random_functions
