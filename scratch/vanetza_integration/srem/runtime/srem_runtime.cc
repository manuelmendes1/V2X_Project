#include "vanetza_integration/srem/runtime/srem_runtime.h"

#include <algorithm>
#include <exception>
#include <unordered_map>
#include <utility>
#include <vector>

#include "vanetza_integration/context/packet/packet_id_manager.h"

namespace ns3
{
namespace
{

bool
SameKey(const SremRequestKey& lhs, const SremRequestKey& rhs) noexcept
{
    return lhs.requestorStationId == rhs.requestorStationId &&
           lhs.region == rhs.region &&
           lhs.intersectionId == rhs.intersectionId &&
           lhs.requestId == rhs.requestId;
}

bool
MessageMatchesKey(
    const SremRequestKey& key,
    const SremMessage& message) noexcept
{
    if (!message.sequenceNumber ||
        !message.requests ||
        message.requests->size() != 1)
    {
        return false;
    }

    const auto& package = message.requests->front();

    return message.requestor.stationId == key.requestorStationId &&
           package.intersection.region == key.region &&
           package.intersection.id == key.intersectionId &&
           package.requestId == key.requestId;
}

std::int64_t
NonNegativeTime(std::int64_t value) noexcept
{
    return value < 0 ? 0 : value;
}

} // namespace

struct SremRuntime::State
{
    struct Operation
    {
        SremRequestKey key;
        SremMessage message;
        SremTransmissionAction::Kind kind{
            SremTransmissionAction::Kind::Initial};

        std::uint32_t attemptsStarted{0};
        std::vector<std::shared_ptr<PacketContext>> contexts;
        CompletionCallback callback;
    };

    SremRequestManager* manager{nullptr};
    bool closed{false};
    SremLocalTxPolicy policy;

    ContextFactory contextFactory;
    AttemptSender attemptSender;
    ScheduleFunction schedule;
    NowFunction now;

