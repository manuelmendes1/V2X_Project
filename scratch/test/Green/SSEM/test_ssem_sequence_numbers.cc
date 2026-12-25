#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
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
    std::uint16_t durationMs = 5000,
    std::uint16_t second = 30000)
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
    command.estimatedArrival = SsemUtcTime{10010, 5000};
    command.requestedDurationMs = durationMs;
    command.requestTimestamp = SsemUtcTime{10000, second};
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

class FixturePolicy final : public ISsemDecisionPolicy
{
public:
    SsemResponseStatus status{SsemResponseStatus::Processing};
    std::optional<std::uint16_t> duration;
    std::uint8_t priorityRank{0};
    bool returnEmpty{false};
    std::function<SsemResponseStatus(const SsemRequestRecord&)> statusFor;
    std::function<std::optional<std::uint16_t>(const SsemRequestRecord&)>
        durationFor;
    std::function<std::uint8_t(const SsemRequestRecord&)> priorityFor;

    SsemPolicyDecision Decide(
        const SsemTrafficSnapshot&,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy&) override
    {
        SsemPolicyDecision decision;
        decision.reason = "fixture_policy";
        if (returnEmpty)
        {
            return decision;
        }

        for (const auto& record : requests)
        {
            SsemResponseDecision response;
            response.key = record.command.key;
            response.status = statusFor ? statusFor(record) : status;
            response.durationMs = durationFor ? durationFor(record) : duration;
            response.priorityRank =
                priorityFor ? priorityFor(record) : priorityRank;
            decision.responses.push_back(response);
        }
        return decision;
    }
};

const SsemStatus* FindStatus(
    const SsemMessage& message,
    std::uint16_t intersectionId)
{
    for (const auto& status : message.statuses)
    {
        if (status.intersection.id == intersectionId)
        {
            return &status;
        }
    }
    return nullptr;
}

