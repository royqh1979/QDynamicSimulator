#pragma once

#ifdef QDS_PROFILE_DELAY_TIMING

#include <array>
#include <cstddef>
#include <cstdio>
#include <x86intrin.h>

namespace qds_delay_profile {

enum class Phase {
    DelayCombined,
    DelayOutput,
    Evaluate,
    Scheduled,
    Rates,
    Count
};

struct Measurement {
    unsigned long long calls = 0;
    unsigned long long cycles = 0;
};

inline std::array<Measurement, static_cast<std::size_t>(Phase::Count)> measurements;

class Timer
{
public:
    explicit Timer(Phase phase)
        : m_phase(phase)
        , m_start(__rdtsc())
    {
    }

    ~Timer()
    {
        auto &measurement = measurements[static_cast<std::size_t>(m_phase)];
        ++measurement.calls;
        measurement.cycles += __rdtsc() - m_start;
    }

private:
    Phase m_phase;
    unsigned long long m_start;
};

inline void reset()
{
    for (Measurement &measurement : measurements)
        measurement = {};
}

inline void print(const char *scenario)
{
    static const std::array<const char *, static_cast<std::size_t>(Phase::Count)> names {
        "delay_combined", "delay_output", "evaluate", "scheduled", "rates"
    };
    for (std::size_t index = 0; index < names.size(); ++index) {
        const Measurement &measurement = measurements[index];
        std::fprintf(stdout, "timing,%s,%s,calls=%llu,cycles=%llu,cycles_per_call=%.3f\n", scenario, names[index],
            measurement.calls, measurement.cycles,
            measurement.calls ? measurement.cycles / double(measurement.calls) : 0.0);
    }
}

} // namespace qds_delay_profile

#define QDS_DELAY_PROFILE(phase) qds_delay_profile::Timer qdsDelayTimer(phase)

#else

#define QDS_DELAY_PROFILE(phase) ((void)0)

#endif
