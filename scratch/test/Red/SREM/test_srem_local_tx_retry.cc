#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/srem/runtime/srem_runtime.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace ns3;

namespace
{

bool
Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

SremRequestCommand
MakeCommand(std::uint32_t stationId)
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

bool
ValidDecision(const SremGenerationDecision& decision)
{
    return decision.action == SremGenerationDecision::Action::Send &&
           decision.message &&
           decision.message->sequenceNumber &&
           decision.message->requests &&
           decision.message->requests->size() == 1;
}

SremRequestKey
MakeKey(const SremMessage& message)
{
    const auto& package = message.requests->front();

    return {
        message.requestor.stationId,
        package.intersection.region,
        package.intersection.id,
        package.requestId
    };
}

struct Attempt
{
    std::shared_ptr<PacketContext> context;
    SremMessage message;
    std::shared_ptr<TxCompletion> completion;
};

struct ScheduledTask
{
    std::chrono::microseconds delay{0};
    SremRuntime::Task callback;
};

class Harness
{
public:
    explicit Harness(
        SremRequestManager& manager,
        SremLocalTxPolicy policy,
        bool completeInline = false,
        TxCompletionStatus inlineStatusValue = TxCompletionStatus::Success,
        bool senderAcceptedValue = true)
        : inlineCompletion(completeInline),
              inlineStatus(inlineStatusValue),
              senderAccepted(senderAcceptedValue),
          runtime(
              manager,
              policy,
              [this](
                  const SremRequestKey& key,
                  const SremMessage&,
                  std::uint32_t)
              {
                  auto context = std::make_shared<PacketContext>();
                  context->senderVehId = "srem-test-vehicle";
                  context->senderNodeId = 17;
                  context->senderStationId = key.requestorStationId;
                  context->simulationStep = 1;
                  context->timestamp =
                      static_cast<std::uint64_t>(now.count());
                  context->simulationTime =
                      static_cast<double>(now.count()) / 1000000.0;
                  return context;
              },
              [this](
                  const std::shared_ptr<PacketContext>& context,
                  const SremMessage& message,
                  const std::shared_ptr<TxCompletion>& completion)
              {
                  attempts.push_back({context, message, completion});

                  if (inlineCompletion)
                  {
                      completion->Complete({
                          this->inlineStatus,
                          now.count(),
                          this->inlineStatus == TxCompletionStatus::Success
                              ? "inline_success"
                              : "inline_failure"
                      });
                  }

                  return this->senderAccepted;
              },
              [this](
                  std::chrono::microseconds delay,
                  SremRuntime::Task callback)
              {
                  scheduled.push_back({
                      delay,
                      std::move(callback)
                  });
              },
              [this]()
              {
                  return now;
              })
    {
    }

    bool
    RunNextScheduled()
    {
        if (scheduled.empty())
        {
            return false;
        }

        ScheduledTask task = std::move(scheduled.front());
        scheduled.pop_front();

        now += task.delay;
        task.callback();
        return true;
    }

    bool
    Complete(
        std::size_t index,
        TxCompletionStatus status,
        std::int64_t completedAt,
        const std::string& reason)
    {
        if (index >= attempts.size())
        {
            return false;
        }

        return attempts[index].completion->Complete({
            status,
            completedAt,
            reason
        });
    }

    bool inlineCompletion{false};
    TxCompletionStatus inlineStatus{TxCompletionStatus::Success};
    bool senderAccepted{true};

