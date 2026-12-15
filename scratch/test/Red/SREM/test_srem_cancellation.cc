#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <type_traits>
#include <utility>

using namespace ns3;

namespace
{

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

template <typename T, typename = void>
struct HasRequestCancellation : std::false_type
{};

template <typename T>
struct HasRequestCancellation<
    T,
    std::void_t<decltype(
        std::declval<T&>().RequestCancellation(
            std::declval<const SremRequestKey&>(),
            std::declval<SremUtcTime>()))>>
    : std::true_type
{};

template <typename T, typename = void>
struct HasAdvance : std::false_type
{};

template <typename T>
struct HasAdvance<
    T,
    std::void_t<decltype(
        std::declval<T&>().Advance(
            std::declval<SremTimestamp>(),
            std::declval<SremUtcTime>()))>>
    : std::true_type
{};

template <typename T, typename = void>
struct HasTransmissionCompletion : std::false_type
{};

template <typename T>
struct HasTransmissionCompletion<
    T,
    std::void_t<decltype(
        std::declval<T&>().OnTransmissionComplete(
            std::declval<const SremRequestKey&>(),
            true,
            std::declval<SremTimestamp>()))>>
    : std::true_type
{};

[[maybe_unused]]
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

[[maybe_unused]]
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

[[maybe_unused]]
SremStatusView MakeGrantedStatus(const SremMessage& message)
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

[[maybe_unused]]
bool HasValidRequest(const SremGenerationDecision& decision)
{
    return decision.action == SremGenerationDecision::Action::Send &&
           decision.message &&
           decision.message->sequenceNumber &&
           decision.message->requests &&
           !decision.message->requests->empty();
}

template <typename Manager>
bool TestCancellationTransmission()
{
    bool passed = true;

    passed = Check(
        HasRequestCancellation<Manager>::value,
        "MANAGER_REQUEST_CANCELLATION_API") && passed;

    passed = Check(
        HasTransmissionCompletion<Manager>::value,
        "MANAGER_TX_COMPLETION_FEEDBACK_API") && passed;

    passed = Check(
        HasAdvance<Manager>::value,
        "MANAGER_ADVANCE_API") && passed;

    if constexpr (
        HasRequestCancellation<Manager>::value &&
        HasTransmissionCompletion<Manager>::value &&
        HasAdvance<Manager>::value)
    {
        SremTimingPolicy policy{};
        policy.retryInterval = std::chrono::milliseconds(500);
        policy.maxRetries = 2;
        policy.responseTimeout = std::chrono::milliseconds(5000);
        policy.contentTtl = std::chrono::milliseconds(10000);
        policy.cancelHold = std::chrono::milliseconds(2000);

        Manager manager(policy);
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(4001));

        if (!HasValidRequest(initial))
        {
            return Check(false, "CANCEL_INITIAL_REQUEST_CREATED");
        }

        const SremRequestKey key = MakeKey(*initial.message);
        const auto& originalPackage =
            initial.message->requests->front();

        const std::uint8_t originalId = originalPackage.requestId;
        const std::uint8_t originalSequence =
            *initial.message->sequenceNumber;

        const bool initialCompleted =
            manager.OnTransmissionComplete(
                key, true, SremTimestamp{0});

        if (!initialCompleted)
        {
            return Check(false, "CANCEL_INITIAL_TX_COMPLETED");
        }

        const auto cancellation = manager.RequestCancellation(
            key,
            SremUtcTime{100, 2000});

        using Kind = decltype(cancellation.kind);

        bool cancellationValid =
            cancellation.action == SremGenerationDecision::Action::Send &&
            cancellation.kind == Kind::Cancellation &&
            cancellation.message &&
            cancellation.message->sequenceNumber &&
            cancellation.message->requests &&
            cancellation.message->requests->size() == 1;

        if (cancellationValid)
        {
            const auto& message = *cancellation.message;
            const auto& package = message.requests->front();

            cancellationValid =
                package.requestType ==
                    SremRequestType::PriorityCancellation &&
                package.requestId == originalId &&
                *message.sequenceNumber ==
                    static_cast<std::uint8_t>(
                        (originalSequence + 1U) & 0x7FU) &&
                message.requestor.stationId == 4001 &&
                message.requestor.role == 10 &&
                message.requestor.vehicleType ==
                    initial.message->requestor.vehicleType &&
                message.timestamp.minuteOfYear == 100 &&
                message.timestamp.dSecond == 2000 &&
                package.intersection.id ==
                    originalPackage.intersection.id &&
                package.inbound.lane == originalPackage.inbound.lane;
        }

        passed = Check(
            cancellationValid,
            "CANCELLATION_MESSAGE_PRESERVES_IDENTITY_AND_INCREMENTS_SEQUENCE") &&
            passed;

        const auto duplicateCancellation = manager.RequestCancellation(
            key,
            SremUtcTime{100, 2100});

        passed = Check(
            duplicateCancellation.action ==
                SremGenerationDecision::Action::Suppress,
            "DUPLICATE_CANCELLATION_REQUEST_REJECTED") && passed;

        const auto update = [&]() {
            auto command = MakeCommand(4001);
            command.existingRequestId = originalId;
            command.intent.requestType =
                SremRequestType::PriorityRequestUpdate;
            return manager.Submit(command);
        };

        const auto updateWhilePending = update();

        passed = Check(
            updateWhilePending.action ==
                SremGenerationDecision::Action::Suppress,
            "UPDATE_BLOCKED_WHILE_CANCELLATION_PENDING") && passed;

        const auto lateStatus =
            manager.OnStatus(MakeGrantedStatus(*initial.message));

        passed = Check(
            !lateStatus.matched,
            "STATUS_BLOCKED_WHILE_CANCELLATION_PENDING") && passed;

        const auto retryActions = manager.Advance(
            SremTimestamp{1000000},
            SremUtcTime{100, 3000});

        passed = Check(
            retryActions.empty(),
            "NO_RETRY_DURING_CANCELLATION_PENDING") && passed;

        const bool completed =
            manager.OnTransmissionComplete(
                key, true, SremTimestamp{1000});

        passed = Check(
            completed,
            "CANCELLATION_TX_SUCCESS_RECORDED") && passed;

        passed = Check(
            !manager.OnTransmissionComplete(
                key, true, SremTimestamp{1000}),
            "DUPLICATE_CANCELLATION_COMPLETION_REJECTED") && passed;

        const auto afterCancellation = update();

        passed = Check(
            afterCancellation.action ==
                SremGenerationDecision::Action::Suppress &&
            afterCancellation.reason == "request_is_terminal",
            "SUCCESSFUL_CANCELLATION_ESTABLISHES_TERMINAL_STATE") &&
            passed;

        const auto postCancellationStatus =
            manager.OnStatus(MakeGrantedStatus(*initial.message));

        passed = Check(
            !postCancellationStatus.matched &&
            postCancellationStatus.reason == "request_is_terminal",
            "LATE_STATUS_AFTER_CANCELLATION_REJECTED") && passed;
    }
    else
    {
        passed = Check(
            false,
            "CANCELLATION_TRANSMISSION_BEHAVIOUR_NOT_AVAILABLE") && passed;
    }

