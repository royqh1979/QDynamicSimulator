#pragma once

namespace qds::core {

constexpr double missingValue() noexcept
{
    return -0x1p109;
}

constexpr bool isMissingValue(double value) noexcept
{
    return value == missingValue();
}

} // namespace qds::core
