#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/vam/service/vam_service.h"
#include "vanetza_integration/vam/types/vam_input.h"

#include "ns3/simulator.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace ns3;
using namespace vanetza_integration::vam;

unsigned g_failures = 0;

bool
Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';

    if (!condition)
    {
        ++g_failures;
    }

    return condition;
}

struct CompletionProbe
{
    unsigned calls{0};
    TxCompletionResult result{};
};

std::shared_ptr<TxCompletion>
MakeCompletion(const std::shared_ptr<CompletionProbe>& probe)
{
    return std::make_shared<TxCompletion>(
        [probe](const TxCompletionResult& result)
        {
            ++probe->calls;
            probe->result = result;
        });
}

VamInput
MakeValidInput(std::uint32_t stationId)
{
    VamInput input{};
    input.originatingStation.stationId.value = stationId;
    input.vruProfile = VruProfile::Pedestrian;
    input.vruRole.role =
        vanetza_integration::vru::role::VruRoleStatus::On;
    input.vruRole.vbs =
        vanetza_integration::vru::role::VbsState::ActiveStandalone;

    input.generationTimeIts = std::chrono::microseconds{123456000};
    input.referencePositionTimeIts =
        std::chrono::microseconds{123445000};

    input.referencePosition.latitudeDeg = 41.42528995;
    input.referencePosition.longitudeDeg = -8.43407620;
    input.referencePosition.altitudeMeters = std::nullopt;

    input.highFrequencyState.headingDeg = 90.0;
    input.highFrequencyState.speedMps = 5.12;
    input.highFrequencyState.longitudinalAccelerationMps2 = -0.3;

    VamLowFrequencyAttributes lowFrequency{};
    lowFrequency.subProfileLabel = "ordinary_pedestrian";
    input.lowFrequencyAttributes = lowFrequency;

    return input;
}

std::shared_ptr<PacketContext>
MakeContext(std::uint32_t senderStationId)
{
    auto context = std::make_shared<PacketContext>();
    context->senderVehId = "vam-service-test";
    context->senderStationId = senderStationId;
    context->packetId = 1;
    context->sequenceId = 1;
    return context;
}

struct AsyncTransportState
{
    unsigned calls{0};
    BtpTxRequest request{};
    std::vector<std::uint8_t> payload;
    TxBridgeBinding binding{};
    std::shared_ptr<TxCompletion> retainedCompletion{};
    bool accept{true};
    bool takeBinding{true};
    bool completeInline{false};
    TxCompletionResult inlineResult{
        TxCompletionStatus::Success,
        0,
        "inline_access_success"};

    bool
    Handle(
        PacketContext& context,
        const BtpTxRequest& txRequest,
        const std::vector<std::uint8_t>& bytes,
        std::shared_ptr<TxCompletion> completion)
    {
        ++calls;
        request = txRequest;
        payload = bytes;

        if (takeBinding)
        {
            binding = TxBridgeContext::Take();
            (void)context;
        }

        if (completeInline)
        {
            completion->Complete(inlineResult);
        }

        if (!accept)
        {
            return false;
        }

        retainedCompletion = std::move(completion);
        return true;
    }
};

struct SyncTransportState
{
    unsigned calls{0};
    BtpTxRequest request{};
    std::vector<std::uint8_t> payload;
    TxBridgeBinding binding{};
    bool accept{true};
    bool takeBinding{true};

    bool
    Handle(
        PacketContext& context,
        const BtpTxRequest& txRequest,
        const std::vector<std::uint8_t>& bytes)
    {
        ++calls;
        request = txRequest;
        payload = bytes;

        if (takeBinding)
        {
            binding = TxBridgeContext::Take();
            (void)context;
        }

        return accept;
    }
};