    return passed;
}

template <typename Manager>
bool TestFailedCancellationRestoresRequest()
{
    if constexpr (
        HasRequestCancellation<Manager>::value &&
        HasTransmissionCompletion<Manager>::value)
    {
        Manager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(4002));

        if (!HasValidRequest(initial))
        {
            return Check(false, "FAILED_CANCEL_INITIAL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);
        const auto originalId =
            initial.message->requests->front().requestId;

        if (!manager.OnTransmissionComplete(
                key, true, SremTimestamp{0}))
        {
            return Check(false, "FAILED_CANCEL_INITIAL_TX_COMPLETED");
        }

        const auto cancellation = manager.RequestCancellation(
            key, SremUtcTime{100, 3000});

        if (cancellation.action !=
                SremGenerationDecision::Action::Send ||
            !cancellation.message)
        {
            return Check(false, "FAILED_CANCEL_ACTION_CREATED");
        }

        const bool failureConsumed =
            manager.OnTransmissionComplete(
                key, false, SremTimestamp{1000});

        bool passed = Check(
            failureConsumed,
            "CANCELLATION_TX_FAILURE_RECORDED") ;

        const bool duplicateFailure =
            manager.OnTransmissionComplete(
                key, false, SremTimestamp{1000});

        passed = Check(
            !duplicateFailure,
            "DUPLICATE_CANCELLATION_FAILURE_REJECTED") && passed;

        auto update = MakeCommand(4002);
        update.existingRequestId = originalId;
        update.intent.requestType =
            SremRequestType::PriorityRequestUpdate;

        const auto restored = manager.Submit(update);

        const bool restoredCorrectly =
            restored.action == SremGenerationDecision::Action::Send &&
            restored.message &&
            restored.message->sequenceNumber &&
            *restored.message->sequenceNumber == 1 &&
            restored.message->requests &&
            restored.message->requests->size() == 1 &&
            restored.message->requests->front().requestId == originalId &&
            restored.message->requests->front().requestType ==
                SremRequestType::PriorityRequestUpdate;

        passed = Check(
            restoredCorrectly,
            "FAILED_CANCELLATION_RESTORES_PREVIOUS_REQUEST_STATE") &&
            passed;

        return passed;
    }
    else
    {
        return Check(
            false,
            "FAILED_CANCELLATION_ROLLBACK_NOT_AVAILABLE");
    }
}


bool TestLocalCancellationBlockedWhileInitialTransmissionPending()
{
    SremRequestManager manager;
    const auto initial = manager.Submit(MakeCommand(4003));

    if (!HasValidRequest(initial))
    {
        return Check(false, "LOCAL_CANCEL_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    bool passed = Check(
        !manager.Cancel(key),
        "LOCAL_CANCEL_BLOCKED_WHILE_INITIAL_TX_PENDING");

    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}),
        "LOCAL_CANCEL_INITIAL_TX_COMPLETION_PRESERVED") && passed;

    passed = Check(
        manager.Cancel(key),
        "LOCAL_CANCEL_ACCEPTED_AFTER_INITIAL_TX_COMPLETION") && passed;

    return passed;
}

