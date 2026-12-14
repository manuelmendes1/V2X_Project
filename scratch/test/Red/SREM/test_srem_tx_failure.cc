#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <chrono>
#include <cstdint>
#include <iostream>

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
    command.vehicleType = 5;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = SremLaneAccess{2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 8000;
    command.timestamp = {100, 1000};
    return command;
}

bool ValidDecision(const SremGenerationDecision& decision)
{
    return decision.action == SremGenerationDecision::Action::Send &&
           decision.message &&
           decision.message->sequenceNumber &&
           decision.message->requests &&
           decision.message->requests->size() == 1;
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
    std::uint16_t statusCode)
{
    const auto& package = message.requests->front();

    SremStatusView status{};
    status.region = package.intersection.region;
    status.intersectionId = package.intersection.id;
    status.requesterStationId = message.requestor.stationId;
    status.requestId = package.requestId;
    status.requestSequence = *message.sequenceNumber;
    status.role = message.requestor.role;
    status.inbound = package.inbound;
    status.outbound = package.outbound;
    status.durationMs = package.durationMs;
    status.status = statusCode;
    status.timestamp = message.timestamp;
    status.statusSequence = 1;
    return status;
}

bool TestFailedInitialTransmissionBecomesTerminal()
{
    bool passed = true;

    // Check terminal update protection.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(6001));

        if (!ValidDecision(initial))
        {
            return Check(false, "INITIAL_FAILURE_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        passed = Check(
            manager.OnTransmissionComplete(
                key, false, SremTimestamp{1000}),
            "INITIAL_TX_FAILURE_COMPLETION_CONSUMED") && passed;

        auto update = MakeCommand(6001);
        update.existingRequestId =
            initial.message->requests->front().requestId;
        update.intent.requestType =
            SremRequestType::PriorityRequestUpdate;

        const auto result = manager.Submit(update);

        passed = Check(
            result.action == SremGenerationDecision::Action::Suppress &&
            !result.message &&
            result.reason == "request_is_terminal",
            "FAILED_INITIAL_REQUEST_REJECTS_UPDATE") && passed;
    }

    // Check that an unsolicited status cannot resurrect the failed request.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(6002));

        if (!ValidDecision(initial))
        {
            return Check(false, "INITIAL_FAILURE_STATUS_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        manager.OnTransmissionComplete(
            key, false, SremTimestamp{1000});

        const auto result = manager.OnStatus(
            MakeStatus(*initial.message, 4));

        passed = Check(
            !result.matched &&
            result.reason == "request_is_terminal",
            "FAILED_INITIAL_REQUEST_REJECTS_LATE_STATUS") && passed;
    }

    // A locally failed initial request is not administratively cancellable.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(6003));

        if (!ValidDecision(initial))
        {
            return Check(false, "INITIAL_FAILURE_CANCEL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        manager.OnTransmissionComplete(
            key, false, SremTimestamp{1000});

        passed = Check(
            !manager.Cancel(key),
            "FAILED_INITIAL_REQUEST_REJECTS_LOCAL_CANCELLATION") &&
            passed;
    }

    return passed;
}

bool TestFailedUpdatePreservesCommittedRequest()
{
    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(6101));

    if (!ValidDecision(initial))
    {
        return Check(false, "UPDATE_ROLLBACK_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);
    const auto requestId =
        initial.message->requests->front().requestId;

    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{1000}))
    {
        return Check(false, "UPDATE_ROLLBACK_INITIAL_TX_COMPLETED");
    }

    auto update = MakeCommand(6101);
    update.existingRequestId = requestId;
    update.role = 11;
    update.vehicleType = 7;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;
    update.intent.inbound = SremLaneAccess{3};
    update.intent.outbound = SremLaneAccess{11};
    update.intent.durationMs = 9000;
    update.timestamp = {100, 2000};

    const auto updateDecision = manager.Submit(update);

    if (!ValidDecision(updateDecision))
    {
        return Check(false, "UPDATE_ROLLBACK_UPDATE_CREATED");
    }

    bool passed = Check(
        *updateDecision.message->sequenceNumber == 1 &&
        updateDecision.message->requests->front().requestId == requestId &&
        updateDecision.message->requests->front().inbound.lane == 3,
        "UPDATE_CANDIDATE_HAS_NEW_SEQUENCE_AND_CONTENT");

    passed = Check(
        manager.OnTransmissionComplete(
            key, false, SremTimestamp{2000}),
        "UPDATE_TX_FAILURE_COMPLETION_CONSUMED") && passed;

    // The old request must remain correlatable after failed update TX.
    const auto oldStatus = manager.OnStatus(
        MakeStatus(*initial.message, 2));

    passed = Check(
        oldStatus.matched &&
        oldStatus.reason == "processing",
        "FAILED_UPDATE_PRESERVES_OLD_REQUEST_CORRELATION") && passed;

    // The failed update must not consume sequence 1.
    auto nextUpdate = MakeCommand(6101);
    nextUpdate.existingRequestId = requestId;
    nextUpdate.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto nextDecision = manager.Submit(nextUpdate);

    passed = Check(
        ValidDecision(nextDecision) &&
        *nextDecision.message->sequenceNumber == 1 &&
        nextDecision.message->requests->front().requestId == requestId,
        "FAILED_UPDATE_DOES_NOT_CONSUME_SEQUENCE") && passed;

    return passed;
}


