#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/controller/ssem_controller.h"
#include "vanetza_integration/ssem/controller/ssem_decision_policy.h"
#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace
{

using namespace ns3;

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }
    return condition;
}

std::chrono::microseconds AtMs(std::int64_t milliseconds)
{
    return std::chrono::milliseconds(milliseconds);
}

std::uint64_t UsAtMs(std::int64_t milliseconds)
{
    return static_cast<std::uint64_t>(
        milliseconds > 0 ? milliseconds * 1000 : 0);
}

SsemUtcTime TestClock(const std::chrono::microseconds& now)
{
    const std::int64_t ms = now.count() / 1000;
    return SsemUtcTime{
        10000,
        static_cast<std::uint16_t>(30000 + (ms % 25000))};
}

SsemRequestCommand MakeCommand(
    std::uint32_t stationId = 4711,
    std::uint16_t intersectionId = 42,
    std::uint8_t requestId = 7,
    std::uint8_t sequence = 5,
    SsemRequestAction action = SsemRequestAction::New,
    std::uint8_t inboundLane = 2,
    std::optional<std::uint8_t> outboundLane = 10,
    std::optional<SsemUtcTime> eta = SsemUtcTime{10010, 5000})
{
    SsemRequestCommand command{};
    command.key.region = 1;
    command.key.intersectionId = intersectionId;
    command.key.requesterStationId = stationId;
    command.key.requestId = requestId;
    command.action = action;
    command.requestSequence = sequence;
    command.role = 10;
    command.inbound.lane = inboundLane;
    if (outboundLane)
    {
        command.outbound = SsemLaneAccess{*outboundLane};
    }
    command.estimatedArrival = eta;
    command.requestedDurationMs = 5000;
    command.requestTimestamp = SsemUtcTime{10000, 30000};
    command.requesterCertificateIdHex = "cert-" + std::to_string(stationId);
    return command;
}

SsemReceiveMetadata MakeMetadata(
    std::int64_t receivedAtMs,
    std::uint32_t senderStationId = 4711)
{
    SsemReceiveMetadata metadata{};
    metadata.receivedAtSimUs = UsAtMs(receivedAtMs);
    metadata.senderStationId = senderStationId;
    metadata.senderNodeId = 3;
    return metadata;
}

class TimingPolicyFixture final : public ISsemDecisionPolicy
{
public:
    SsemResponseStatus status{SsemResponseStatus::Processing};
    std::function<SsemResponseStatus(const SsemRequestRecord&)> statusFor;
    std::function<std::uint8_t(const SsemRequestRecord&)> priorityFor;
    bool returnEmpty{false};
    SsemTimingPolicy observedTiming{};

    SsemPolicyDecision Decide(
        const SsemTrafficSnapshot&,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy& timing) override
    {
        observedTiming = timing;
        SsemPolicyDecision decision;
        decision.reason = "timing_fixture";
        if (returnEmpty)
        {
            return decision;
        }

        for (const auto& record : requests)
        {
            SsemResponseDecision response;
            response.key = record.command.key;
            response.status =
                statusFor ? statusFor(record) : status;
            response.priorityRank =
                priorityFor ? priorityFor(record) : 0;
            decision.responses.push_back(response);
        }
        return decision;
    }
};