bool
TestAsyncSuccessInline()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9001);
    const VamInput input = MakeValidInput(9001);
    auto probe = std::make_shared<CompletionProbe>();
    auto completion = MakeCompletion(probe);

    AsyncTransportState state{};
    state.completeInline = true;

    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload,
            std::shared_ptr<TxCompletion> terminal)
        {
            return state.Handle(
                txContext,
                request,
                payload,
                std::move(terminal));
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        2,
        completion);

    bool ok = Check(sent, "ASYNC_SUCCESS_RETURNS_TRUE");
    ok = Check(
             state.calls == 1,
             "ASYNC_SUCCESS_TRANSPORT_CALLED_ONCE") &&
         ok;
    ok = Check(
             state.request.destinationPort == 2018,
             "ASYNC_SUCCESS_REQUEST_PORT_2018") &&
         ok;
    ok = Check(
             state.request.itsAid == 638,
             "ASYNC_SUCCESS_REQUEST_AID_638") &&
         ok;
    ok = Check(
             state.request.transport == BtpTransportType::SHB,
             "ASYNC_SUCCESS_REQUEST_SHB") &&
         ok;
    ok = Check(
             state.request.maximumLifetimeMs.has_value() &&
                 *state.request.maximumLifetimeMs == 1000,
             "ASYNC_SUCCESS_REQUEST_LIFETIME_1000") &&
         ok;
    ok = Check(
             state.request.trafficClass == 2,
             "ASYNC_SUCCESS_REQUEST_TRAFFIC_CLASS") &&
         ok;
    ok = Check(
             !state.payload.empty() &&
                 state.payload == context->payload.bytes,
             "ASYNC_SUCCESS_PAYLOAD_MATCHES_CONTEXT") &&
         ok;
    ok = Check(
             context->payload.type == PayloadType::VAM,
             "ASYNC_SUCCESS_PAYLOAD_TYPE_VAM") &&
         ok;
    ok = Check(
             context->pipelineStage == PipelineStage::BTP_TX,
             "ASYNC_SUCCESS_CONTEXT_STAGE_BTP_TX") &&
         ok;
    ok = Check(
             context->pipelineResult == PipelineResult::BEGIN &&
                 context->reason.empty(),
             "ASYNC_SUCCESS_CONTEXT_AWAITS_ACCESS") &&
         ok;
    ok = Check(
             state.binding.context == context &&
                 state.binding.completion == completion,
             "ASYNC_SUCCESS_BINDING_MATCHES_TRANSACTION") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr &&
                 TxBridgeContext::CurrentBinding().completion == nullptr,
             "ASYNC_SUCCESS_BRIDGE_CONSUMED") &&
         ok;
    ok = Check(
             probe->calls == 1,
             "ASYNC_SUCCESS_COMPLETION_CALLED_ONCE") &&
         ok;
    ok = Check(
             probe->result.status == TxCompletionStatus::Success,
             "ASYNC_SUCCESS_COMPLETION_STATUS") &&
         ok;
    ok = Check(
             probe->result.reason == "inline_access_success",
             "ASYNC_SUCCESS_COMPLETION_REASON") &&
         ok;
    ok = Check(
             probe->result.completedAtSimUs ==
                 static_cast<std::int64_t>(
                     Simulator::Now().GetMicroSeconds()),
             "ASYNC_SUCCESS_COMPLETION_AT_SIM_NOW") &&
         ok;
    ok = Check(
             completion->IsCompleted(),
             "ASYNC_SUCCESS_COMPLETION_TERMINAL") &&
         ok;

    const bool lateAccepted = completion->Complete({
        TxCompletionStatus::Failure,
        999,
        "late_failure"});
    ok = Check(
             !lateAccepted,
             "ASYNC_SUCCESS_LATE_COMPLETION_REJECTED") &&
         ok;
    ok = Check(
             probe->calls == 1 &&
                 probe->result.status == TxCompletionStatus::Success &&
                 probe->result.reason == "inline_access_success",
             "ASYNC_SUCCESS_LATE_COMPLETION_PRESERVES_RESULT") &&
         ok;

    return ok;
}

bool
TestAsyncSubmitRejection()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9002);
    const VamInput input = MakeValidInput(9002);
    auto probe = std::make_shared<CompletionProbe>();
    auto completion = MakeCompletion(probe);

    AsyncTransportState state{};
    state.accept = false;
    state.takeBinding = false;

    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload,
            std::shared_ptr<TxCompletion> terminal)
        {
            return state.Handle(
                txContext,
                request,
                payload,
                std::move(terminal));
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        0,
        completion);

    bool ok = Check(!sent, "ASYNC_REJECT_RETURNS_FALSE");
    ok = Check(
             state.calls == 1,
             "ASYNC_REJECT_TRANSPORT_CALLED_ONCE") &&
         ok;
    ok = Check(
             context->pipelineResult == PipelineResult::FAIL,
             "ASYNC_REJECT_CONTEXT_RESULT_FAIL") &&
         ok;
    ok = Check(
             context->reason == "vam_transport_submit_failed",
             "ASYNC_REJECT_CONTEXT_REASON") &&
         ok;
    ok = Check(
             probe->calls == 1,
             "ASYNC_REJECT_COMPLETION_CALLED_ONCE") &&
         ok;
    ok = Check(
             probe->result.status == TxCompletionStatus::Failure,
             "ASYNC_REJECT_COMPLETION_STATUS_FAILURE") &&
         ok;
    ok = Check(
             probe->result.reason == "vam_transport_submit_failed",
             "ASYNC_REJECT_COMPLETION_REASON") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr &&
                 TxBridgeContext::CurrentBinding().completion == nullptr,
             "ASYNC_REJECT_BRIDGE_EMPTY") &&
         ok;
    ok = Check(
             completion->IsCompleted(),
             "ASYNC_REJECT_COMPLETION_TERMINAL") &&
         ok;
    ok = Check(
             !completion->Complete({
                 TxCompletionStatus::Success,
                 999,
                 "late_success"}),
             "ASYNC_REJECT_LATE_COMPLETION_REJECTED") &&
         ok;

    return ok;
}