bool TestSuccessfulUpdateRestartsResponseLifecycle()
{
    SremTimingPolicy policy{};
    policy.retryInterval = std::chrono::milliseconds(100);
    policy.maxRetries = 2;
    policy.responseTimeout = std::chrono::milliseconds(200);
    policy.contentTtl = std::chrono::milliseconds(10000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(6251));

    if (!ValidDecision(initial))
    {
        return Check(false, "UPDATE_SUCCESS_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{1000000}))
    {
        return Check(false, "UPDATE_SUCCESS_INITIAL_TX_COMPLETED");
    }

    const auto initialStatus =
        manager.OnStatus(MakeStatus(*initial.message, 4));

    if (!initialStatus.matched ||
        initialStatus.reason != "granted")
    {
        return Check(false, "UPDATE_SUCCESS_INITIAL_REQUEST_GRANTED");
    }

    auto update = MakeCommand(6251);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.role = 11;
    update.vehicleType = 7;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;
    update.intent.inbound = SremLaneAccess{3};
    update.intent.outbound = SremLaneAccess{11};
    update.intent.durationMs = 9000;
    update.timestamp = {100, 2000};

    const auto updateDecision = manager.Submit(update);

    if (!ValidDecision(updateDecision))
    {
        return Check(false, "UPDATE_SUCCESS_CANDIDATE_CREATED");
    }

    bool passed = Check(
        *updateDecision.message->sequenceNumber == 1 &&
        updateDecision.message->requests->front().inbound.lane == 3,
        "UPDATE_SUCCESS_CANDIDATE_HAS_NEW_VERSION");

    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{1150000}),
        "UPDATE_SUCCESS_TX_COMPLETION_CONSUMED") && passed;

    const auto beforeRetryBoundary = manager.Advance(
        SremTimestamp{1249999},
        SremUtcTime{100, 1500});

    passed = Check(
        beforeRetryBoundary.empty(),
        "UPDATE_SUCCESS_RETRY_NOT_EARLY") && passed;

    const auto atRetryBoundary = manager.Advance(
        SremTimestamp{1250000},
        SremUtcTime{100, 1500});

    const bool retryUsesCommittedVersion =
        atRetryBoundary.size() == 1 &&
        atRetryBoundary.front().kind ==
            SremTransmissionAction::Kind::Retry &&
        atRetryBoundary.front().message &&
        atRetryBoundary.front().message->sequenceNumber &&
        *atRetryBoundary.front().message->sequenceNumber == 1 &&
        atRetryBoundary.front().message->requests &&
        atRetryBoundary.front().message->requests->front().inbound.lane == 3;

    passed = Check(
        retryUsesCommittedVersion,
        "UPDATE_SUCCESS_RESTARTS_PENDING_RESPONSE_LIFECYCLE") && passed;

    const auto staleStatus =
        manager.OnStatus(MakeStatus(*initial.message, 2));

    passed = Check(
        !staleStatus.matched &&
        staleStatus.reason == "sequence_mismatch",
        "UPDATE_SUCCESS_REJECTS_OLD_SEQUENCE_STATUS") && passed;

    return passed;
}

