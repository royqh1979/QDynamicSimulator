#pragma once

#include <core/MissingValue.h>
#include <core/Lookup.h>

#include <algorithm>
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

inline QVector<double> lookupCdf(const LookupDefinition &lookup)
{
    QVector<double> cumulative(lookup.x().size(), 0.0);
    for (int index = 0; index < lookup.y().size(); ++index) {
        if (!std::isfinite(lookup.y()[index]) || lookup.y()[index] < 0.0)
            return {};
    }
    for (int index = 0; index + 1 < cumulative.size(); ++index) {
        const double area = lookup.area(lookup.x()[index], lookup.x()[index + 1]);
        if (!std::isfinite(area) || area < 0.0)
            return {};
        cumulative[index + 1] = cumulative[index] + area;
    }
    if (!std::isfinite(cumulative.back()) || cumulative.back() <= 0.0)
        return {};
    return cumulative;
}

inline double sampleLookupPdf(const LookupDefinition &lookup, const QVector<double> &cumulative, std::mt19937 &engine)
{
    const double total = cumulative.back();
    std::uniform_real_distribution<double> distribution(0.0, 1.0);
    for (int attempt = 0; attempt < 2000; ++attempt) {
        const double unit = distribution(engine) * total;
        if (unit <= 0.0 || unit >= total)
            continue;
        const auto upper = std::upper_bound(cumulative.begin(), cumulative.end(), unit);
        const int segment = static_cast<int>(upper - cumulative.begin()) - 1;
        if (segment < 0 || segment + 1 >= cumulative.size())
            continue;
        const double target = unit - cumulative[segment];
        const double width = lookup.x()[segment + 1] - lookup.x()[segment];
        const double slope = (lookup.y()[segment + 1] - lookup.y()[segment]) / width;
        const double density = lookup.y()[segment];
        const double denominator = density + std::sqrt(std::max(0.0,
            density * density + 2.0 * slope * target));
        if (denominator <= 0.0)
            continue;
        const double offset = 2.0 * target / denominator;
        if (std::isfinite(offset))
            return lookup.x()[segment] + std::min(width, offset);
    }
    return missingValue();
}

} // namespace qds::core::random_functions