    std::vector<Attempt> attempts;
    std::deque<ScheduledTask> scheduled;
    SremTimestamp now{0};
    SremRuntime runtime;
};

bool
TestFailureThenLocalSuccess()
{
    PacketIdManager::Instance().Reset();

    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7001));
    if (!ValidDecision(initial))
    {
        return Check(false, "RETRY_SUCCESS_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    Harness harness(
        manager,
        SremLocalTxPolicy{
            3,
            std::chrono::microseconds{10}
        });

    SremLocalTxResult terminal{};
    unsigned terminalCalls = 0;

    const bool dispatched = harness.runtime.Dispatch(
        key,
        *initial.message,
        SremTransmissionAction::Kind::Initial,
        [&](const SremLocalTxResult& result)
        {
            ++terminalCalls;
            terminal = result;
        });

    if (!Check(dispatched, "RUNTIME_ACCEPTS_INITIAL_TRANSMISSION"))
    {
        return false;
    }

    bool passed = Check(
        harness.attempts.size() == 1,
        "FIRST_LOCAL_ATTEMPT_STARTED");

    passed = Check(
        harness.Complete(
            0,
            TxCompletionStatus::Failure,
            100,
            "first_socket_failure"),
        "FIRST_LOCAL_FAILURE_COMPLETED") && passed;

    passed = Check(
        harness.scheduled.size() == 1 &&
        terminalCalls == 0,
        "LOCAL_FAILURE_SCHEDULES_RETRY_WITHOUT_TERMINAL_RESULT") &&
        passed;

    auto update = MakeCommand(7001);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto blockedUpdate = manager.Submit(update);

    passed = Check(
        blockedUpdate.action == SremGenerationDecision::Action::Suppress &&
        blockedUpdate.reason == "request_transmission_pending",
        "MANAGER_REMAINS_PENDING_DURING_LOCAL_RETRY") && passed;

    passed = Check(
        harness.RunNextScheduled() &&
        harness.attempts.size() == 2,
        "SECOND_LOCAL_ATTEMPT_STARTED") && passed;

    if (harness.attempts.size() != 2)
    {
        return false;
    }

    const auto& first = harness.attempts[0];
    const auto& second = harness.attempts[1];

    passed = Check(
        first.context != second.context &&
        first.context->packetId != 0 &&
        second.context->packetId != 0 &&
        first.context->packetId != second.context->packetId &&
        first.context->vehiclePacketId != 0 &&
        second.context->vehiclePacketId != 0 &&
        first.context->vehiclePacketId != second.context->vehiclePacketId &&
        first.context->sequenceId != 0 &&
        second.context->sequenceId != 0 &&
        first.context->sequenceId != second.context->sequenceId,
        "EACH_ATTEMPT_HAS_NEW_PACKET_CONTEXT_AND_IDENTIFIERS") && passed;

    passed = Check(
        first.message.requests->front().requestId ==
            second.message.requests->front().requestId &&
        first.message.sequenceNumber == second.message.sequenceNumber,
        "SREM_REQUEST_ID_AND_SEQUENCE_PRESERVED") && passed;

    passed = Check(
        harness.Complete(
            1,
            TxCompletionStatus::Success,
            120,
            "TX_COMPLETE"),
        "SECOND_LOCAL_ATTEMPT_SUCCEEDED") && passed;

    passed = Check(
        terminalCalls == 1 &&
        terminal.success &&
        terminal.attempts == 2 &&
        terminal.completedAt.count() == 120,
        "ONE_TERMINAL_SUCCESS_AFTER_LOCAL_RETRY") && passed;

    const auto updateAfterCompletion = manager.Submit(update);

    passed = Check(
        ValidDecision(updateAfterCompletion) &&
        *updateAfterCompletion.message->sequenceNumber == 1,
        "MANAGER_RELEASED_AFTER_TERMINAL_SUCCESS") && passed;

    return passed;
}

bool
TestLocalAttemptsExhausted()
{
    PacketIdManager::Instance().Reset();

    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7002));
    if (!ValidDecision(initial))
    {
        return Check(false, "EXHAUSTION_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    Harness harness(
        manager,
        SremLocalTxPolicy{
            2,
            std::chrono::microseconds{5}
        });

    SremLocalTxResult terminal{};
    unsigned terminalCalls = 0;

    if (!harness.runtime.Dispatch(
            key,
            *initial.message,
            SremTransmissionAction::Kind::Initial,
            [&](const SremLocalTxResult& result)
            {
                ++terminalCalls;
                terminal = result;
            }))
    {
        return Check(false, "RUNTIME_ACCEPTS_EXHAUSTION_TEST");
    }

    bool passed = Check(
        harness.Complete(
            0,
            TxCompletionStatus::Failure,
            100,
            "first_failure"),
        "EXHAUSTION_FIRST_FAILURE") ;

    passed = Check(
        harness.RunNextScheduled() &&
        harness.attempts.size() == 2,
        "EXHAUSTION_SECOND_ATTEMPT_STARTED") && passed;

    passed = Check(
        harness.Complete(
            1,
            TxCompletionStatus::Failure,
            110,
            "final_failure"),
        "EXHAUSTION_FINAL_FAILURE") && passed;

    passed = Check(
        harness.scheduled.empty() &&
        terminalCalls == 1 &&
        !terminal.success &&
        terminal.attempts == 2 &&
        terminal.reason == "final_failure",
        "LOCAL_ATTEMPT_EXHAUSTION_COMPLETES_ONCE") && passed;

    auto update = MakeCommand(7002);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto terminalUpdate = manager.Submit(update);

    passed = Check(
        terminalUpdate.action == SremGenerationDecision::Action::Suppress &&
        terminalUpdate.reason == "request_is_terminal",
        "MANAGER_RECEIVES_TERMINAL_LOCAL_FAILURE") && passed;

    return passed;
}

