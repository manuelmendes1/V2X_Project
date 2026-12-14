#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <algorithm>
#include <array>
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

SremRequestCommand MakeCommand()
{
    SremRequestCommand command{};
    command.requestorStationId = 5001;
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

SremStatusView MakeOldStatus(const SremMessage& message)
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
    status.status = 4;
    status.timestamp = message.timestamp;
    status.statusSequence = 1;
    return status;
}

bool TestCancellationHoldAndIdReuse()
{
    SremTimingPolicy policy{};
    policy.retryInterval = std::chrono::milliseconds(500);
    policy.maxRetries = 2;
    policy.responseTimeout = std::chrono::milliseconds(5000);
    policy.contentTtl = std::chrono::milliseconds(60000);
    policy.cancelHold = std::chrono::milliseconds(2000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    std::array<bool, 256> idsSeen{};
    SremMessage original{};
    bool initialCreated = false;
    bool allIdsAllocated = true;

    for (unsigned index = 0; index < 256; ++index)
    {
        const auto decision = manager.Submit(MakeCommand());

        if (!ValidDecision(decision))
        {
            allIdsAllocated = false;
            break;
        }

        const auto id = decision.message->requests->front().requestId;

        if (idsSeen[id])
        {
            allIdsAllocated = false;
            break;
        }

        idsSeen[id] = true;

        if (index == 0)
        {
            original = *decision.message;
            initialCreated = true;
        }
    }

    bool passed = Check(
        allIdsAllocated &&
        initialCreated &&
        std::all_of(idsSeen.begin(), idsSeen.end(),
                    [](bool value) { return value; }),
        "ALL_256_REQUEST_IDS_ALLOCATED");

    if (!passed)
    {
        return false;
    }

    const SremRequestKey key = MakeKey(original);

    // Complete the original request transmission.
    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}),
        "ORIGINAL_TX_COMPLETED") && passed;

    // Create a protocol-level cancellation.
    const auto cancellation = manager.RequestCancellation(
        key, SremUtcTime{100, 2000});

    const bool cancellationCreated =
        cancellation.action == SremGenerationDecision::Action::Send &&
        cancellation.kind == SremTransmissionAction::Kind::Cancellation &&
        cancellation.message &&
        cancellation.message->sequenceNumber &&
        cancellation.message->requests &&
        cancellation.message->requests->front().requestType ==
            SremRequestType::PriorityCancellation;

    passed = Check(
        cancellationCreated,
        "PROTOCOL_CANCELLATION_CREATED") && passed;

    if (!cancellationCreated)
    {
        return false;
    }

    // Cancellation TX succeeds at t=1 second.
    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{1000000}),
        "CANCELLATION_TX_COMPLETED") && passed;

    // Hold expires at 3 seconds, measured from successful TX completion.
    manager.Tick(SremTimestamp{2999999});

    const auto lateDuringHold =
        manager.OnStatus(MakeOldStatus(original));

    passed = Check(
        !lateDuringHold.matched &&
        lateDuringHold.reason == "request_is_terminal",
        "LATE_STATUS_REJECTED_DURING_CANCEL_HOLD") && passed;

    const auto blocked = manager.Submit(MakeCommand());

    passed = Check(
        blocked.action == SremGenerationDecision::Action::Suppress &&
        blocked.reason == "request_id_exhausted",
        "CANCELLED_ID_NOT_REUSED_BEFORE_HOLD_EXPIRY") && passed;

    // Exact boundary.
    manager.Tick(SremTimestamp{3000000});

    const auto reused = manager.Submit(MakeCommand());

    const bool reusedCorrectly =
        ValidDecision(reused) &&
        reused.message->requests->front().requestId == 0 &&
        *reused.message->sequenceNumber == 2 &&
        reused.message->requests->front().requestType ==
            SremRequestType::PriorityRequest;

    passed = Check(
        reusedCorrectly,
        "CANCELLED_ID_REUSABLE_AT_EXACT_HOLD_BOUNDARY") && passed;

    if (!reusedCorrectly)
    {
        return false;
    }

    // The old response has sequence 0; the new request has sequence 2.
    const auto staleAfterReuse =
        manager.OnStatus(MakeOldStatus(original));

    passed = Check(
        !staleAfterReuse.matched &&
        staleAfterReuse.reason == "sequence_mismatch",
        "OLD_RESPONSE_REJECTED_AFTER_ID_REUSE") && passed;

    return passed;
}

} // namespace

int main()
{
    const bool passed = TestCancellationHoldAndIdReuse();

    std::cout << "SREM_CANCEL_HOLD="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
