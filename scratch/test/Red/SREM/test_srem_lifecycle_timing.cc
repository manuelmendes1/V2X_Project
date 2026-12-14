#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <type_traits>
#include <utility>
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

[[maybe_unused]] SremRequestKey MakeKey(const SremMessage& message)
{
    const auto& package = message.requests->front();

    return {
        message.requestor.stationId,
        package.intersection.region,
        package.intersection.id,
        package.requestId
    };
}

[[maybe_unused]] SremStatusView MakeGrantedStatus(const SremMessage& message)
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

[[maybe_unused]] bool HasValidRequest(const SremGenerationDecision& decision)
{
    return decision.action == SremGenerationDecision::Action::Send &&
           decision.message &&
           decision.message->sequenceNumber &&
           decision.message->requests &&
           !decision.message->requests->empty();
}

template <typename Manager>
bool TestRetryAndResponseTimeout()
{
    bool passed = true;

    passed = Check(
        HasAdvance<Manager>::value,
        "MANAGER_ADVANCE_API") && passed;

    passed = Check(
        HasTransmissionCompletion<Manager>::value,
        "MANAGER_TX_COMPLETION_FEEDBACK_API") && passed;

    if constexpr (
        HasAdvance<Manager>::value &&
        HasTransmissionCompletion<Manager>::value)
    {
        SremTimingPolicy policy{};
        policy.retryInterval = std::chrono::milliseconds(500);
        policy.maxRetries = 2;
        policy.responseTimeout = std::chrono::milliseconds(2500);
        policy.contentTtl = std::chrono::milliseconds(10000);

        Manager manager(policy);
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(3001));

        if (!HasValidRequest(initial))
        {
            return Check(false, "RETRY_INITIAL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);
        const auto originalId =
            initial.message->requests->front().requestId;
        const auto originalSequence =
            *initial.message->sequenceNumber;
        const auto originalType =
            initial.message->requests->front().requestType;

        // A pending initial transmission must not be retried.
        auto actions = manager.Advance(
            SremTimestamp{500000},
            SremUtcTime{100, 1500});

        passed = Check(
            actions.empty(),
            "NO_RETRY_BEFORE_INITIAL_TX_COMPLETION") && passed;

        // The response timer starts at successful TX completion.
        const bool initialCompleted =
            static_cast<bool>(
                manager.OnTransmissionComplete(
                    key,
                    true,
                    SremTimestamp{500000}));

        passed = Check(
            initialCompleted,
            "INITIAL_TX_COMPLETION_RECORDED") && passed;

        const bool duplicateInitialCompletion =
            static_cast<bool>(
                manager.OnTransmissionComplete(
                    key,
                    true,
                    SremTimestamp{500000}));

        passed = Check(
            !duplicateInitialCompletion,
            "DUPLICATE_INITIAL_TX_COMPLETION_REJECTED") && passed;

        actions = manager.Advance(
            SremTimestamp{999999},
            SremUtcTime{100, 1999});

        passed = Check(
            actions.empty(),
            "NO_RETRY_BEFORE_RETRY_INTERVAL") && passed;

        // First retry is due exactly 500 ms after initial TX completion.
        actions = manager.Advance(
            SremTimestamp{1000000},
            SremUtcTime{100, 2000});

        bool firstRetryValid = actions.size() == 1;

        if (firstRetryValid)
        {
            const auto& retry = actions.front();
            using Kind = decltype(retry.kind);

            firstRetryValid =
                retry.action == SremGenerationDecision::Action::Send &&
                retry.kind == Kind::Retry &&
                retry.message &&
                retry.message->sequenceNumber &&
                retry.message->requests &&
                retry.message->requests->size() == 1;

            if (firstRetryValid)
            {
                const auto& package = retry.message->requests->front();

                firstRetryValid =
                    package.requestId == originalId &&
                    *retry.message->sequenceNumber == originalSequence &&
                    package.requestType == originalType &&
                    retry.message->timestamp.minuteOfYear == 100 &&
                    retry.message->timestamp.dSecond == 2000;
            }
        }

        passed = Check(
            firstRetryValid,
            "FIRST_RETRY_PRESERVES_ID_SEQUENCE_AND_UPDATES_UTC") &&
            passed;

        // The retry must remain pending until its completion callback.
        const auto repeated = manager.Advance(
            SremTimestamp{1000000},
            SremUtcTime{100, 2000});

        passed = Check(
            repeated.empty(),
            "PENDING_RETRY_NOT_EMITTED_TWICE") && passed;

        const bool retryOneCompleted =
            static_cast<bool>(
                manager.OnTransmissionComplete(
                    key,
                    true,
                    SremTimestamp{1000000}));

        passed = Check(
            retryOneCompleted,
            "FIRST_RETRY_TX_COMPLETION_RECORDED") && passed;

        // Second retry.
        actions = manager.Advance(
            SremTimestamp{1500000},
            SremUtcTime{100, 2500});

        bool secondRetryValid = actions.size() == 1;

        if (secondRetryValid)
        {
            const auto& retry = actions.front();
            using Kind = decltype(retry.kind);

            secondRetryValid =
                retry.kind == Kind::Retry &&
                retry.message &&
                retry.message->requests &&
                retry.message->requests->size() == 1 &&
                retry.message->requests->front().requestId == originalId &&
                retry.message->sequenceNumber &&
                *retry.message->sequenceNumber == originalSequence &&
                retry.message->timestamp.dSecond == 2500;
        }

        passed = Check(
            secondRetryValid,
            "SECOND_RETRY_EMITTED") && passed;

        const bool retryTwoCompleted =
            static_cast<bool>(
                manager.OnTransmissionComplete(
                    key,
                    true,
                    SremTimestamp{1500000}));

        passed = Check(
            retryTwoCompleted,
            "SECOND_RETRY_TX_COMPLETION_RECORDED") && passed;

        // maxRetries=2 means no third retransmission.
        actions = manager.Advance(
            SremTimestamp{2000000},
            SremUtcTime{100, 3000});

        passed = Check(
            actions.empty(),
            "MAX_RETRIES_LIMIT_ENFORCED") && passed;

        actions = manager.Advance(
            SremTimestamp{2999999},
            SremUtcTime{100, 3999});

        passed = Check(
            actions.empty(),
            "REQUEST_REMAINS_PENDING_BEFORE_RESPONSE_TIMEOUT") &&
            passed;

        // Timeout is exactly 2500 ms after first successful TX.
        actions = manager.Advance(
            SremTimestamp{3000000},
            SremUtcTime{100, 4000});

        passed = Check(
            actions.empty(),
            "RESPONSE_TIMEOUT_DOES_NOT_EMIT_RETRY") && passed;

        auto update = MakeCommand(3001);
        update.existingRequestId = originalId;
        update.intent.requestType =
            SremRequestType::PriorityRequestUpdate;

        const auto afterTimeout = manager.Submit(update);

        passed = Check(
            afterTimeout.action == SremGenerationDecision::Action::Suppress &&
            !afterTimeout.message &&
            afterTimeout.reason == "request_is_terminal",
            "RESPONSE_TIMEOUT_ESTABLISHES_TERMINAL_STATE") && passed;

        const auto lateStatus =
            manager.OnStatus(MakeGrantedStatus(*initial.message));

        passed = Check(
            !lateStatus.matched &&
            lateStatus.reason == "request_is_terminal",
            "LATE_STATUS_AFTER_RESPONSE_TIMEOUT_REJECTED") && passed;
    }
    else
    {
        Check(false, "RETRY_AND_TIMEOUT_BEHAVIOUR_NOT_YET_AVAILABLE");
        passed = false;
    }

    return passed;
}

template <typename Manager>
bool TestGrantedRequestStopsRetry()
{
    if constexpr (
        HasAdvance<Manager>::value &&
        HasTransmissionCompletion<Manager>::value)
    {
        SremTimingPolicy policy{};
        policy.retryInterval = std::chrono::milliseconds(500);
        policy.maxRetries = 3;
        policy.responseTimeout = std::chrono::milliseconds(5000);
        policy.contentTtl = std::chrono::milliseconds(10000);

        Manager manager(policy);
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(3002));

        if (!HasValidRequest(initial))
        {
            return Check(false, "GRANTED_TEST_INITIAL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        const bool completed =
            static_cast<bool>(
                manager.OnTransmissionComplete(
                    key,
                    true,
                    SremTimestamp{0}));

        if (!completed)
        {
            return Check(false, "GRANTED_TEST_INITIAL_TX_COMPLETED");
        }

        const auto granted =
            manager.OnStatus(MakeGrantedStatus(*initial.message));

        bool passed = Check(
            granted.matched &&
            !granted.terminal &&
            granted.reason == "granted",
            "GRANTED_STATUS_ACCEPTED") ;

        const auto actions = manager.Advance(
            SremTimestamp{500000},
            SremUtcTime{100, 1500});

        passed = Check(
            actions.empty(),
            "ACTIVE_ACCEPTED_REQUEST_DOES_NOT_RETRY") && passed;

        return passed;
    }
    else
    {
        return Check(
            false,
            "GRANTED_RETRY_STOP_BEHAVIOUR_NOT_YET_AVAILABLE");
    }
}

} // namespace

int main()
{
    bool passed = true;

    passed = TestRetryAndResponseTimeout<SremRequestManager>() && passed;
    passed = TestGrantedRequestStopsRetry<SremRequestManager>() && passed;

    std::cout << "SREM_LIFECYCLE_TIMING="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