void TestSequencesAndRetry()
{
    FixturePolicy policy;
    auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(
        registry,
        policy,
        timing,
        1,
        TestClock);

    const auto verdict =
        registry.Upsert(MakeCommand(), MakeMetadata(0));
    Check("new_request_accepted", verdict.accepted && verdict.changed);

    const auto early = controller.Poll(AtMs(0));
    Check(
        "initial_delay_suppresses",
        early.action == SsemGenerationDecision::Action::Suppress &&
            !early.message.has_value() &&
            early.reason == "initial_delay_pending");

    const auto first = controller.Poll(AtMs(50));
    Check(
        "first_response_sent",
        first.action == SsemGenerationDecision::Action::Send &&
            first.message.has_value() &&
            IsValidSsemMessage(*first.message));
    if (!first.message)
    {
        return;
    }

    const auto& message = *first.message;
    Check("message_station_is_controller", message.stationId == 1);
    Check("message_sequence_initial_zero",
          message.sequenceNumber.has_value() && *message.sequenceNumber == 0);
    Check("one_intersection_status", message.statuses.size() == 1);
    if (message.statuses.size() == 1)
    {
        const auto& status = message.statuses[0];
        Check("status_sequence_initial_zero", status.sequenceNumber == 0);
        Check("one_status_package", status.packages.size() == 1);
        if (status.packages.size() == 1)
        {
            const auto& package = status.packages[0];
            Check("requester_sequence_echoes_srem",
                  package.requester && package.requester->sequenceNumber == 5);
            Check("requester_identity_preserved",
                  package.requester && package.requester->stationId == 4711 &&
                      package.requester->requestId == 7);
            Check("status_is_processing",
                  package.status == SsemResponseStatus::Processing);
        }
    }
    const SsemUtcTime firstTimestamp = message.timestamp;

    // SREM retry with a new request timestamp but identical semantic content.
    auto retryCommand = MakeCommand();
    retryCommand.requestTimestamp = SsemUtcTime{10000, 30500};
    const auto retryVerdict =
        registry.Upsert(retryCommand, MakeMetadata(100));
    Check(
        "srem_retry_is_duplicate",
        retryVerdict.accepted && !retryVerdict.changed &&
            retryVerdict.reason == "duplicate_request");

    const auto notDue = controller.Poll(AtMs(100));
    Check(
        "retry_before_interval_suppressed",
        notDue.action == SsemGenerationDecision::Action::Suppress &&
            !notDue.message.has_value() &&
            notDue.reason == "repeat_not_due");

    const auto repeated = controller.Poll(AtMs(1050));
    Check(
        "repeat_sent_after_interval",
        repeated.action == SsemGenerationDecision::Action::Send &&
            repeated.message.has_value());
    if (repeated.message)
    {
        const auto& repeat = *repeated.message;
        Check("repeat_keeps_message_sequence",
              repeat.sequenceNumber && *repeat.sequenceNumber == 0);
        Check("repeat_keeps_status_sequence",
              repeat.statuses.size() == 1 &&
                  repeat.statuses[0].sequenceNumber == 0);
        Check(
            "repeat_keeps_requester_sequence",
            repeat.statuses.size() == 1 &&
                repeat.statuses[0].packages.size() == 1 &&
                repeat.statuses[0].packages[0].requester &&
                repeat.statuses[0].packages[0].requester->sequenceNumber == 5);
        Check("repeat_renews_timestamp",
              repeat.timestamp.minuteOfYear != firstTimestamp.minuteOfYear ||
                  repeat.timestamp.dSecond != firstTimestamp.dSecond);
        Check(
            "repeat_timestamp_matches_now",
            repeat.timestamp.minuteOfYear == 10000 &&
                repeat.timestamp.dSecond == 31050);
    }

    // Update with a newer SREM sequence changes the intersection and message.
    auto update = MakeCommand(
        4711,
        42,
        7,
        6,
        SsemRequestAction::Update,
        3,
        11);
    const auto updateVerdict = registry.Upsert(update, MakeMetadata(2000));
    Check(
        "srem_update_accepted",
        updateVerdict.accepted && updateVerdict.changed &&
            updateVerdict.reason == "request_updated");

    const auto updated = controller.Poll(AtMs(2050));
    Check(
        "update_sent",
        updated.action == SsemGenerationDecision::Action::Send &&
            updated.message.has_value());
    if (updated.message)
    {
        const auto& messageAfterUpdate = *updated.message;
        Check("update_increments_message_sequence",
              messageAfterUpdate.sequenceNumber &&
                  *messageAfterUpdate.sequenceNumber == 1);
        const auto* status = FindStatus(messageAfterUpdate, 42);
        Check("update_status_present", status != nullptr);
        if (status)
        {
            Check("update_increments_status_sequence",
                  status->sequenceNumber == 1);
            Check(
                "update_echoes_new_request_sequence",
                status->packages.size() == 1 && status->packages[0].requester &&
                    status->packages[0].requester->sequenceNumber == 6);
            Check(
                "update_carries_new_lane",
                status->packages.size() == 1 &&
                    status->packages[0].inbound.lane == 3 &&
                    status->packages[0].outbound &&
                    status->packages[0].outbound->lane == 11);
        }
    }

    // A policy-driven status change is also a content change.
    policy.status = SsemResponseStatus::Granted;
    policy.duration = 8000;
    const auto granted = controller.Poll(AtMs(2100));
    Check(
        "policy_status_change_sent",
        granted.action == SsemGenerationDecision::Action::Send &&
            granted.message.has_value());
    if (granted.message)
    {
        Check("policy_change_increments_message_sequence",
              granted.message->sequenceNumber &&
                  *granted.message->sequenceNumber == 2);
        const auto* status = FindStatus(*granted.message, 42);
        Check("policy_change_increments_status_sequence",
              status && status->sequenceNumber == 2);
        Check(
            "policy_change_preserves_request_sequence",
            status && status->packages.size() == 1 &&
                status->packages[0].status == SsemResponseStatus::Granted &&
                status->packages[0].requester &&
                status->packages[0].requester->sequenceNumber == 6);
    }
}