bool TestFailedInitialRequestIdRetentionAndReuse()
{
    SremTimingPolicy policy{};
    policy.txFailureHold = std::chrono::milliseconds(2000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    SremMessage firstFailedMessage{};
    bool allIdsAllocated = true;

    // Fill the complete 8-bit Request ID space with failed initial TX.
    for (std::uint16_t i = 0; i < 256; ++i)
    {
        const auto decision = manager.Submit(MakeCommand(6301));

        if (!ValidDecision(decision))
        {
            allIdsAllocated = false;
            break;
        }

        const auto requestId =
            decision.message->requests->front().requestId;

        if (requestId != static_cast<std::uint8_t>(i))
        {
            allIdsAllocated = false;
            break;
        }

        if (i == 0)
        {
            firstFailedMessage = *decision.message;
        }

        if (!manager.OnTransmissionComplete(
                MakeKey(*decision.message),
                false,
                SremTimestamp{1000}))
        {
            allIdsAllocated = false;
            break;
        }
    }

    bool passed = Check(
        allIdsAllocated,
        "FAILED_INITIAL_TX_OCCUPIES_ALL_REQUEST_IDS");

    if (!allIdsAllocated)
    {
        return false;
    }

    // One microsecond before the 2-second retention boundary.
    manager.Tick(SremTimestamp{2000999});

    const auto beforeHoldExpiry =
        manager.Submit(MakeCommand(6301));

    passed = Check(
        beforeHoldExpiry.action ==
            SremGenerationDecision::Action::Suppress &&
        !beforeHoldExpiry.message &&
        beforeHoldExpiry.reason == "request_id_exhausted",
        "FAILED_INITIAL_REQUEST_ID_NOT_REUSED_BEFORE_HOLD") && passed;

    // At the boundary, ID 0 becomes reusable.
    manager.Tick(SremTimestamp{2001000});

    const auto afterHoldExpiry =
        manager.Submit(MakeCommand(6301));

    const bool reusedWithNextSequence =
        ValidDecision(afterHoldExpiry) &&
        afterHoldExpiry.message->requests->front().requestId == 0 &&
        *afterHoldExpiry.message->sequenceNumber == 1;

    passed = Check(
        reusedWithNextSequence,
        "FAILED_INITIAL_REQUEST_ID_REUSED_AFTER_HOLD") && passed;

    if (reusedWithNextSequence)
    {
        const auto lateStatus =
            manager.OnStatus(MakeStatus(firstFailedMessage, 2));

        passed = Check(
            !lateStatus.matched &&
            lateStatus.reason == "sequence_mismatch",
            "REUSED_REQUEST_ID_REJECTS_OLD_SEQUENCE_STATUS") && passed;
    }

    return passed;
}

bool TestFailedProtocolRetryKeepsRequestActive()
{
    SremTimingPolicy policy{};
    policy.retryInterval = std::chrono::milliseconds(100);
    policy.maxRetries = 2;
    policy.responseTimeout = std::chrono::milliseconds(5000);
    policy.contentTtl = std::chrono::milliseconds(10000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(6201));

    if (!ValidDecision(initial))
    {
        return Check(false, "PROTOCOL_RETRY_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}))
    {
        return Check(false, "PROTOCOL_RETRY_INITIAL_TX_COMPLETED");
    }

    const auto retryActions = manager.Advance(
        SremTimestamp{100000}, SremUtcTime{100, 1500});

    if (retryActions.size() != 1 ||
        retryActions.front().kind != SremTransmissionAction::Kind::Retry)
    {
        return Check(false, "PROTOCOL_RETRY_ACTION_CREATED");
    }

    const bool retryFailureConsumed =
        manager.OnTransmissionComplete(
            key, false, SremTimestamp{110000});

    bool passed = Check(
        retryFailureConsumed,
        "PROTOCOL_RETRY_TX_FAILURE_CONSUMED");

    const auto status = manager.OnStatus(
        MakeStatus(*initial.message, 2));

    passed = Check(
        status.matched &&
        status.reason == "processing",
        "PROTOCOL_RETRY_FAILURE_DOES_NOT_TERMINALIZE_REQUEST") &&
        passed;

    return passed;
}

} // namespace

int main()
{
    bool passed = true;

    passed = TestFailedInitialTransmissionBecomesTerminal() && passed;
    passed = TestFailedUpdatePreservesCommittedRequest() && passed;
    passed = TestSuccessfulUpdateRestartsResponseLifecycle() && passed;
    passed = TestFailedInitialRequestIdRetentionAndReuse() && passed;
    passed = TestFailedProtocolRetryKeepsRequestActive() && passed;

    std::cout << "SREM_TX_FAILURE="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