bool
TestInlineCompletion()
{
    PacketIdManager::Instance().Reset();

    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7003));
    if (!ValidDecision(initial))
    {
        return Check(false, "INLINE_INITIAL_REQUEST_CREATED");
    }

    Harness harness(
        manager,
        SremLocalTxPolicy{
            3,
            std::chrono::microseconds{10}
        },
        true);

    unsigned terminalCalls = 0;
    SremLocalTxResult terminal{};

    const bool dispatched = harness.runtime.Dispatch(
        MakeKey(*initial.message),
        *initial.message,
        SremTransmissionAction::Kind::Initial,
        [&](const SremLocalTxResult& result)
        {
            ++terminalCalls;
            terminal = result;
        });

    bool passed = Check(
        dispatched,
        "INLINE_COMPLETION_DISPATCH_ACCEPTED");

    passed = Check(
        harness.attempts.size() == 1 &&
        harness.attempts.front().completion->IsCompleted(),
        "INLINE_COMPLETION_CONSUMED_ON_FIRST_ATTEMPT") && passed;

    passed = Check(
        terminalCalls == 1 &&
        terminal.success &&
        terminal.attempts == 1 &&
        harness.scheduled.empty(),
        "INLINE_COMPLETION_DOES_NOT_DUPLICATE_OR_RETRY") && passed;

    return passed;
}

bool
TestInlineFailureWithRejectedSubmission()
{
    PacketIdManager::Instance().Reset();

    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7020));
    if (!ValidDecision(initial))
    {
        return Check(false, "INLINE_FAILURE_INITIAL_REQUEST_CREATED");
    }

    const SremRequestKey key = MakeKey(*initial.message);
    const std::uint8_t sequence = *initial.message->sequenceNumber;

    Harness harness(
        manager,
        SremLocalTxPolicy{
            2,
            std::chrono::microseconds{10}
        },
        true,
        TxCompletionStatus::Failure,
        false);

    unsigned terminalCalls = 0;
    SremLocalTxResult terminal{};

    const bool dispatched = harness.runtime.Dispatch(
        key,
        *initial.message,
        SremTransmissionAction::Kind::Initial,
        [&](const SremLocalTxResult& result)
        {
            ++terminalCalls;
            terminal = result;
        });

    bool passed = Check(
        dispatched,
        "INLINE_FAILURE_REJECTION_DISPATCH_ACCEPTED");

    passed = Check(
        harness.attempts.size() == 1 &&
            harness.attempts.front().completion->IsCompleted(),
        "INLINE_FAILURE_COMPLETION_CONSUMED") && passed;

    passed = Check(
        harness.scheduled.size() == 1 &&
            terminalCalls == 0,
        "INLINE_FAILURE_SCHEDULES_EXACTLY_ONE_LOCAL_RETRY") && passed;

    passed = Check(
        manager.HasPendingTransmission(
            key,
            SremTransmissionAction::Kind::Initial,
            sequence),
        "INLINE_FAILURE_PRESERVES_MANAGER_RESERVATION") && passed;

    const bool retryStarted = harness.RunNextScheduled();

    passed = Check(
        retryStarted && harness.attempts.size() == 2,
        "INLINE_FAILURE_SECOND_ATTEMPT_STARTED") && passed;

    passed = Check(
        harness.attempts.size() == 2 &&
            harness.attempts[1].completion->IsCompleted(),
        "INLINE_FAILURE_SECOND_COMPLETION_CONSUMED") && passed;

    passed = Check(
        terminalCalls == 1 &&
            !terminal.success &&
            terminal.attempts == 2 &&
            terminal.reason == "inline_failure" &&
            harness.scheduled.empty(),
        "INLINE_FAILURE_TERMINAL_RESULT_EXACTLY_ONCE") && passed;

    passed = Check(
        !manager.HasPendingTransmission(
            key,
            SremTransmissionAction::Kind::Initial,
            sequence),
        "INLINE_FAILURE_TERMINAL_COMPLETION_CONSUMES_RESERVATION") && passed;

    return passed;
}