void TestNoProductionDefaultsAndExplicitFixture()
{
    const SsemTimingPolicy empty{};
    Check(
        "no_numeric_production_defaults",
        empty.initialResponseDelay.count() == 0 &&
            empty.repeatInterval.count() == 0 &&
            empty.requestTtl.count() == 0 &&
            empty.contentTtl.count() == 0 &&
            empty.decisionTimeout.count() == 0 &&
            empty.grantDuration.count() == 0 &&
            empty.maximumAgeMs == 0 && empty.maximumFutureSkewMs == 0 &&
            empty.replayWindowMs == 0 && empty.maximumIntersections == 0 &&
            empty.maximumResponsesPerIntersection == 0);

    const auto fixture = MakeSsemFixtureTimingPolicy();
    Check(
        "fixture_initial_delay_below_100ms",
        fixture.initialResponseDelay.count() > 0 &&
            fixture.initialResponseDelay < std::chrono::milliseconds(100));
    Check(
        "fixture_has_all_timers_explicit",
        fixture.repeatInterval.count() > 0 &&
            fixture.requestTtl.count() > 0 &&
            fixture.contentTtl.count() > 0 &&
            fixture.decisionTimeout.count() > 0 &&
            fixture.grantDuration.count() > 0 &&
            fixture.maximumAgeMs > 0 &&
            fixture.maximumFutureSkewMs > 0 &&
            fixture.replayWindowMs > 0);
    Check(
        "fixture_limits_within_asn1_maxima",
        fixture.maximumIntersections >= 1 &&
            fixture.maximumIntersections <= 32 &&
            fixture.maximumResponsesPerIntersection >= 1 &&
            fixture.maximumResponsesPerIntersection <= 32);
}

void TestInitialLatencyUnder100Ms()
{
    TimingPolicyFixture policy;
    const auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(), MakeMetadata(0));

    const auto atZero = controller.Poll(AtMs(0));
    Check(
        "poll_at_arrival_is_pending",
        atZero.action == SsemGenerationDecision::Action::Suppress &&
            atZero.reason == "initial_delay_pending" && !atZero.message);
    const auto beforeDue = controller.Poll(AtMs(49));
    Check(
        "poll_before_delay_is_pending",
        beforeDue.action == SsemGenerationDecision::Action::Suppress &&
            beforeDue.reason == "initial_delay_pending");
    const auto first = controller.Poll(AtMs(50));
    Check(
        "first_response_at_fixture_delay",
        first.action == SsemGenerationDecision::Action::Send &&
            first.message.has_value());
    Check(
        "first_response_latency_under_100ms",
        timing.initialResponseDelay < std::chrono::milliseconds(100) &&
            50 < 100);
    Check(
        "policy_receives_explicit_grant_and_decision_timing",
        policy.observedTiming.grantDuration ==
                std::chrono::milliseconds(8000) &&
            policy.observedTiming.decisionTimeout ==
                std::chrono::milliseconds(200));
    if (first.message)
    {
        Check(
            "first_timestamp_uses_injected_clock",
            first.message->timestamp.minuteOfYear == 10000 &&
                first.message->timestamp.dSecond == 30050);
    }
}

void TestRepeatRenewsTimestampOnly()
{
    TimingPolicyFixture policy;
    const auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(), MakeMetadata(0));
    const auto first = controller.Poll(AtMs(50));
    const auto beforeRepeat = controller.Poll(AtMs(1049));
    const auto repeat = controller.Poll(AtMs(1050));

    Check(
        "repeat_not_due_before_interval",
        beforeRepeat.action == SsemGenerationDecision::Action::Suppress &&
            beforeRepeat.reason == "repeat_not_due");
    Check(
        "repeat_sent_at_interval_with_repeat_reason",
        repeat.action == SsemGenerationDecision::Action::Send &&
            repeat.message && repeat.reason == "repeat");
    if (first.message && repeat.message)
    {
        Check(
            "repeat_preserves_semantic_sequences",
            first.message->sequenceNumber == repeat.message->sequenceNumber &&
                first.message->statuses.size() ==
                    repeat.message->statuses.size() &&
                first.message->statuses[0].sequenceNumber ==
                    repeat.message->statuses[0].sequenceNumber &&
                first.message->statuses[0].packages[0].requester->
                    sequenceNumber ==
                    repeat.message->statuses[0].packages[0].requester->
                        sequenceNumber);
        Check(
            "repeat_renews_transmission_timestamp",
            first.message->timestamp.dSecond == 30050 &&
                repeat.message->timestamp.dSecond == 31050);
        Check(
            "repeat_preserves_status_payload",
            first.message->statuses[0].packages[0].status ==
                repeat.message->statuses[0].packages[0].status &&
                first.message->statuses[0].packages[0].inbound.lane ==
                    repeat.message->statuses[0].packages[0].inbound.lane);
    }
}

