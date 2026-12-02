#pragma once

#ifdef QDS_PROFILE_SIMULATION_TIMING

#include <array>
#include <cstddef>
#include <x86intrin.h>

namespace qds_advance_profile {

enum class Phase {
    Setup,
    Integrate,
    Validate,
    Publish,
    Previous,
    Queues,
    ArrayShift,
    Commit,
    Count
};

inline std::array<unsigned long long, static_cast<std::size_t>(Phase::Count)> cycles;

class Timer
{
public:
    Timer() = default;
    ~Timer() { record(); }

    void set(Phase phase)
    {
        record();
        m_phase = phase;
    }

private:
    void record()
    {
        const unsigned long long now = __rdtsc();
        cycles[static_cast<std::size_t>(m_phase)] += now - m_previous;
        m_previous = now;
    }

    Phase m_phase = Phase::Setup;
    unsigned long long m_previous = __rdtsc();
};

inline void reset()
{
    cycles.fill(0);
}

} // namespace qds_advance_profile

#define QDS_ADVANCE_PROFILE_TIMER() qds_advance_profile::Timer qdsAdvanceTimer
#define QDS_ADVANCE_PROFILE_PHASE(phase) qdsAdvanceTimer.set(phase)

#else

#define QDS_ADVANCE_PROFILE_TIMER() ((void)0)
#define QDS_ADVANCE_PROFILE_PHASE(phase) ((void)0)

#endif