bool
TestLocalRetriesDoNotConsumeProtocolRetryBudget()
{
    PacketIdManager::Instance().Reset();

    SremTimingPolicy timing{};
    timing.retryInterval = std::chrono::milliseconds{100};
    timing.maxRetries = 2;
    timing.responseTimeout = std::chrono::milliseconds{5000};
    timing.contentTtl = std::chrono::milliseconds{10000};

    SremRequestManager manager(timing);
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7004));
    if (!ValidDecision(initial))
    {
        return Check(false, "PROTOCOL_BUDGET_INITIAL_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    Harness harness(
        manager,
        SremLocalTxPolicy{
            3,
            std::chrono::microseconds{10}
        });

    if (!harness.runtime.Dispatch(
            key,
            *initial.message,
            SremTransmissionAction::Kind::Initial))
    {
        return Check(false, "PROTOCOL_BUDGET_INITIAL_DISPATCH");
    }

    if (!harness.Complete(
            0,
            TxCompletionStatus::Success,
            1000,
            "TX_COMPLETE"))
    {
        return Check(false, "PROTOCOL_BUDGET_INITIAL_TX_SUCCESS");
    }

    const auto firstRetry = manager.Advance(
        SremTimestamp{101000},
        SremUtcTime{100, 1500});

    if (firstRetry.size() != 1 ||
        firstRetry.front().kind != SremTransmissionAction::Kind::Retry ||
        !firstRetry.front().message)
    {
        return Check(false, "FIRST_PROTOCOL_RETRY_CREATED");
    }

    SremLocalTxResult retryResult{};
    unsigned retryTerminalCalls = 0;

    if (!harness.runtime.Dispatch(
            firstRetry.front().key,
            *firstRetry.front().message,
            firstRetry.front().kind,
            [&](const SremLocalTxResult& result)
            {
                ++retryTerminalCalls;
                retryResult = result;
            }))
    {
        return Check(false, "PROTOCOL_RETRY_LOCAL_DISPATCH");
    }

    bool passed = Check(
        harness.Complete(
            1,
            TxCompletionStatus::Failure,
            101010,
            "local_failure_1"),
        "PROTOCOL_RETRY_LOCAL_FAILURE_1") ;

    passed = Check(
        harness.RunNextScheduled(),
        "PROTOCOL_RETRY_LOCAL_RETRY_2_SCHEDULED") && passed;

    passed = Check(
        harness.Complete(
            2,
            TxCompletionStatus::Failure,
            101020,
            "local_failure_2"),
        "PROTOCOL_RETRY_LOCAL_FAILURE_2") && passed;

    passed = Check(
        harness.RunNextScheduled(),
        "PROTOCOL_RETRY_LOCAL_RETRY_3_SCHEDULED") && passed;

    passed = Check(
        harness.Complete(
            3,
            TxCompletionStatus::Success,
            101030,
            "TX_COMPLETE"),
        "PROTOCOL_RETRY_LOCAL_FINAL_SUCCESS") && passed;

    passed = Check(
        retryTerminalCalls == 1 &&
        retryResult.success &&
        retryResult.attempts == 3,
        "LOCAL_RETRIES_AGGREGATED_INTO_ONE_PROTOCOL_RESULT") && passed;

    const auto beforeNextProtocolRetry = manager.Advance(
        SremTimestamp{201029},
        SremUtcTime{100, 1600});

    passed = Check(
        beforeNextProtocolRetry.empty(),
        "LOCAL_RETRIES_DO_NOT_ADVANCE_PROTOCOL_TIMER") && passed;

    const auto secondProtocolRetry = manager.Advance(
        SremTimestamp{201030},
        SremUtcTime{100, 1600});

    passed = Check(
        secondProtocolRetry.size() == 1 &&
        secondProtocolRetry.front().retryNumber == 2,
        "NEXT_PROTOCOL_RETRY_NUMBER_IS_TWO") && passed;

    return passed;
}