void TestContentTtlAndReactivation()
{
    TimingPolicyFixture policy;
    auto timing = MakeSsemFixtureTimingPolicy();
    timing.requestTtl = std::chrono::milliseconds(60000);
    timing.contentTtl = std::chrono::milliseconds(2000);
    timing.repeatInterval = std::chrono::milliseconds(500);
    timing.initialResponseDelay = std::chrono::milliseconds(50);
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(), MakeMetadata(0));
    const auto first = controller.Poll(AtMs(50));
    Check("content_ttl_first_sent", first.message.has_value());
    Check(
        "content_ttl_repeat_at_550ms",
        controller.Poll(AtMs(550)).message.has_value());
    Check(
        "content_ttl_repeat_at_1050ms",
        controller.Poll(AtMs(1050)).message.has_value());

    const auto expired = controller.Poll(AtMs(2050));
    Check(
        "content_ttl_expires_content",
        expired.action == SsemGenerationDecision::Action::Suppress &&
            expired.reason == "content_expired" && !expired.message);
    const auto stillExpired = controller.Poll(AtMs(2060));
    Check(
        "expired_content_stays_suppressed_without_change",
        stillExpired.action == SsemGenerationDecision::Action::Suppress &&
            stillExpired.reason == "content_expired");

    const auto update = MakeCommand(
        4711,
        42,
        7,
        6,
        SsemRequestAction::Update,
        3,
        11);
    registry.Upsert(update, MakeMetadata(3000));
    const auto reactivated = controller.Poll(AtMs(3050));
    Check(
        "content_change_reactivates_after_ttl",
        reactivated.action == SsemGenerationDecision::Action::Send &&
            reactivated.message.has_value());
    if (reactivated.message)
    {
        Check(
            "reactivation_increments_both_sequences",
            reactivated.message->sequenceNumber &&
                *reactivated.message->sequenceNumber == 1 &&
                reactivated.message->statuses.size() == 1 &&
                reactivated.message->statuses[0].sequenceNumber == 1);
    }
}