    std::unordered_map<std::uint64_t, Operation> operations;
    std::uint64_t nextOperationId{1};
};

SremRuntime::SremRuntime(
    SremRequestManager& manager,
    SremLocalTxPolicy policy,
    ContextFactory contextFactory,
    AttemptSender attemptSender,
    ScheduleFunction schedule,
    NowFunction now)
    : m_state(std::make_shared<State>())
{
    m_state->manager = &manager;
    m_state->policy = std::move(policy);
    m_state->contextFactory = std::move(contextFactory);
    m_state->attemptSender = std::move(attemptSender);
    m_state->schedule = std::move(schedule);
    m_state->now = std::move(now);
}

SremRuntime::~SremRuntime()
{
    Shutdown();
}

void
SremRuntime::Shutdown() noexcept
{
    // Detach the state before invoking external callbacks.
    auto state = std::move(m_state);

    if (!state || state->closed)
    {
        return;
    }

    state->closed = true;

    // Drain every operation while the Manager is still alive.
    while (!state->operations.empty())
    {
        const std::uint64_t operationId =
            state->operations.begin()->first;

        Finish(
            state,
            operationId,
            false,
            NowUs(state),
            "srem_runtime_shutdown");
    }

    state->manager = nullptr;
}

std::int64_t
SremRuntime::NowUs(const std::shared_ptr<State>& state) noexcept
{
    if (!state || !state->now)
    {
        return 0;
    }

    try
    {
        return NonNegativeTime(state->now().count());
    }
    catch (...)
    {
        return 0;
    }
}

bool
SremRuntime::Dispatch(
    const SremRequestKey& key,
    const SremMessage& message,
    SremTransmissionAction::Kind kind,
    CompletionCallback callback)
{
    const auto& state = m_state;

    if (!state ||
        state->closed ||
        !state->manager ||
        !state->contextFactory ||
        !state->attemptSender ||
        !state->now ||
        state->policy.maxAttempts == 0 ||
        !MessageMatchesKey(key, message) ||
        !message.sequenceNumber.has_value() ||
        !state->manager->HasPendingTransmission(
            key,
            kind,
            *message.sequenceNumber) ||
        state->nextOperationId == 0)
    {
        return false;
    }

    // Only one local transport operation may own a request key at a time.
    for (const auto& item : state->operations)
    {
        if (SameKey(item.second.key, key))
        {
            return false;
        }
    }

    const std::uint64_t operationId = state->nextOperationId++;

    State::Operation operation{};
    operation.key = key;
    operation.message = message;
    operation.kind = kind;
    operation.callback = std::move(callback);

    const auto inserted =
        state->operations.emplace(operationId, std::move(operation));

    if (!inserted.second)
    {
        return false;
    }

    StartAttempt(state, operationId);

    // A transport is allowed to complete inline before Dispatch returns.
    return true;
}

void
SremRuntime::StartAttempt(
    const std::shared_ptr<State>& state,
    std::uint64_t operationId)
{
    if (!state || state->closed)
    {
        return;
    }

    const auto found = state->operations.find(operationId);

    if (found == state->operations.end())
    {
        return;
    }

    if (found->second.attemptsStarted >= state->policy.maxAttempts)
    {
        Finish(
            state,
            operationId,
            false,
            NowUs(state),
            "srem_local_attempts_exhausted");
        return;
    }

    const SremRequestKey key = found->second.key;
    const SremMessage message = found->second.message;
    const std::uint32_t attemptNumber =
        ++found->second.attemptsStarted;

    std::shared_ptr<PacketContext> context;

    try
    {
        context = state->contextFactory(
            key,
            message,
            attemptNumber);
    }
    catch (...)
    {
        HandleAttemptCompletion(
            state,
            operationId,
            {
                TxCompletionStatus::Failure,
                NowUs(state),
                "srem_context_factory_exception"
            });
        return;
    }

    if (!context)
    {
        HandleAttemptCompletion(
            state,
            operationId,
            {
                TxCompletionStatus::Failure,
                NowUs(state),
                "srem_context_factory_failed"
            });
        return;
    }

    if (context->senderStationId == 0 ||
        context->senderStationId != key.requestorStationId ||
        context->senderVehId.empty())
    {
        HandleAttemptCompletion(
            state,
            operationId,
            {
                TxCompletionStatus::Failure,
                NowUs(state),
                "srem_attempt_context_identity_invalid"
            });
        return;
    }

    const auto operation = state->operations.find(operationId);

    if (operation == state->operations.end())
    {
        return;
    }

    // A fresh PacketContext is required for every physical attempt.
    const bool contextAlreadyUsed =
        std::any_of(
            operation->second.contexts.begin(),
            operation->second.contexts.end(),
            [&context](const std::shared_ptr<PacketContext>& previous)
            {
                return previous.get() == context.get();
            });

    if (contextAlreadyUsed)
    {
        HandleAttemptCompletion(
            state,
            operationId,
            {
                TxCompletionStatus::Failure,
                NowUs(state),
                "srem_packet_context_reused"
            });
        return;
    }

    const std::int64_t nowUs = NowUs(state);

    context->timestamp = static_cast<std::uint64_t>(nowUs);
    context->simulationTime =
        static_cast<double>(nowUs) / 1000000.0;

    // Packet IDs change between local attempts; SREM identity does not.
    auto& packetIds = PacketIdManager::Instance();

    context->packetId = packetIds.NextPacketId();
    context->vehiclePacketId =
        packetIds.NextVehiclePacketId(context->senderVehId);
    context->sequenceId =
        packetIds.NextSequenceId(
            context->senderVehId,
            PayloadType::SREM);

    operation->second.contexts.push_back(context);

    const std::weak_ptr<State> weakState{state};

    auto completion = std::make_shared<TxCompletion>(
        [weakState, operationId, context](
            const TxCompletionResult& result)
        {
            (void)context;

            const auto lockedState = weakState.lock();

            if (!lockedState || lockedState->closed)
            {
                return;
            }

            HandleAttemptCompletion(
                lockedState,
                operationId,
                result);
        });

    bool accepted = false;

    try
    {
        accepted = state->attemptSender(
            context,
            message,
            completion);
    }
    catch (...)
    {
        if (!completion->IsCompleted())
        {
            completion->Complete({
                TxCompletionStatus::Failure,
                NowUs(state),
                "srem_attempt_sender_exception"
            });
        }

        return;
    }

    // Service-level rejection may already have completed the handle inline.
    if (!accepted && !completion->IsCompleted())
    {
        completion->Complete({
            TxCompletionStatus::Failure,
            NowUs(state),
            "srem_attempt_submission_rejected"
        });
    }
}

void
SremRuntime::HandleAttemptCompletion(
    const std::shared_ptr<State>& state,
    std::uint64_t operationId,
    const TxCompletionResult& result)
{
    if (!state || state->closed)
    {
        return;
    }

    const auto found = state->operations.find(operationId);

    if (found == state->operations.end())
    {
        return;
    }

    const std::uint32_t attempts = found->second.attemptsStarted;

    if (result.status == TxCompletionStatus::Success)
    {
        Finish(
            state,
            operationId,
            true,
            result.completedAtSimUs,
            result.reason);
        return;
    }

    if (attempts >= state->policy.maxAttempts)
    {
        Finish(
            state,
            operationId,
            false,
            result.completedAtSimUs,
            result.reason.empty()
                ? "srem_local_attempts_exhausted"
                : result.reason);
        return;
    }

    if (!state->schedule)
    {
        Finish(
            state,
            operationId,
            false,
            NowUs(state),
            "srem_local_retry_scheduler_unavailable");
        return;
    }

    const auto delay =
        state->policy.retryDelay.count() < 0
            ? std::chrono::microseconds{0}
            : state->policy.retryDelay;

    try
    {
        const std::weak_ptr<State> weakState{state};

        state->schedule(
            delay,
            [weakState, operationId]()
            {
                const auto lockedState = weakState.lock();

                if (!lockedState || lockedState->closed)
                {
                    return;
                }

                StartAttempt(lockedState, operationId);
            });
    }
    catch (...)
    {
        Finish(
            state,
            operationId,
            false,
            NowUs(state),
            "srem_local_retry_schedule_failed");
    }
}

void
SremRuntime::Finish(
    const std::shared_ptr<State>& state,
    std::uint64_t operationId,
    bool success,
    std::int64_t completedAtSimUs,
    std::string reason)
{
    if (!state || !state->manager)
    {
        return;
    }

    const auto found = state->operations.find(operationId);

    if (found == state->operations.end())
    {
        return;
    }

    // Erase before invoking external callbacks to prevent reentrant finishing.
    State::Operation operation = std::move(found->second);
    state->operations.erase(found);

    const SremTimestamp completedAt{
        NonNegativeTime(completedAtSimUs)};

    const bool reservationStillPending =
        state->manager->HasPendingTransmission(
            operation.key,
            operation.kind,
            *operation.message.sequenceNumber);

    const bool managerConsumed =
        reservationStillPending &&
        state->manager->OnTransmissionComplete(
            operation.key,
            success,
            completedAt);

    // Reject stale transport completions and Manager state transitions
    // that no longer belong to this exact protocol transmission.
    if (!managerConsumed)
    {
        success = false;
        reason = "srem_manager_completion_rejected";
    }

SremLocalTxResult result{};
    result.key = operation.key;
    result.kind = operation.kind;
    result.success = success;
    result.attempts = operation.attemptsStarted;
    result.completedAt = completedAt;
    result.reason = std::move(reason);

    if (operation.callback)
    {
        try
        {
            operation.callback(result);
        }
        catch (...)
        {
            // Application callbacks cannot unwind through the transport path.
        }
    }
}

} // namespace ns3