bool TestLocalCancellationBlockedWhileRetryTransmissionPending()
{
    SremTimingPolicy policy{};
    policy.retryInterval = std::chrono::milliseconds(500);
    policy.maxRetries = 2;
    policy.responseTimeout = std::chrono::milliseconds(5000);
    policy.contentTtl = std::chrono::milliseconds(10000);

    SremRequestManager manager(policy);
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(4004));

    if (!HasValidRequest(initial))
    {
        return Check(false, "LOCAL_CANCEL_RETRY_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    if (!manager.OnTransmissionComplete(
            key, true, SremTimestamp{0}))
    {
        return Check(false, "LOCAL_CANCEL_RETRY_INITIAL_TX_COMPLETED");
    }

    const auto actions = manager.Advance(
        SremTimestamp{500000}, SremUtcTime{100, 1500});

    if (actions.size() != 1 ||
        actions.front().kind != SremTransmissionAction::Kind::Retry)
    {
        return Check(false, "LOCAL_CANCEL_RETRY_ACTION_CREATED");
    }

    bool passed = Check(
        !manager.Cancel(key),
        "LOCAL_CANCEL_BLOCKED_WHILE_RETRY_TX_PENDING");

    passed = Check(
        manager.OnTransmissionComplete(
            key, true, SremTimestamp{500001}),
        "LOCAL_CANCEL_RETRY_TX_COMPLETION_PRESERVED") && passed;

    passed = Check(
        manager.Cancel(key),
        "LOCAL_CANCEL_ACCEPTED_AFTER_RETRY_TX_COMPLETION") && passed;

    return passed;
}

} // namespace

int main()
{
    bool passed = true;

    passed =
        TestCancellationTransmission<SremRequestManager>() && passed;

    passed =
        TestFailedCancellationRestoresRequest<SremRequestManager>() &&
        passed;

    passed = TestLocalCancellationBlockedWhileInitialTransmissionPending() && passed;
    passed = TestLocalCancellationBlockedWhileRetryTransmissionPending() && passed;

    std::cout << "SREM_CANCELLATION="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