bool
TestRuntimeDestructionDrainsOperations()
{
    bool passed = true;

    // ------------------------------------------------------------
    // Scenario A: Runtime destroyed while Access completion is pending.
    // ------------------------------------------------------------
    {
        PacketIdManager::Instance().Reset();

        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7005));

        if (!ValidDecision(initial))
        {
            return Check(false, "SHUTDOWN_PENDING_INITIAL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        std::vector<Attempt> attempts;
        std::deque<SremRuntime::Task> scheduled;
        SremTimestamp now{1000};

        unsigned terminalCalls = 0;
        SremLocalTxResult terminal{};

        auto runtime = std::make_unique<SremRuntime>(
            manager,
            SremLocalTxPolicy{
                3,
                std::chrono::microseconds{10}
            },
            [&key, &now](
                const SremRequestKey&,
                const SremMessage&,
                std::uint32_t)
            {
                auto context = std::make_shared<PacketContext>();
                context->senderVehId = "shutdown-pending";
                context->senderNodeId = 17;
                context->senderStationId = key.requestorStationId;
                context->timestamp =
                    static_cast<std::uint64_t>(now.count());
                return context;
            },
            [&attempts](
                const std::shared_ptr<PacketContext>& context,
                const SremMessage& message,
                const std::shared_ptr<TxCompletion>& completion)
            {
                attempts.push_back({context, message, completion});
                return true;
            },
            [&scheduled](
                std::chrono::microseconds,
                SremRuntime::Task task)
            {
                scheduled.push_back(std::move(task));
            },
            [&now]()
            {
                return now;
            });

        const bool dispatched = runtime->Dispatch(
            key,
            *initial.message,
            SremTransmissionAction::Kind::Initial,
            [&terminalCalls, &terminal](const SremLocalTxResult& result)
            {
                ++terminalCalls;
                terminal = result;
            });

        if (!dispatched || attempts.size() != 1)
        {
            return Check(false, "SHUTDOWN_PENDING_OPERATION_STARTED");
        }

        const auto lateCompletion = attempts.front().completion;

        runtime.reset();

        passed = Check(
            terminalCalls == 1 &&
            !terminal.success &&
            terminal.attempts == 1 &&
            terminal.reason == "srem_runtime_shutdown",
            "RUNTIME_DESTRUCTION_TERMINATES_PENDING_OPERATION") &&
            passed;

        // A transport callback may still arrive after Runtime destruction.
        const bool lateCompletionAccepted = lateCompletion->Complete({
            TxCompletionStatus::Success,
            2000,
            "late_transport_success"
        });

        passed = Check(
            lateCompletionAccepted,
            "LATE_TRANSPORT_CALLBACK_CAN_COMPLETE_ITS_OWN_HANDLE") &&
            passed;

        auto update = MakeCommand(7005);
        update.existingRequestId =
            initial.message->requests->front().requestId;
        update.intent.requestType =
            SremRequestType::PriorityRequestUpdate;

        const auto afterLateCompletion = manager.Submit(update);

        passed = Check(
            afterLateCompletion.action ==
                SremGenerationDecision::Action::Suppress &&
            afterLateCompletion.reason == "request_is_terminal" &&
            terminalCalls == 1 &&
            !terminal.success,
            "LATE_COMPLETION_CANNOT_RESURRECT_CLOSED_OPERATION") &&
            passed;
    }

    // ------------------------------------------------------------
    // Scenario B: Runtime destroyed while a local retry is scheduled.
    // ------------------------------------------------------------
    {
        PacketIdManager::Instance().Reset();

        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7006));

        if (!ValidDecision(initial))
        {
            return Check(false, "SHUTDOWN_SCHEDULED_INITIAL_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        std::vector<Attempt> attempts;
        std::deque<SremRuntime::Task> scheduled;
        SremTimestamp now{3000};

        unsigned terminalCalls = 0;
        SremLocalTxResult terminal{};

        auto runtime = std::make_unique<SremRuntime>(
            manager,
            SremLocalTxPolicy{
                3,
                std::chrono::microseconds{10}
            },
            [&key, &now](
                const SremRequestKey&,
                const SremMessage&,
                std::uint32_t)
            {
                auto context = std::make_shared<PacketContext>();
                context->senderVehId = "shutdown-scheduled";
                context->senderNodeId = 18;
                context->senderStationId = key.requestorStationId;
                context->timestamp =
                    static_cast<std::uint64_t>(now.count());
                return context;
            },
            [&attempts](
                const std::shared_ptr<PacketContext>& context,
                const SremMessage& message,
                const std::shared_ptr<TxCompletion>& completion)
            {
                attempts.push_back({context, message, completion});
                return true;
            },
            [&scheduled](
                std::chrono::microseconds,
                SremRuntime::Task task)
            {
                scheduled.push_back(std::move(task));
            },
            [&now]()
            {
                return now;
            });

        if (!runtime->Dispatch(
                key,
                *initial.message,
                SremTransmissionAction::Kind::Initial,
                [&terminalCalls, &terminal](const SremLocalTxResult& result)
                {
                    ++terminalCalls;
                    terminal = result;
                }))
        {
            return Check(false, "SHUTDOWN_SCHEDULED_OPERATION_STARTED");
        }

        if (attempts.size() != 1 ||
            !attempts.front().completion->Complete({
                TxCompletionStatus::Failure,
                now.count(),
                "first_attempt_failure"
            }))
        {
            return Check(false, "SHUTDOWN_LOCAL_FAILURE_RECORDED");
        }

        passed = Check(
            scheduled.size() == 1 &&
            terminalCalls == 0 &&
            attempts.size() == 1,
            "SHUTDOWN_LOCAL_RETRY_WAITING") && passed;

        runtime.reset();

        passed = Check(
            terminalCalls == 1 &&
            !terminal.success &&
            terminal.reason == "srem_runtime_shutdown",
            "SHUTDOWN_TERMINATES_SCHEDULED_OPERATION") && passed;

        if (!scheduled.empty())
        {
            auto delayedTask = std::move(scheduled.front());
            scheduled.pop_front();
            delayedTask();
        }

        passed = Check(
            attempts.size() == 1 &&
            terminalCalls == 1,
            "SCHEDULED_RETRY_IGNORED_AFTER_RUNTIME_DESTRUCTION") &&
            passed;

        auto update = MakeCommand(7006);
        update.existingRequestId =
            initial.message->requests->front().requestId;
        update.intent.requestType =
            SremRequestType::PriorityRequestUpdate;

        const auto afterShutdown = manager.Submit(update);

        passed = Check(
            afterShutdown.action ==
                SremGenerationDecision::Action::Suppress &&
            afterShutdown.reason == "request_is_terminal",
            "SCHEDULED_OPERATION_FAILURE_RECORDED_IN_MANAGER") &&
            passed;
    }

    return passed;
}


