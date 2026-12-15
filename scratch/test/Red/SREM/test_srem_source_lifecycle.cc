#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/srem/source/srem_synthetic_source.h"

#include <cstdint>
#include <iostream>
#include <vector>

using namespace ns3;

namespace
{

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

SremRequestCommand MakeCommand(std::uint32_t stationId)
{
    SremRequestCommand command{};
    command.requestorStationId = stationId;
    command.role = 10;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = SremLaneAccess{2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 8000;
    command.timestamp = {100, 1000};
    return command;
}

bool TestSourceChronologicalStableConsumption()
{
    bool passed = true;

    std::vector<SremSyntheticSource::Event> events;
    events.push_back({SremTimestamp{20}, MakeCommand(202)});
    events.push_back({SremTimestamp{10}, MakeCommand(101)});
    events.push_back({SremTimestamp{10}, MakeCommand(102)});

    SremSyntheticSource source(events);

    const auto before = source.Poll(SremTimestamp{9});
    passed = Check(
        before.empty(),
        "SOURCE_NO_EVENT_BEFORE_FIRST_DEADLINE") && passed;

    const auto atTen = source.Poll(SremTimestamp{10});
    const bool twoAtTen =
        atTen.size() == 2 &&
        atTen[0].requestorStationId == 101 &&
        atTen[1].requestorStationId == 102;

    passed = Check(
        twoAtTen,
        "SOURCE_CHRONOLOGICAL_ORDER_AND_STABLE_TIES") && passed;

    const bool timestampPreserved =
        atTen.size() == 2 &&
        atTen[0].timestamp.minuteOfYear == 100 &&
        atTen[0].timestamp.dSecond == 1000;

    passed = Check(
        timestampPreserved,
        "SOURCE_PRESERVES_ITS_UTC_TIMESTAMP") && passed;

    const auto repeatedAtTen = source.Poll(SremTimestamp{10});
    passed = Check(
        repeatedAtTen.empty(),
        "SOURCE_EVENTS_CONSUMED_EXACTLY_ONCE") && passed;

    const auto beforeTwenty = source.Poll(SremTimestamp{19});
    passed = Check(
        beforeTwenty.empty(),
        "SOURCE_FUTURE_EVENT_NOT_EMITTED_EARLY") && passed;

    const auto atTwenty = source.Poll(SremTimestamp{20});
    passed = Check(
        atTwenty.size() == 1 &&
        atTwenty.front().requestorStationId == 202,
        "SOURCE_EVENT_EMITTED_AT_EXACT_DEADLINE") && passed;

    const auto afterAll = source.Poll(SremTimestamp{100});
    passed = Check(
        afterAll.empty(),
        "SOURCE_NO_REEMISSION_AFTER_COMPLETION") && passed;

    return passed;
}

bool TestInvalidNewSubmissionIsTransactional()
{
    SremRequestManager manager;

    auto invalid = MakeCommand(1001);
    invalid.timestamp.minuteOfYear = 527040;

    const auto rejected = manager.Submit(invalid);

    bool passed = Check(
        rejected.action == SremGenerationDecision::Action::Suppress &&
        !rejected.message &&
        rejected.reason == "invalid_srem_message",
        "INVALID_NEW_REQUEST_REJECTED") ;

    const auto accepted = manager.Submit(MakeCommand(1001));

    const bool acceptedShape =
        accepted.action == SremGenerationDecision::Action::Send &&
        accepted.message &&
        accepted.message->requests &&
        !accepted.message->requests->empty();

    passed = Check(
        acceptedShape,
        "VALID_REQUEST_ACCEPTED_AFTER_INVALID_REQUEST") && passed;

    if (!acceptedShape)
    {
        return false;
    }

    passed = Check(
        accepted.message->requests->front().requestId == 0,
        "INVALID_NEW_REQUEST_DOES_NOT_CONSUME_REQUEST_ID") && passed;

    return passed;
}

SremRequestKey MakeKey(const SremMessage& message);

bool TestInvalidUpdateIsTransactional()
{
    SremRequestManager manager;

    const auto initial = manager.Submit(MakeCommand(1002));

    const bool initialShape =
        initial.action == SremGenerationDecision::Action::Send &&
        initial.message &&
        initial.message->requests &&
        !initial.message->requests->empty();

    if (!initialShape)
    {
        return Check(false, "UPDATE_TEST_INITIAL_REQUEST_CREATED");
    }

    const std::uint8_t requestId =
        initial.message->requests->front().requestId;

    // This test exercises update validation, not pending-TX behaviour.
    if (!manager.OnTransmissionComplete(
            MakeKey(*initial.message), true, SremTimestamp{0}))
    {
        return Check(false, "UPDATE_TEST_INITIAL_TX_COMPLETED");
    }

    auto invalidUpdate = MakeCommand(1002);
    invalidUpdate.existingRequestId = requestId;
    invalidUpdate.intent.requestType =
        SremRequestType::PriorityRequestUpdate;
    invalidUpdate.timestamp.minuteOfYear = 527040;

    const auto rejected = manager.Submit(invalidUpdate);

    bool passed = Check(
        rejected.action == SremGenerationDecision::Action::Suppress &&
        !rejected.message &&
        rejected.reason == "invalid_srem_message",
        "INVALID_UPDATE_REJECTED") ;

    auto validUpdate = MakeCommand(1002);
    validUpdate.existingRequestId = requestId;
    validUpdate.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto accepted = manager.Submit(validUpdate);

    const bool acceptedShape =
        accepted.action == SremGenerationDecision::Action::Send &&
        accepted.message &&
        accepted.message->sequenceNumber &&
        accepted.message->requests &&
        !accepted.message->requests->empty();

    passed = Check(
        acceptedShape,
        "VALID_UPDATE_ACCEPTED_AFTER_INVALID_UPDATE") && passed;

    if (!acceptedShape)
    {
        return false;
    }

    passed = Check(
        *accepted.message->sequenceNumber == 1,
        "INVALID_UPDATE_DOES_NOT_CONSUME_SEQUENCE") && passed;

    passed = Check(
        accepted.message->requests->front().requestId == requestId,
        "UPDATE_PRESERVES_EXISTING_REQUEST_ID") && passed;

    return passed;
}


SremRequestKey MakeKey(const SremMessage& message)
{
    const auto& package = message.requests->front();

    return {
        message.requestor.stationId,
        package.intersection.region,
        package.intersection.id,
        package.requestId
    };
}

SremStatusView MakeStatus(
    const SremMessage& message,
    std::uint16_t status)
{
    const auto& package = message.requests->front();

    SremStatusView view{};
    view.region = package.intersection.region;
    view.intersectionId = package.intersection.id;
    view.requesterStationId = message.requestor.stationId;
    view.requestId = package.requestId;
    view.requestSequence = *message.sequenceNumber;
    view.role = message.requestor.role;
    view.inbound = package.inbound;
    view.outbound = package.outbound;
    view.durationMs = package.durationMs;
    view.status = status;
    view.timestamp = message.timestamp;
    view.statusSequence = 1;
    return view;
}


bool TestUpdateBlockedWhileInitialTransmissionPending()
{
    SremRequestManager manager;
    const auto initial = manager.Submit(MakeCommand(1003));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "PENDING_UPDATE_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    auto update = MakeCommand(1003);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto blocked = manager.Submit(update);

    bool passed = Check(
        blocked.action == SremGenerationDecision::Action::Suppress &&
        !blocked.message &&
        blocked.reason == "request_transmission_pending",
        "UPDATE_BLOCKED_WHILE_INITIAL_TX_PENDING");

    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}),
        "INITIAL_TX_COMPLETION_PRESERVED_AFTER_BLOCKED_UPDATE") &&
        passed;

    const auto accepted = manager.Submit(update);

    passed = Check(
        accepted.action == SremGenerationDecision::Action::Send &&
        accepted.message &&
        accepted.message->sequenceNumber &&
        *accepted.message->sequenceNumber == 1,
        "UPDATE_ACCEPTED_AFTER_INITIAL_TX_COMPLETION") && passed;

    return passed;
}

