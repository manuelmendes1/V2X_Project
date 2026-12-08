#include "vam_logical_clock.h"

#include <algorithm>
#include <limits>

namespace ns3
{

namespace
{

bool Reject(std::string& error, const char* reason)
{
    error = reason;
    return false;
}

bool AddElapsed(
    std::uint64_t baseUs,
    std::uint64_t elapsedUs,
    std::uint64_t& resultUs)
{
    if (elapsedUs >
        std::numeric_limits<std::uint64_t>::max() - baseUs)
    {
        return false;
    }

    resultUs = baseUs + elapsedUs;
    return true;
}

} // namespace

VamLogicalClock&
VamLogicalClock::Instance() noexcept
{
    static VamLogicalClock instance;
    return instance;
}

void
VamLogicalClock::Reset() noexcept
{
    m_anchored = false;
    m_anchorSumoUs = 0;
    m_anchorNs3Us = 0;
    m_lastObservedSumoUs = 0;
    m_lastObservedNs3Us = 0;
}

bool
VamLogicalClock::ObserveSumoStep(
    std::uint64_t sumoTimeUs,
    std::int64_t ns3TimeUs,
    std::string& error)
{
    if (ns3TimeUs < 0)
    {
        return Reject(error, "Negative ns-3 simulation timestamp");
    }

    std::uint64_t nextAnchorSumoUs = sumoTimeUs;

    if (m_anchored)
    {
        if (sumoTimeUs <= m_lastObservedSumoUs)
        {
            return Reject(
                error,
                "SUMO step timestamp did not increase");
        }

        if (ns3TimeUs < m_lastObservedNs3Us)
        {
            return Reject(
                error,
                "ns-3 step timestamp regressed");
        }

        const auto elapsedNs3Us =
            static_cast<std::uint64_t>(
                ns3TimeUs - m_anchorNs3Us);

        std::uint64_t projectedSumoUs = 0;

        if (!AddElapsed(
                m_anchorSumoUs,
                elapsedNs3Us,
                projectedSumoUs))
        {
            return Reject(
                error,
                "Projected VAM logical time overflow");
        }

        // A delayed SUMO marker must never move the logical clock backwards.
        nextAnchorSumoUs =
            std::max(sumoTimeUs, projectedSumoUs);
    }

    m_anchorSumoUs = nextAnchorSumoUs;
    m_anchorNs3Us = ns3TimeUs;

    m_lastObservedSumoUs = sumoTimeUs;
    m_lastObservedNs3Us = ns3TimeUs;
    m_anchored = true;

    error.clear();
    return true;
}

bool
VamLogicalClock::ResolveSumoTimeUs(
    std::int64_t ns3TimeUs,
    std::uint64_t& sumoTimeUs,
    std::string& error) const
{
    sumoTimeUs = 0;

    if (!m_anchored)
    {
        return Reject(
            error,
            "VAM logical clock has no SUMO anchor");
    }

    if (ns3TimeUs < 0)
    {
        return Reject(error, "Negative ns-3 simulation timestamp");
    }

    if (ns3TimeUs < m_anchorNs3Us)
    {
        return Reject(
            error,
            "ns-3 timestamp precedes the VAM clock anchor");
    }

    const auto elapsedNs3Us =
        static_cast<std::uint64_t>(
            ns3TimeUs - m_anchorNs3Us);

    if (!AddElapsed(
            m_anchorSumoUs,
            elapsedNs3Us,
            sumoTimeUs))
    {
        sumoTimeUs = 0;
        return Reject(
            error,
            "Resolved VAM logical time overflow");
    }

    error.clear();
    return true;
}

bool
VamLogicalClock::ResolveTxConfirmationTimeMs(
    std::uint64_t evaluatedAtSumoUs,
    std::int64_t submittedAtNs3Us,
    std::int64_t completedAtNs3Us,
    std::int64_t& confirmedAtSumoMs,
    std::string& error)
{
    confirmedAtSumoMs = 0;

    if (submittedAtNs3Us < 0 || completedAtNs3Us < 0)
    {
        return Reject(
            error,
            "Negative ns-3 TX timestamp");
    }

    if (completedAtNs3Us < submittedAtNs3Us)
    {
        return Reject(
            error,
            "TX completion precedes submission");
    }

    const auto elapsedNs3Us =
        static_cast<std::uint64_t>(
            completedAtNs3Us - submittedAtNs3Us);

    std::uint64_t confirmedAtSumoUs = 0;

    if (!AddElapsed(
            evaluatedAtSumoUs,
            elapsedNs3Us,
            confirmedAtSumoUs))
    {
        return Reject(
            error,
            "VAM TX confirmation time overflow");
    }

    const auto confirmedMs = confirmedAtSumoUs / 1000U;

    if (confirmedMs >
        static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        return Reject(
            error,
            "VAM TX confirmation milliseconds exceed int64");
    }

    confirmedAtSumoMs =
        static_cast<std::int64_t>(confirmedMs);

    error.clear();
    return true;
}

} // namespace ns3