bool
TestAsyncDeferredCompletion()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9003);
    const VamInput input = MakeValidInput(9003);
    auto probe = std::make_shared<CompletionProbe>();
    auto completion = MakeCompletion(probe);

    AsyncTransportState state{};

    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload,
            std::shared_ptr<TxCompletion> terminal)
        {
            return state.Handle(
                txContext,
                request,
                payload,
                std::move(terminal));
        });

    const bool sent = VamService::Send(
        context,
        input,
        false,
        gateway,
        0,
        completion);

    bool ok = Check(sent, "DEFERRED_SEND_RETURNS_TRUE");
    ok = Check(
             state.calls == 1,
             "DEFERRED_TRANSPORT_CALLED_ONCE") &&
         ok;
    ok = Check(
             state.retainedCompletion == completion,
             "DEFERRED_TRANSPORT_RETAINS_COMPLETION") &&
         ok;
    ok = Check(
             state.binding.context == context &&
                 state.binding.completion == completion,
             "DEFERRED_BINDING_MATCHES_TRANSACTION") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr,
             "DEFERRED_BRIDGE_CONSUMED") &&
         ok;
    ok = Check(
             probe->calls == 0 && !completion->IsCompleted(),
             "DEFERRED_COMPLETION_PENDING") &&
         ok;

    const bool accepted = state.retainedCompletion->Complete({
        TxCompletionStatus::Success,
        123456,
        "tx_complete"});

    ok = Check(
             accepted,
             "DEFERRED_COMPLETION_ACCEPTED") &&
         ok;
    ok = Check(
             probe->calls == 1,
             "DEFERRED_COMPLETION_CALLED_ONCE") &&
         ok;
    ok = Check(
             probe->result.status == TxCompletionStatus::Success,
             "DEFERRED_COMPLETION_STATUS") &&
         ok;
    ok = Check(
             probe->result.reason == "tx_complete",
             "DEFERRED_COMPLETION_REASON") &&
         ok;
    ok = Check(
             probe->result.completedAtSimUs == 123456,
             "DEFERRED_COMPLETION_AT_CALLBACK_TIME") &&
         ok;
    ok = Check(
             completion->IsCompleted(),
             "DEFERRED_COMPLETION_TERMINAL") &&
         ok;
    ok = Check(
             !state.retainedCompletion->Complete({
                 TxCompletionStatus::Failure,
                 654321,
                 "second_result"}),
             "DEFERRED_SECOND_COMPLETION_REJECTED") &&
         ok;
    ok = Check(
             probe->calls == 1 &&
                 probe->result.status == TxCompletionStatus::Success,
             "DEFERRED_PROBE_ONCE") &&
         ok;

    return ok;
}

bool
TestSenderMismatch()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9100);
    const VamInput input = MakeValidInput(9101);
    auto probe = std::make_shared<CompletionProbe>();
    auto completion = MakeCompletion(probe);

    AsyncTransportState state{};
    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload,
            std::shared_ptr<TxCompletion> terminal)
        {
            return state.Handle(
                txContext,
                request,
                payload,
                std::move(terminal));
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        0,
        completion);

    bool ok = Check(!sent, "MISMATCH_RETURNS_FALSE");
    ok = Check(
             state.calls == 0,
             "MISMATCH_TRANSPORT_NOT_CALLED") &&
         ok;
    ok = Check(
             context->pipelineStage == PipelineStage::GENERATE &&
                 context->pipelineResult == PipelineResult::FAIL,
             "MISMATCH_CONTEXT_FAILURE") &&
         ok;
    ok = Check(
             context->reason == "vam_sender_station_id_mismatch",
             "MISMATCH_CONTEXT_REASON") &&
         ok;
    ok = Check(
             context->payload.Empty(),
             "MISMATCH_PAYLOAD_EMPTY") &&
         ok;
    ok = Check(
             probe->calls == 1 &&
                 probe->result.status == TxCompletionStatus::Failure,
             "MISMATCH_COMPLETION_FAILED") &&
         ok;
    ok = Check(
             probe->result.reason == "vam_sender_station_id_mismatch",
             "MISMATCH_COMPLETION_REASON") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr,
             "MISMATCH_BRIDGE_EMPTY") &&
         ok;

    return ok;
}