void TestCardinalityBoundaries()
{
    {
        auto timing = MakeSsemFixtureTimingPolicy();
        timing.maximumIntersections = 1;
        timing.maximumResponsesPerIntersection = 1;
        TimingPolicyFixture policy;
        SsemRequestRegistry registry(timing);
        SsemController controller(registry, policy, timing, 1, TestClock);
        registry.Upsert(MakeCommand(), MakeMetadata(0));
        const auto sent = controller.Poll(AtMs(50));
        Check(
            "cardinality_1x1_sent_without_omissions",
            sent.action == SsemGenerationDecision::Action::Send &&
                sent.message && sent.omittedResponses == 0 &&
                sent.message->statuses.size() == 1 &&
                sent.message->statuses[0].packages.size() == 1 &&
                IsValidSsemMessage(*sent.message));
    }

    {
        auto timing = MakeSsemFixtureTimingPolicy();
        timing.maximumIntersections = 32;
        timing.maximumResponsesPerIntersection = 32;
        TimingPolicyFixture policy;
        SsemRequestRegistry registry(timing);
        SsemController controller(registry, policy, timing, 1, TestClock);
        for (std::uint32_t intersection = 0; intersection < 32; ++intersection)
        {
            for (std::uint32_t request = 0; request < 32; ++request)
            {
                const auto station =
                    static_cast<std::uint32_t>(1000 + request);
                registry.Upsert(
                    MakeCommand(
                        station,
                        static_cast<std::uint16_t>(100 + intersection),
                        static_cast<std::uint8_t>(request)),
                    MakeMetadata(0, station));
            }
        }
        const auto sent = controller.Poll(AtMs(50));
        bool all_full = sent.message &&
            sent.message->statuses.size() == 32;
        if (all_full)
        {
            for (const auto& status : sent.message->statuses)
            {
                all_full = all_full && status.packages.size() == 32;
            }
        }
        Check(
            "cardinality_32x32_sent_without_omissions",
            sent.action == SsemGenerationDecision::Action::Send &&
                sent.omittedResponses == 0 && all_full &&
                IsValidSsemMessage(*sent.message));
    }

    {
        auto timing = MakeSsemFixtureTimingPolicy();
        timing.maximumIntersections = 32;
        timing.maximumResponsesPerIntersection = 32;
        TimingPolicyFixture policy;
        SsemRequestRegistry registry(timing);
        SsemController controller(registry, policy, timing, 1, TestClock);
        for (std::uint32_t request = 0; request < 33; ++request)
        {
            const auto station = static_cast<std::uint32_t>(100 + request);
            registry.Upsert(
                MakeCommand(
                    station,
                    42,
                    static_cast<std::uint8_t>(request)),
                MakeMetadata(0, station));
        }
        const auto sent = controller.Poll(AtMs(50));
        Check(
            "cardinality_32_responses_caps_33_and_reports_omission",
            sent.action == SsemGenerationDecision::Action::Send &&
                sent.message && sent.omittedResponses == 1 &&
                sent.reason == "response_limit_applied" &&
                sent.message->statuses.size() == 1 &&
                sent.message->statuses[0].packages.size() == 32 &&
                IsValidSsemMessage(*sent.message));
    }

    {
        auto timing = MakeSsemFixtureTimingPolicy();
        timing.maximumIntersections = 32;
        timing.maximumResponsesPerIntersection = 32;
        TimingPolicyFixture policy;
        SsemRequestRegistry registry(timing);
        SsemController controller(registry, policy, timing, 1, TestClock);
        for (std::uint32_t intersection = 0; intersection < 33; ++intersection)
        {
            const auto station = static_cast<std::uint32_t>(100 + intersection);
            registry.Upsert(
                MakeCommand(
                    station,
                    static_cast<std::uint16_t>(1000 + intersection),
                    1),
                MakeMetadata(0, station));
        }
        const auto sent = controller.Poll(AtMs(50));
        Check(
            "cardinality_32_intersections_caps_33_and_reports_omission",
            sent.action == SsemGenerationDecision::Action::Send &&
                sent.message && sent.omittedResponses == 1 &&
                sent.reason == "response_limit_applied" &&
                sent.message->statuses.size() == 32 &&
                IsValidSsemMessage(*sent.message));
    }
}

struct SelectionResult
{
    bool sent{false};
    std::uint32_t stationId{0};
    std::uint8_t requestId{0};
    std::uint16_t intersectionId{0};
    std::uint32_t omitted{0};
};

SelectionResult RunSelection(
    std::uint8_t maximumResponses,
    std::uint8_t maximumIntersections,
    const std::vector<SsemRequestCommand>& commands,
    const std::function<std::uint8_t(const SsemRequestRecord&)>& priorityFor)
{
    auto timing = MakeSsemFixtureTimingPolicy();
    timing.maximumResponsesPerIntersection = maximumResponses;
    timing.maximumIntersections = maximumIntersections;
    TimingPolicyFixture policy;
    policy.priorityFor = priorityFor;
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);
    for (const auto& command : commands)
    {
        registry.Upsert(
            command,
            MakeMetadata(0, command.key.requesterStationId));
    }

    const auto decision = controller.Poll(AtMs(50));
    SelectionResult result;
    result.sent = decision.action == SsemGenerationDecision::Action::Send &&
        decision.message.has_value();
    result.omitted = decision.omittedResponses;
    if (!result.sent)
    {
        return result;
    }

    const auto& status = decision.message->statuses[0];
    result.intersectionId = status.intersection.id;
    if (!status.packages.empty() && status.packages[0].requester)
    {
        result.stationId = status.packages[0].requester->stationId;
        result.requestId = status.packages[0].requester->requestId;
    }
    return result;
}