void TestSequenceWrap()
{
    FixturePolicy policy;
    auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(), MakeMetadata(0));
    const auto initial = controller.Poll(AtMs(50));
    Check(
        "wrap_initial_zero",
        initial.message && initial.message->sequenceNumber &&
            *initial.message->sequenceNumber == 0 &&
            initial.message->statuses.size() == 1 &&
            initial.message->statuses[0].sequenceNumber == 0);

    bool sequences_match = true;
    bool valid_messages = true;
    std::uint8_t observedMessage = 0;
    std::uint8_t observedStatus = 0;
    for (unsigned change = 1; change <= 128; ++change)
    {
        policy.status = (change % 2 == 0)
            ? SsemResponseStatus::Processing
            : SsemResponseStatus::Granted;
        policy.duration = (change % 2 == 0)
            ? std::optional<std::uint16_t>(0)
            : std::optional<std::uint16_t>(8000);
        const auto decision = controller.Poll(AtMs(60 + change));
        const std::uint8_t expected =
            static_cast<std::uint8_t>(change % 128);
        if (decision.action != SsemGenerationDecision::Action::Send ||
            !decision.message || !decision.message->sequenceNumber ||
            decision.message->statuses.size() != 1)
        {
            sequences_match = false;
            break;
        }
        if (!IsValidSsemMessage(*decision.message))
        {
            valid_messages = false;
        }
        observedMessage = *decision.message->sequenceNumber;
        observedStatus = decision.message->statuses[0].sequenceNumber;
        if (observedMessage != expected || observedStatus != expected)
        {
            sequences_match = false;
            break;
        }
    }
    Check("wrap_127_to_0_for_both_sequences", sequences_match);
    Check("wrap_all_messages_semantically_valid", valid_messages);
    Check(
        "wrap_after_128_changes_is_zero",
        observedMessage == 0 && observedStatus == 0);
}

void TestMultiIntersectionIndependence()
{
    FixturePolicy policy;
    auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(4711, 42, 7, 5), MakeMetadata(0, 4711));
    registry.Upsert(MakeCommand(4712, 43, 8, 9), MakeMetadata(0, 4712));

    const auto initial = controller.Poll(AtMs(50));
    Check("multi_initial_sent", initial.message.has_value());
    if (initial.message)
    {
        Check("multi_has_two_statuses", initial.message->statuses.size() == 2);
        Check(
            "multi_message_sequence_initial_zero",
            initial.message->sequenceNumber &&
                *initial.message->sequenceNumber == 0);
        const auto* first = FindStatus(*initial.message, 42);
        const auto* second = FindStatus(*initial.message, 43);
        Check(
            "multi_status_sequences_initial_zero",
            first && second && first->sequenceNumber == 0 &&
                second->sequenceNumber == 0);
    }

    registry.Upsert(
        MakeCommand(4712, 43, 8, 10, SsemRequestAction::Update, 4, 12),
        MakeMetadata(1000, 4712));
    const auto updated = controller.Poll(AtMs(1050));
    Check("multi_update_sent", updated.message.has_value());
    if (updated.message)
    {
        Check(
            "multi_update_increments_message_sequence",
            updated.message->sequenceNumber &&
                *updated.message->sequenceNumber == 1);
        const auto* first = FindStatus(*updated.message, 42);
        const auto* second = FindStatus(*updated.message, 43);
        Check(
            "multi_untouched_intersection_keeps_sequence",
            first && first->sequenceNumber == 0);
        Check(
            "multi_changed_intersection_increments_sequence",
            second && second->sequenceNumber == 1);
        Check(
            "multi_untouched_request_sequence_preserved",
            first && first->packages.size() == 1 &&
                first->packages[0].requester &&
                first->packages[0].requester->sequenceNumber == 5);
        Check(
            "multi_changed_request_sequence_echoed",
            second && second->packages.size() == 1 &&
                second->packages[0].requester &&
                second->packages[0].requester->sequenceNumber == 10);
    }
}

