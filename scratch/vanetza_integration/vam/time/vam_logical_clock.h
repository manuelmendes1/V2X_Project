#pragma once

#include <cstdint>
#include <string>

namespace ns3
{

class VamLogicalClock final
{
public:
    VamLogicalClock() = default;

    VamLogicalClock(const VamLogicalClock&) = delete;
    VamLogicalClock& operator=(const VamLogicalClock&) = delete;

    static VamLogicalClock& Instance() noexcept;

    void Reset() noexcept;

    // Observes a completed SUMO step and synchronizes the logical VAM clock.
    // The resulting mapping is monotonic even when a marker arrives late.
    bool ObserveSumoStep(
        std::uint64_t sumoTimeUs,
        std::int64_t ns3TimeUs,
        std::string& error);

    // Resolves an ns-3 timestamp into the logical SUMO time domain.
    bool ResolveSumoTimeUs(
        std::int64_t ns3TimeUs,
        std::uint64_t& sumoTimeUs,
        std::string& error) const;

    // Converts an asynchronous TX completion into the SUMO time domain.
    // evaluatedAtSumoUs is the SUMO timestamp used by EvaluateStep().
    static bool ResolveTxConfirmationTimeMs(
        std::uint64_t evaluatedAtSumoUs,
        std::int64_t submittedAtNs3Us,
        std::int64_t completedAtNs3Us,
        std::int64_t& confirmedAtSumoMs,
        std::string& error);

private:
    bool m_anchored{false};

    std::uint64_t m_anchorSumoUs{0};
    std::int64_t m_anchorNs3Us{0};

    std::uint64_t m_lastObservedSumoUs{0};
    std::int64_t m_lastObservedNs3Us{0};
};

} // namespace ns3