void TestDeterministicSelection()
{
    // priorityRank dominates ETA.
    {
        auto first = MakeCommand(100, 42, 1, 5, SsemRequestAction::New, 2, 10,
                                 SsemUtcTime{10010, 9000});
        auto second = MakeCommand(200, 42, 2, 5, SsemRequestAction::New, 2, 10,
                                  SsemUtcTime{10010, 1000});
        const auto result = RunSelection(
            1,
            32,
            {first, second},
            [](const SsemRequestRecord& record) -> std::uint8_t {
                return record.command.key.requesterStationId == 100 ? 0 : 1;
            });
        Check(
            "selection_priority_rank_precedes_eta",
            result.sent && result.stationId == 100 && result.requestId == 1 &&
                result.omitted == 1);
    }

    // Equal priority: earliest ETA wins.
    {
        auto first = MakeCommand(100, 42, 1, 5, SsemRequestAction::New, 2, 10,
                                 SsemUtcTime{10010, 9000});
        auto second = MakeCommand(200, 42, 2, 5, SsemRequestAction::New, 2, 10,
                                  SsemUtcTime{10010, 1000});
        const auto result = RunSelection(
            1,
            32,
            {first, second},
            [](const SsemRequestRecord&) -> std::uint8_t { return 0; });
        Check(
            "selection_eta_breaks_priority_tie",
            result.sent && result.stationId == 200 && result.requestId == 2 &&
                result.omitted == 1);
    }

    // Equal priority and ETA: lower requestId wins.
    {
        auto first = MakeCommand(100, 42, 9, 5);
        auto second = MakeCommand(200, 42, 3, 5);
        const auto result = RunSelection(
            1,
            32,
            {first, second},
            [](const SsemRequestRecord&) -> std::uint8_t { return 0; });
        Check(
            "selection_request_id_breaks_eta_tie",
            result.sent && result.stationId == 200 && result.requestId == 3 &&
                result.omitted == 1);
    }

    // Equal priority, ETA and requestId: lower requesterStationId wins.
    {
        auto first = MakeCommand(900, 42, 7, 5);
        auto second = MakeCommand(100, 42, 7, 5);
        const auto result = RunSelection(
            1,
            32,
            {first, second},
            [](const SsemRequestRecord&) -> std::uint8_t { return 0; });
        Check(
            "selection_requester_station_breaks_request_id_tie",
            result.sent && result.stationId == 100 && result.requestId == 7 &&
                result.omitted == 1);
    }

    // Intersection limit keeps the intersection holding the top response.
    {
        auto first = MakeCommand(100, 42, 1, 5);
        auto second = MakeCommand(200, 43, 2, 5);
        const auto result = RunSelection(
            32,
            1,
            {first, second},
            [](const SsemRequestRecord& record) -> std::uint8_t {
                return record.command.key.intersectionId == 43 ? 0 : 1;
            });
        Check(
            "selection_intersection_limit_uses_response_priority",
            result.sent && result.intersectionId == 43 &&
                result.stationId == 200 && result.omitted == 1);
    }
}

} // namespace

int
main()
{
    TestNoProductionDefaultsAndExplicitFixture();
    TestInitialLatencyUnder100Ms();
    TestRepeatRenewsTimestampOnly();
    TestContentTtlAndReactivation();
    TestCardinalityBoundaries();
    TestDeterministicSelection();

    std::cout << "SSEM_TIMING_POLICY="
              << (failed == 0 ? "PASS" : "FAIL")
              << " passed=" << passed << " failed=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
