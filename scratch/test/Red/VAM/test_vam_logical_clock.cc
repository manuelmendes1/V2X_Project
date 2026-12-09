#include "vanetza_integration/vam/time/vam_logical_clock.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace
{

bool Check(bool condition, const char* name)
{
    std::cout
        << (condition ? "PASS " : "FAIL ")
        << name << '\n';

    return condition;
}

bool TestNoAnchor()
{
    ns3::VamLogicalClock clock;
    std::uint64_t resolvedUs = 123;
    std::string error;

    const bool accepted =
        clock.ResolveSumoTimeUs(1000, resolvedUs, error);

    return Check(
        !accepted &&
            resolvedUs == 0 &&
            error.find("no SUMO anchor") != std::string::npos,
        "RX_REQUIRES_INITIAL_SUMO_ANCHOR");
}

bool TestInitialAnchorAndResolution()
{
    ns3::VamLogicalClock clock;
    std::uint64_t resolvedUs = 0;
    std::string error;

    const bool anchored =
        clock.ObserveSumoStep(100000, 1100000, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(1201014, resolvedUs, error);

    return Check(
        anchored &&
            resolved &&
            resolvedUs == 201014,
        "RX_RESOLVES_NS3_TIME_IN_SUMO_DOMAIN");
}

bool TestDelayedMarkerDoesNotMoveClockBackwards()
{
    ns3::VamLogicalClock clock;
    std::string error;
    std::uint64_t resolvedUs = 0;

    const bool first =
        clock.ObserveSumoStep(100000, 1000000, error);

    const bool second =
        clock.ObserveSumoStep(150000, 1100100, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(1100100, resolvedUs, error);

    return Check(
        first &&
            second &&
            resolved &&
            resolvedUs == 200100,
        "DELAYED_SUMO_MARKER_NEVER_REWINDS_CLOCK");
}

bool TestForwardMarkerAdvancesClock()
{
    ns3::VamLogicalClock clock;
    std::string error;
    std::uint64_t resolvedUs = 0;

    const bool first =
        clock.ObserveSumoStep(100000, 1000000, error);

    const bool second =
        clock.ObserveSumoStep(300000, 1100000, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(1100000, resolvedUs, error);

    return Check(
        first &&
            second &&
            resolved &&
            resolvedUs == 300000,
        "FORWARD_SUMO_MARKER_ADVANCES_CLOCK");
}

bool TestRegressedMarkerRejectedWithoutChangingAnchor()
{
    ns3::VamLogicalClock clock;
    std::string error;
    std::uint64_t resolvedUs = 0;

    const bool first =
        clock.ObserveSumoStep(100000, 1000000, error);

    const bool regressed =
        clock.ObserveSumoStep(90000, 1100000, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(1100000, resolvedUs, error);

    return Check(
        first &&
            !regressed &&
            resolved &&
            resolvedUs == 200000,
        "REGRESSED_SUMO_MARKER_REJECTED_AND_ANCHOR_PRESERVED");
}

bool TestNs3RegressionRejected()
{
    ns3::VamLogicalClock clock;
    std::string error;

    const bool first =
        clock.ObserveSumoStep(100000, 1000000, error);

    const bool regressed =
        clock.ObserveSumoStep(200000, 999999, error);

    return Check(
        first &&
            !regressed &&
            error.find("ns-3 step timestamp regressed") !=
                std::string::npos,
        "REGRESSED_NS3_MARKER_REJECTED");
}

bool TestTimeBeforeAnchorRejected()
{
    ns3::VamLogicalClock clock;
    std::string error;
    std::uint64_t resolvedUs = 0;

    const bool anchored =
        clock.ObserveSumoStep(100000, 1000000, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(999999, resolvedUs, error);

    return Check(
        anchored &&
            !resolved &&
            resolvedUs == 0,
        "RX_TIMESTAMP_BEFORE_ANCHOR_REJECTED");
}

bool TestLogicalTimeOverflowRejected()
{
    ns3::VamLogicalClock clock;
    std::string error;
    std::uint64_t resolvedUs = 0;

    const auto maximum =
        std::numeric_limits<std::uint64_t>::max();

    const bool anchored =
        clock.ObserveSumoStep(maximum - 10, 100, error);

    const bool resolved =
        clock.ResolveSumoTimeUs(111, resolvedUs, error);

    return Check(
        anchored &&
            !resolved &&
            resolvedUs == 0 &&
            error.find("overflow") != std::string::npos,
        "RX_LOGICAL_TIME_OVERFLOW_REJECTED");
}

bool TestTxConfirmationUsesEvaluationDomain()
{
    std::string error;
    std::int64_t confirmedAtMs = -1;

    const bool mapped =
        ns3::VamLogicalClock::ResolveTxConfirmationTimeMs(
            100000,
            1000000,
            1012345,
            confirmedAtMs,
            error);

    return Check(
        mapped &&
            confirmedAtMs == 112,
        "TX_CONFIRMATION_USES_SUMO_EVALUATION_PLUS_NS3_ELAPSED");
}

bool TestTxConfirmationRejectsNegativeElapsedTime()
{
    std::string error;
    std::int64_t confirmedAtMs = -1;

    const bool mapped =
        ns3::VamLogicalClock::ResolveTxConfirmationTimeMs(
            100000,
            1010000,
            1000000,
            confirmedAtMs,
            error);

    return Check(
        !mapped &&
            confirmedAtMs == 0 &&
            error.find("precedes submission") !=
                std::string::npos,
        "TX_COMPLETION_BEFORE_SUBMISSION_REJECTED");
}

bool TestTxConfirmationOverflowRejected()
{
    std::string error;
    std::int64_t confirmedAtMs = -1;

    const auto maximum =
        std::numeric_limits<std::uint64_t>::max();

    const bool mapped =
        ns3::VamLogicalClock::ResolveTxConfirmationTimeMs(
            maximum - 10,
            1000,
            1021,
            confirmedAtMs,
            error);

    return Check(
        !mapped &&
            confirmedAtMs == 0 &&
            error.find("overflow") != std::string::npos,
        "TX_CONFIRMATION_OVERFLOW_REJECTED");
}

} // namespace

int main()
{
    bool passed = true;

    passed &= TestNoAnchor();
    passed &= TestInitialAnchorAndResolution();
    passed &= TestDelayedMarkerDoesNotMoveClockBackwards();
    passed &= TestForwardMarkerAdvancesClock();
    passed &= TestRegressedMarkerRejectedWithoutChangingAnchor();
    passed &= TestNs3RegressionRejected();
    passed &= TestTimeBeforeAnchorRejected();
    passed &= TestLogicalTimeOverflowRejected();
    passed &= TestTxConfirmationUsesEvaluationDomain();
    passed &= TestTxConfirmationRejectsNegativeElapsedTime();
    passed &= TestTxConfirmationOverflowRejected();

    std::cout
        << "VAM_LOGICAL_CLOCK="
        << (passed ? "PASS" : "FAIL")
        << '\n';

    return passed ? 0 : 1;
}