bool TestUpdateBlockedWhileRetryTransmissionPending()
{
    SremTimingPolicy policy{};
    policy.retryInterval = std::chrono::milliseconds(500);
    policy.maxRetries = 2;
    policy.responseTimeout = std::chrono::milliseconds(5000);
    policy.contentTtl = std::chrono::milliseconds(10000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(1004));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "PENDING_RETRY_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}))
    {
        return Check(false, "PENDING_RETRY_INITIAL_TX_COMPLETED");
    }

    const auto retries = manager.Advance(
        SremTimestamp{500000}, SremUtcTime{100, 1500});

    if (retries.size() != 1 ||
        retries.front().kind != SremTransmissionAction::Kind::Retry)
    {
        return Check(false, "PENDING_RETRY_ACTION_CREATED");
    }

    auto update = MakeCommand(1004);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto blocked = manager.Submit(update);

    bool passed = Check(
        blocked.action == SremGenerationDecision::Action::Suppress &&
        !blocked.message &&
        blocked.reason == "request_transmission_pending",
        "UPDATE_BLOCKED_WHILE_RETRY_TX_PENDING");

    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{500001}),
        "RETRY_TX_COMPLETION_PRESERVED_AFTER_BLOCKED_UPDATE") &&
        passed;

    const auto accepted = manager.Submit(update);

    passed = Check(
        accepted.action == SremGenerationDecision::Action::Send &&
        accepted.message &&
        accepted.message->sequenceNumber &&
        *accepted.message->sequenceNumber == 1,
        "UPDATE_ACCEPTED_AFTER_RETRY_TX_COMPLETION") && passed;

    return passed;
}