bool
TestManagerReservationAuthority()
{
    bool passed = true;

    // A completed transmission no longer owns a pending Manager reservation.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7010));

        if (!ValidDecision(initial))
        {
            return Check(false, "RESERVATION_NO_PENDING_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        if (!manager.OnTransmissionComplete(
                key, true, SremTimestamp{100}))
        {
            return Check(false, "RESERVATION_EXISTING_TX_COMPLETED");
        }

        Harness harness(
            manager,
            SremLocalTxPolicy{1, std::chrono::microseconds{0}});

        const bool dispatched = harness.runtime.Dispatch(
            key,
            *initial.message,
            SremTransmissionAction::Kind::Initial);

        passed = Check(
            !dispatched && harness.attempts.empty(),
            "RUNTIME_REJECTS_DISPATCH_WITHOUT_MANAGER_RESERVATION") &&
            passed;
    }

    // The Manager must reject a protocol sequence different from
    // the sequence held by its Initial reservation.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7013));

        if (!ValidDecision(initial))
        {
            return Check(false, "RESERVATION_SEQUENCE_REQUEST_CREATED");
        }

        if (!initial.message->sequenceNumber.has_value())
        {
            return Check(false, "RESERVATION_SEQUENCE_PRESENT");
        }

        SremMessage wrongSequence = *initial.message;
        wrongSequence.sequenceNumber =
            static_cast<std::uint8_t>(
                (*initial.message->sequenceNumber + 1U) & 0x7FU);

        Harness harness(
            manager,
            SremLocalTxPolicy{1, std::chrono::microseconds{0}});

        const bool dispatched = harness.runtime.Dispatch(
            MakeKey(*initial.message),
            wrongSequence,
            SremTransmissionAction::Kind::Initial);

        passed = Check(
            !dispatched && harness.attempts.empty(),
            "RUNTIME_REJECTS_MISMATCHED_MANAGER_RESERVATION_SEQUENCE") &&
            passed;
    }

    // The Manager has an Initial reservation, not a Retry reservation.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7011));

        if (!ValidDecision(initial))
        {
            return Check(false, "RESERVATION_KIND_REQUEST_CREATED");
        }

        Harness harness(
            manager,
            SremLocalTxPolicy{1, std::chrono::microseconds{0}});

        const bool dispatched = harness.runtime.Dispatch(
            MakeKey(*initial.message),
            *initial.message,
            SremTransmissionAction::Kind::Retry);

        passed = Check(
            !dispatched && harness.attempts.empty(),
            "RUNTIME_REJECTS_MISMATCHED_MANAGER_RESERVATION_KIND") &&
            passed;
    }

    // A Manager that rejects the completion must not produce an application
    // success result.
    {
        SremRequestManager manager;
        manager.Tick(SremTimestamp{0});

        const auto initial = manager.Submit(MakeCommand(7012));

        if (!ValidDecision(initial))
        {
            return Check(false, "RESERVATION_COMPLETION_REQUEST_CREATED");
        }

        const auto key = MakeKey(*initial.message);

        Harness harness(
            manager,
            SremLocalTxPolicy{1, std::chrono::microseconds{0}});

        unsigned terminalCalls = 0;
        SremLocalTxResult terminal{};

        if (!harness.runtime.Dispatch(
                key,
                *initial.message,
                SremTransmissionAction::Kind::Initial,
                [&](const SremLocalTxResult& result)
                {
                    ++terminalCalls;
                    terminal = result;
                }))
        {
            return Check(false, "RESERVATION_COMPLETION_DISPATCHED");
        }

        const bool externalCompletionConsumed =
            manager.OnTransmissionComplete(
                key, false, SremTimestamp{100});

        passed = Check(
            externalCompletionConsumed,
            "RESERVATION_EXTERNALLY_CONSUMED") && passed;

        passed = Check(
            harness.Complete(
                0,
                TxCompletionStatus::Success,
                200,
                "transport_success"),
            "RESERVATION_LATE_TRANSPORT_COMPLETION_RECEIVED") && passed;

        passed = Check(
            terminalCalls == 1 &&
            !terminal.success &&
            terminal.reason == "srem_manager_completion_rejected",
            "MANAGER_REJECTION_OVERRIDES_TRANSPORT_SUCCESS") && passed;
    }

    return passed;
}