bool
TestEncodeFailure()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9200);
    VamInput input = MakeValidInput(9200);
    input.vruProfile = VruProfile::Unknown;
    auto probe = std::make_shared<CompletionProbe>();
    auto completion = MakeCompletion(probe);

    AsyncTransportState state{};
    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload,
            std::shared_ptr<TxCompletion> terminal)
        {
            return state.Handle(
                txContext,
                request,
                payload,
                std::move(terminal));
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        0,
        completion);

    bool ok = Check(!sent, "ENCODE_FAILURE_RETURNS_FALSE");
    ok = Check(
             state.calls == 0,
             "ENCODE_FAILURE_TRANSPORT_NOT_CALLED") &&
         ok;
    ok = Check(
             context->pipelineStage == PipelineStage::ENCODE &&
                 context->pipelineResult == PipelineResult::FAIL,
             "ENCODE_FAILURE_CONTEXT_FAILURE") &&
         ok;
    ok = Check(
             context->reason.find("Profile 1") != std::string::npos,
             "ENCODE_FAILURE_REASON") &&
         ok;
    ok = Check(
             context->payload.Empty(),
             "ENCODE_FAILURE_PAYLOAD_EMPTY") &&
         ok;
    ok = Check(
             probe->calls == 1 &&
                 probe->result.status == TxCompletionStatus::Failure &&
                 probe->result.reason == context->reason,
             "ENCODE_FAILURE_COMPLETION") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr,
             "ENCODE_FAILURE_BRIDGE_EMPTY") &&
         ok;

    return ok;
}

bool
TestSyncSuccess()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9300);
    const VamInput input = MakeValidInput(9300);

    SyncTransportState state{};
    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload)
        {
            return state.Handle(txContext, request, payload);
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        0);

    bool ok = Check(sent, "SYNC_SUCCESS_RETURNS_TRUE");
    ok = Check(
             state.calls == 1,
             "SYNC_SUCCESS_TRANSPORT_CALLED_ONCE") &&
         ok;
    ok = Check(
             !state.payload.empty() &&
                 state.payload == context->payload.bytes,
             "SYNC_SUCCESS_PAYLOAD_MATCHES_CONTEXT") &&
         ok;
    ok = Check(
             context->pipelineStage == PipelineStage::BTP_TX &&
                 context->pipelineResult == PipelineResult::BEGIN &&
                 context->reason.empty(),
             "SYNC_SUCCESS_CONTEXT_AWAITS_ACCESS") &&
         ok;
    ok = Check(
             state.binding.context == context,
             "SYNC_SUCCESS_BINDING_MATCHES_CONTEXT") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr,
             "SYNC_SUCCESS_BRIDGE_CONSUMED") &&
         ok;
    ok = Check(
             state.request.destinationPort == 2018 &&
                 state.request.itsAid == 638,
             "SYNC_SUCCESS_REQUEST_IDS") &&
         ok;

    return ok;
}

bool
TestSyncFailure()
{
    TxBridgeContext::Pop();

    auto context = MakeContext(9400);
    const VamInput input = MakeValidInput(9400);

    SyncTransportState state{};
    state.accept = false;
    state.takeBinding = false;

    VamTransportGateway gateway(
        [&state](
            PacketContext& txContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload)
        {
            return state.Handle(txContext, request, payload);
        });

    const bool sent = VamService::Send(
        context,
        input,
        true,
        gateway,
        0);

    bool ok = Check(!sent, "SYNC_FAILURE_RETURNS_FALSE");
    ok = Check(
             state.calls == 1,
             "SYNC_FAILURE_TRANSPORT_CALLED_ONCE") &&
         ok;
    ok = Check(
             context->pipelineResult == PipelineResult::FAIL &&
                 context->reason == "vam_transport_send_failed",
             "SYNC_FAILURE_CONTEXT_REASON") &&
         ok;
    ok = Check(
             TxBridgeContext::Current() == nullptr,
             "SYNC_FAILURE_BRIDGE_EMPTY") &&
         ok;

    return ok;
}

} // namespace

int
main()
{
    bool ok = true;

    ok = TestAsyncSuccessInline() && ok;
    ok = TestAsyncSubmitRejection() && ok;
    ok = TestAsyncDeferredCompletion() && ok;
    ok = TestSenderMismatch() && ok;
    ok = TestEncodeFailure() && ok;
    ok = TestSyncSuccess() && ok;
    ok = TestSyncFailure() && ok;

    if (ok && g_failures == 0)
    {
        std::cout << "VAM_SERVICE_SEND_TESTS=PASS\n";
        return 0;
    }

    std::cout << "VAM_SERVICE_SEND_TESTS=FAIL failures="
              << g_failures << '\n';
    return 1;
}