bool TestTtlBoundary()
{
    SremTimingPolicy policy{};
    policy.contentTtl = std::chrono::milliseconds(30);

    SremRequestManager manager(policy);

    const auto initial = manager.Submit(MakeCommand(2001));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "TTL_INITIAL_REQUEST_CREATED");
    }

    auto update = MakeCommand(2001);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    manager.Tick(SremTimestamp{29999});

    // Observe the active state without submitting an update.
    // A valid update would intentionally restart the content TTL.
    const auto beforeBoundary =
        manager.OnStatus(MakeStatus(*initial.message, 2));

    bool passed = Check(
        beforeBoundary.matched &&
        !beforeBoundary.terminal &&
        beforeBoundary.reason == "processing",
        "TTL_REQUEST_ACTIVE_BEFORE_BOUNDARY");

    manager.Tick(SremTimestamp{30000});

    const auto atBoundary = manager.Submit(update);

    passed = Check(
        atBoundary.action == SremGenerationDecision::Action::Suppress &&
        !atBoundary.message &&
        atBoundary.reason == "request_is_terminal",
        "TTL_REQUEST_EXPIRES_AT_EXACT_BOUNDARY") && passed;

    const auto lateStatus = manager.OnStatus(
        MakeStatus(*initial.message, 4));

    passed = Check(
        !lateStatus.matched &&
        lateStatus.reason == "request_is_terminal",
        "EXPIRED_REQUEST_IGNORES_LATE_STATUS") && passed;

    return passed;
}

bool TestRejectedRequestCannotBeReopened()
{
    SremRequestManager manager;

    const auto initial = manager.Submit(MakeCommand(2002));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "TERMINAL_TEST_REQUEST_CREATED");
    }

    const auto rejectedStatus = MakeStatus(*initial.message, 5);
    const auto rejected = manager.OnStatus(rejectedStatus);

    bool passed = Check(
        rejected.matched &&
        rejected.terminal &&
        rejected.reason == "rejected",
        "REJECTED_STATUS_ESTABLISHES_TERMINAL_STATE");

    const auto grantedStatus = MakeStatus(*initial.message, 4);
    const auto reopened = manager.OnStatus(grantedStatus);

    passed = Check(
        !reopened.matched &&
        reopened.reason == "request_is_terminal",
        "TERMINAL_REJECTED_REQUEST_CANNOT_BE_REOPENED") && passed;

    auto update = MakeCommand(2002);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto updateResult = manager.Submit(update);

    passed = Check(
        updateResult.action == SremGenerationDecision::Action::Suppress &&
        updateResult.reason == "request_is_terminal",
        "REJECTED_REQUEST_REMAINS_TERMINAL_FOR_UPDATE") && passed;

    return passed;
}

bool TestCancelRejectedRequest()
{
    SremRequestManager manager;

    const auto initial = manager.Submit(MakeCommand(2003));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "CANCEL_REJECTED_TEST_REQUEST_CREATED");
    }

    const auto status = MakeStatus(*initial.message, 5);
    const auto rejected = manager.OnStatus(status);

    if (!rejected.matched || !rejected.terminal)
    {
        return Check(false, "CANCEL_REJECTED_TEST_STATUS_ESTABLISHED");
    }

    const bool cancelled = manager.Cancel(MakeKey(*initial.message));

    return Check(
        !cancelled,
        "TERMINAL_REJECTED_REQUEST_CANNOT_BE_CANCELLED");
}

bool TestActiveCancellationIsIdempotent()
{
    SremRequestManager manager;

    const auto initial = manager.Submit(MakeCommand(2004));

    if (initial.action != SremGenerationDecision::Action::Send ||
        !initial.message)
    {
        return Check(false, "ACTIVE_CANCEL_TEST_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    // This test exercises local cancellation after successful initial TX.
    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}))
    {
        return Check(false, "ACTIVE_CANCEL_INITIAL_TX_COMPLETED");
    }

    const bool first = manager.Cancel(key);
    const bool second = manager.Cancel(key);

    bool passed = Check(
        first && !second,
        "ACTIVE_CANCELLATION_IS_IDEMPOTENT");

    auto update = MakeCommand(2004);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto afterCancel = manager.Submit(update);

    passed = Check(
        afterCancel.action == SremGenerationDecision::Action::Suppress &&
        afterCancel.reason == "request_is_terminal",
        "CANCELLED_REQUEST_CANNOT_BE_UPDATED") && passed;

    const auto lateStatus = manager.OnStatus(
        MakeStatus(*initial.message, 4));

    passed = Check(
        !lateStatus.matched &&
        lateStatus.reason == "request_is_terminal",
        "CANCELLED_REQUEST_IGNORES_LATE_STATUS") && passed;

    return passed;
}

} // namespace

int main()
{
    bool passed = true;

    passed = TestSourceChronologicalStableConsumption() && passed;
    passed = TestInvalidNewSubmissionIsTransactional() && passed;
    passed = TestInvalidUpdateIsTransactional() && passed;
    passed = TestUpdateBlockedWhileInitialTransmissionPending() && passed;
    passed = TestUpdateBlockedWhileRetryTransmissionPending() && passed;
    passed = TestTtlBoundary() && passed;
    passed = TestRejectedRequestCannotBeReopened() && passed;
    passed = TestCancelRejectedRequest() && passed;
    passed = TestActiveCancellationIsIdempotent() && passed;

    std::cout << "SREM_SOURCE_LIFECYCLE="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
