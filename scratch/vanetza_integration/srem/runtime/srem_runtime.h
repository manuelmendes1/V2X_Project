#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/srem/runtime/srem_local_tx_policy.h"

namespace ns3
{

struct SremLocalTxResult
{
    SremRequestKey key;
    SremTransmissionAction::Kind kind{
        SremTransmissionAction::Kind::Initial};
    bool success{false};
    std::uint32_t attempts{0};
    SremTimestamp completedAt{0};
    std::string reason;
};

class SremRuntime
{
public:
    using Task = std::function<void()>;

    using ContextFactory = std::function<
        std::shared_ptr<PacketContext>(
            const SremRequestKey&,
            const SremMessage&,
            std::uint32_t)>;

    using AttemptSender = std::function<bool(
        const std::shared_ptr<PacketContext>&,
        const SremMessage&,
        const std::shared_ptr<TxCompletion>&)>;

    using ScheduleFunction = std::function<void(
        std::chrono::microseconds,
        Task)>;

    using NowFunction = std::function<SremTimestamp()>;

    using CompletionCallback =
        std::function<void(const SremLocalTxResult&)>;

    SremRuntime(
        SremRequestManager& manager,
        SremLocalTxPolicy policy,
        ContextFactory contextFactory,
        AttemptSender attemptSender,
        ScheduleFunction schedule,
        NowFunction now);

    ~SremRuntime();

    SremRuntime(const SremRuntime&) = delete;
    SremRuntime& operator=(const SremRuntime&) = delete;
    SremRuntime(SremRuntime&&) = delete;
    SremRuntime& operator=(SremRuntime&&) = delete;

    void Shutdown() noexcept;

    bool Dispatch(
            const SremRequestKey& key,
        const SremMessage& message,
        SremTransmissionAction::Kind kind,
        CompletionCallback callback = {});

private:
    struct State;

    static void StartAttempt(
        const std::shared_ptr<State>& state,
        std::uint64_t operationId);

    static void HandleAttemptCompletion(
        const std::shared_ptr<State>& state,
        std::uint64_t operationId,
        const TxCompletionResult& result);

    static void Finish(
        const std::shared_ptr<State>& state,
        std::uint64_t operationId,
        bool success,
        std::int64_t completedAtSimUs,
        std::string reason);

    static std::int64_t NowUs(
        const std::shared_ptr<State>& state) noexcept;

    std::shared_ptr<State> m_state;
};

} // namespace ns3