void TestTtlAndEmptySuppression()
{
    auto timing = MakeSsemFixtureTimingPolicy();
    timing.requestTtl = std::chrono::milliseconds(1000);
    timing.repeatInterval = std::chrono::milliseconds(400);
    FixturePolicy policy;
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    const auto empty = controller.Poll(AtMs(0));
    Check(
        "empty_registry_suppressed",
        empty.action == SsemGenerationDecision::Action::Suppress &&
            !empty.message.has_value() && empty.reason == "empty_ssem");

    registry.Upsert(MakeCommand(), MakeMetadata(0));
    const auto sent = controller.Poll(AtMs(50));
    Check("ttl_initial_sent", sent.message.has_value());

    const auto repeat = controller.Poll(AtMs(450));
    Check("ttl_repeat_sent", repeat.message.has_value());

    const auto expired = controller.Poll(AtMs(1000));
    Check(
        "request_ttl_suppresses_empty_ssem",
        expired.action == SsemGenerationDecision::Action::Suppress &&
            !expired.message.has_value() && expired.reason == "empty_ssem");
    Check("ttl_removes_registry_record", registry.Snapshot().empty());

    // Cancellation removes the request without inventing a cancelled status.
    auto retryTiming = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry cancelRegistry(retryTiming);
    SsemController cancelController(
        cancelRegistry,
        policy,
        retryTiming,
        1,
        TestClock);
    cancelRegistry.Upsert(MakeCommand(), MakeMetadata(0));
    cancelRegistry.Upsert(MakeCommand(4712, 43, 8, 9), MakeMetadata(0, 4712));
    const auto initial = cancelController.Poll(AtMs(50));
    Check(
        "cancel_initial_has_two_intersections",
        initial.message && initial.message->statuses.size() == 2);

    const auto cancel = MakeCommand(
        4711,
        42,
        7,
        6,
        SsemRequestAction::Cancellation);
    const auto cancellation =
        cancelRegistry.Upsert(cancel, MakeMetadata(100, 4711));
    Check(
        "cancel_accepted",
        cancellation.accepted && cancellation.changed &&
            cancellation.reason == "request_cancelled");

    const auto afterCancel = cancelController.Poll(AtMs(200));
    Check(
        "cancel_revision_sent",
        afterCancel.action == SsemGenerationDecision::Action::Send &&
            afterCancel.message.has_value());
    if (afterCancel.message)
    {
        Check(
            "cancel_keeps_only_remaining_intersection",
            afterCancel.message->statuses.size() == 1 &&
                afterCancel.message->statuses[0].intersection.id == 43);
        Check(
            "cancel_increments_message_sequence_only_for_changed_intersection",
            afterCancel.message->sequenceNumber &&
                *afterCancel.message->sequenceNumber == 1 &&
                afterCancel.message->statuses[0].sequenceNumber == 0);
    }

    const auto cancelLast = MakeCommand(
        4712,
        43,
        8,
        10,
        SsemRequestAction::Cancellation);
    cancelRegistry.Upsert(cancelLast, MakeMetadata(300, 4712));
    const auto suppressed = cancelController.Poll(AtMs(400));
    Check(
        "cancel_last_request_suppresses_ssem",
        suppressed.action == SsemGenerationDecision::Action::Suppress &&
            !suppressed.message.has_value() &&
            suppressed.reason == "empty_ssem");
    Check("cancel_registry_empty", cancelRegistry.Snapshot().empty());

    // A policy that returns no response also produces no empty SSEM.
    policy.returnEmpty = true;
    SsemRequestRegistry emptyRegistry(retryTiming);
    SsemController emptyController(
        emptyRegistry,
        policy,
        retryTiming,
        1,
        TestClock);
    emptyRegistry.Upsert(MakeCommand(), MakeMetadata(0));
    const auto decisionEmpty = emptyController.Poll(AtMs(50));
    Check(
        "empty_policy_decision_suppresses",
        decisionEmpty.action == SsemGenerationDecision::Action::Suppress &&
            !decisionEmpty.message.has_value());
}

void TestSequencesNotInventedForBoundaryValues()
{
    FixturePolicy policy;
    auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(4711, 42, 7, 0), MakeMetadata(0));
    registry.Upsert(MakeCommand(4712, 43, 8, 127), MakeMetadata(0, 4712));
    const auto sent = controller.Poll(AtMs(50));
    Check("boundary_sequences_sent", sent.message.has_value());
    if (sent.message)
    {
        const auto* first = FindStatus(*sent.message, 42);
        const auto* second = FindStatus(*sent.message, 43);
        Check(
            "request_sequence_zero_preserved",
            first && first->packages.size() == 1 &&
                first->packages[0].requester &&
                first->packages[0].requester->sequenceNumber == 0);
        Check(
            "request_sequence_127_preserved",
            second && second->packages.size() == 1 &&
                second->packages[0].requester &&
                second->packages[0].requester->sequenceNumber == 127);
    }
}

} // namespace

int
main()
{
    TestSequencesAndRetry();
    TestSequenceWrap();
    TestMultiIntersectionIndependence();
    TestTtlAndEmptySuppression();
    TestSequencesNotInventedForBoundaryValues();

    std::cout << "SSEM_SEQUENCE_NUMBERS="
              << (failed == 0 ? "PASS" : "FAIL")
              << " passed=" << passed << " failed=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