bool
TestLocalFailurePathsAreTerminallyResolved()
{
    const auto validFactory =
        [](
            const SremRequestKey& key,
            const SremMessage&,
            std::uint32_t)
        {
            auto context = std::make_shared<PacketContext>();
            context->senderVehId = "srem-failure-test";
            context->senderNodeId = 19;
            context->senderStationId = key.requestorStationId;
            return context;
        };

    const auto runSingleFailure =
        [](
            std::uint32_t stationId,
            SremRuntime::ContextFactory factory,
            SremRuntime::AttemptSender sender,
            const std::string& expectedReason,
            const char* label)
        {
            SremRequestManager manager;
            manager.Tick(SremTimestamp{0});

            const auto initial = manager.Submit(MakeCommand(stationId));

            if (!ValidDecision(initial))
            {
                return Check(false, "FAILURE_PATH_REQUEST_CREATED");
            }

            unsigned terminalCalls = 0;
            SremLocalTxResult terminal{};

            SremRuntime runtime(
                manager,
                SremLocalTxPolicy{
                    1,
                    std::chrono::microseconds{0}
                },
                std::move(factory),
                std::move(sender),
                [](std::chrono::microseconds, SremRuntime::Task) {},
                []()
                {
                    return SremTimestamp{50};
                });

            const bool dispatched = runtime.Dispatch(
                MakeKey(*initial.message),
                *initial.message,
                SremTransmissionAction::Kind::Initial,
                [&](const SremLocalTxResult& result)
                {
                    ++terminalCalls;
                    terminal = result;
                });

            return Check(
                dispatched &&
                terminalCalls == 1 &&
                !terminal.success &&
                terminal.attempts == 1 &&
                terminal.reason == expectedReason,
                label);
        };

    bool passed = true;

    passed = runSingleFailure(
        7013,
        [](const SremRequestKey&, const SremMessage&, std::uint32_t)
            -> std::shared_ptr<PacketContext>
        {
            return {};
        },
        [](const std::shared_ptr<PacketContext>&,
           const SremMessage&,
           const std::shared_ptr<TxCompletion>&)
        {
            return true;
        },
        "srem_context_factory_failed",
        "NULL_CONTEXT_FACTORY_RESULT_RESOLVED") && passed;

    passed = runSingleFailure(
        7014,
        [](const SremRequestKey&, const SremMessage&, std::uint32_t)
            -> std::shared_ptr<PacketContext>
        {
            throw 1;
        },
        [](const std::shared_ptr<PacketContext>&,
           const SremMessage&,
           const std::shared_ptr<TxCompletion>&)
        {
            return true;
        },
        "srem_context_factory_exception",
        "CONTEXT_FACTORY_EXCEPTION_RESOLVED") && passed;

    passed = runSingleFailure(
        7015,
        [](const SremRequestKey& key, const SremMessage&, std::uint32_t)
        {
            auto context = std::make_shared<PacketContext>();
            context->senderVehId = "invalid-identity";
            context->senderStationId = key.requestorStationId + 1U;
            return context;
        },
        [](const std::shared_ptr<PacketContext>&,
           const SremMessage&,
           const std::shared_ptr<TxCompletion>&)
        {
            return true;
        },
        "srem_attempt_context_identity_invalid",
        "INVALID_CONTEXT_IDENTITY_RESOLVED") && passed;

    passed = runSingleFailure(
        7016,
        validFactory,
        [](const std::shared_ptr<PacketContext>&,
           const SremMessage&,
           const std::shared_ptr<TxCompletion>&)
        {
            // Reject without consuming the completion handle.
            return false;
        },
        "srem_attempt_submission_rejected",
        "SENDER_REJECTION_WITHOUT_CALLBACK_RESOLVED") && passed;

    return passed;
}

bool
TestSchedulerFailurePathsAreTerminallyResolved()
{
    const auto factory =
        [](
            const SremRequestKey& key,
            const SremMessage&,
            std::uint32_t)
        {
            auto context = std::make_shared<PacketContext>();
            context->senderVehId = "srem-scheduler-test";
            context->senderStationId = key.requestorStationId;
            context->senderNodeId = 20;
            return context;
        };

    const auto runSchedulerFailure =
        [&factory](
            std::uint32_t stationId,
            SremRuntime::ScheduleFunction schedule,
            const std::string& expectedReason,
            const char* label)
        {
            SremRequestManager manager;
            manager.Tick(SremTimestamp{0});

            const auto initial = manager.Submit(MakeCommand(stationId));

            if (!ValidDecision(initial))
            {
                return Check(false, "SCHEDULER_FAILURE_REQUEST_CREATED");
            }

            std::shared_ptr<TxCompletion> attemptCompletion;
            unsigned terminalCalls = 0;
            SremLocalTxResult terminal{};

            SremRuntime runtime(
                manager,
                SremLocalTxPolicy{
                    2,
                    std::chrono::microseconds{10}
                },
                factory,
                [&attemptCompletion](
                    const std::shared_ptr<PacketContext>&,
                    const SremMessage&,
                    const std::shared_ptr<TxCompletion>& completion)
                {
                    attemptCompletion = completion;
                    return true;
                },
                std::move(schedule),
                []()
                {
                    return SremTimestamp{70};
                });

            const bool dispatched = runtime.Dispatch(
                MakeKey(*initial.message),
                *initial.message,
                SremTransmissionAction::Kind::Initial,
                [&](const SremLocalTxResult& result)
                {
                    ++terminalCalls;
                    terminal = result;
                });

            if (!dispatched || !attemptCompletion)
            {
                return Check(false, "SCHEDULER_FAILURE_ATTEMPT_STARTED");
            }

            attemptCompletion->Complete({
                TxCompletionStatus::Failure,
                80,
                "local_attempt_failure"
            });

            return Check(
                terminalCalls == 1 &&
                !terminal.success &&
                terminal.reason == expectedReason,
                label);
        };

    bool passed = true;

    passed = runSchedulerFailure(
        7017,
        {},
        "srem_local_retry_scheduler_unavailable",
        "MISSING_SCHEDULER_RESOLVES_OPERATION") && passed;

    passed = runSchedulerFailure(
        7018,
        [](std::chrono::microseconds, SremRuntime::Task)
        {
            throw 1;
        },
        "srem_local_retry_schedule_failed",
        "SCHEDULER_EXCEPTION_RESOLVES_OPERATION") && passed;

    return passed;
}

bool
TestReentrantAndRepeatedShutdown()
{
    SremRequestManager manager;
    manager.Tick(SremTimestamp{0});

    const auto initial = manager.Submit(MakeCommand(7019));

    if (!ValidDecision(initial))
    {
        return Check(false, "REENTRANT_SHUTDOWN_REQUEST_CREATED");
    }

    const auto key = MakeKey(*initial.message);

    std::shared_ptr<TxCompletion> lateCompletion;
    unsigned terminalCalls = 0;
    SremLocalTxResult terminal{};

    auto runtime = std::make_unique<SremRuntime>(
        manager,
        SremLocalTxPolicy{
            2,
            std::chrono::microseconds{10}
        },
        [&key](
            const SremRequestKey&,
            const SremMessage&,
            std::uint32_t)
        {
            auto context = std::make_shared<PacketContext>();
            context->senderVehId = "srem-reentrant-shutdown";
            context->senderNodeId = 21;
            context->senderStationId = key.requestorStationId;
            return context;
        },
        [&lateCompletion](
            const std::shared_ptr<PacketContext>&,
            const SremMessage&,
            const std::shared_ptr<TxCompletion>& completion)
        {
            lateCompletion = completion;
            return true;
        },
        [](std::chrono::microseconds, SremRuntime::Task) {},
        []()
        {
            return SremTimestamp{90};
        });

    SremRuntime* runtimePointer = runtime.get();

    const bool dispatched = runtime->Dispatch(
        key,
        *initial.message,
        SremTransmissionAction::Kind::Initial,
        [&](const SremLocalTxResult& result)
        {
            ++terminalCalls;
            terminal = result;

            // Reenter shutdown from the terminal application callback.
            runtimePointer->Shutdown();
            runtimePointer->Shutdown();
        });

    if (!dispatched || !lateCompletion)
    {
        return Check(false, "REENTRANT_SHUTDOWN_OPERATION_STARTED");
    }

    runtime->Shutdown();
    runtime->Shutdown();

    bool passed = Check(
        terminalCalls == 1 &&
        !terminal.success &&
        terminal.reason == "srem_runtime_shutdown",
        "REENTRANT_AND_REPEATED_SHUTDOWN_COMPLETE_ONCE");

    const bool lateCompletionAccepted = lateCompletion->Complete({
        TxCompletionStatus::Success,
        100,
        "late_success"
    });

    passed = Check(
        lateCompletionAccepted && terminalCalls == 1 && !terminal.success,
        "REENTRANT_SHUTDOWN_IGNORES_LATE_COMPLETION") && passed;

    const bool dispatchAfterShutdown = runtime->Dispatch(
        key,
        *initial.message,
        SremTransmissionAction::Kind::Initial);

    passed = Check(
        !dispatchAfterShutdown,
        "DISPATCH_REJECTED_AFTER_REENTRANT_SHUTDOWN") && passed;

    auto update = MakeCommand(7019);
    update.existingRequestId =
        initial.message->requests->front().requestId;
    update.intent.requestType =
        SremRequestType::PriorityRequestUpdate;

    const auto afterShutdown = manager.Submit(update);

    passed = Check(
        afterShutdown.action == SremGenerationDecision::Action::Suppress &&
        afterShutdown.reason == "request_is_terminal",
        "REENTRANT_SHUTDOWN_TERMINAL_STATE_RECORDED") && passed;

    return passed;
}

} // namespace

int
main()
{
    bool passed = true;

    passed = TestFailureThenLocalSuccess() && passed;
    passed = TestLocalAttemptsExhausted() && passed;
    passed = TestInlineCompletion() && passed;
    passed = TestInlineFailureWithRejectedSubmission() && passed;
    passed = TestLocalRetriesDoNotConsumeProtocolRetryBudget() && passed;
    passed = TestRuntimeDestructionDrainsOperations() && passed;
    passed = TestManagerReservationAuthority() && passed;
    passed = TestLocalFailurePathsAreTerminallyResolved() && passed;
    passed = TestSchedulerFailurePathsAreTerminallyResolved() && passed;
    passed = TestReentrantAndRepeatedShutdown() && passed;

    std::cout << "SREM_LOCAL_TX_RETRY="
              << (passed ? "PASS" : "FAIL") << '\n';

    return passed ? 0 : 1;
}
