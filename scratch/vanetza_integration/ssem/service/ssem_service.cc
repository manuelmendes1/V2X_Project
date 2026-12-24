#include "vanetza_integration/ssem/service/ssem_service.h"

#include <ns3/simulator.h>

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/ssem/logging/ssem_log_fields.h"
#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_metadata.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

namespace ns3
{
namespace
{

void
CompleteFailureIfRequested(
    const std::shared_ptr<TxCompletion>& completion,
    const PacketContext* context,
    const std::string& fallbackReason)
{
    if (!completion)
    {
        return;
    }

    const std::string failureReason =
        context != nullptr && !context->reason.empty()
            ? context->reason
            : fallbackReason;

    completion->Complete({
        TxCompletionStatus::Failure,
        Simulator::Now().GetMicroSeconds(),
        failureReason
    });
}

} // namespace

bool
SsemService::Send(
    const std::shared_ptr<PacketContext>& context,
    const SsemMessage& message,
    const SsemTransportGateway& gateway,
    const std::string& reason,
    std::shared_ptr<TxCompletion> completion)
{
    if (!context)
    {
        CompleteFailureIfRequested(
            completion,
            nullptr,
            "ssem_null_packet_context");
        return false;
    }

    if (!IsValidSsemMessage(message))
    {
        context->reason = "ssem_invalid_message";
        context->MarkFailure();
        CompleteFailureIfRequested(
            completion,
            context.get(),
            context->reason);
        return false;
    }

    PacketContext& ctx = *context;

    // The same fixed SSEM policy defines application metadata and the
    // request used by the transport gateway (BTP 2008 / AID 637).
    const BtpTxRequest txRequest = MakeSsemBtpRequest();
    SetPacketContextTxBtpMetadata(ctx, txRequest);
    ctx.payload.Clear();

    ctx.AdvancePipeline(PipelineStage::GENERATE);

    if (message.stationId == 0 ||
        ctx.senderStationId == 0 ||
        message.stationId != ctx.senderStationId)
    {
        ctx.reason = "ssem_sender_station_id_mismatch";
        ctx.MarkFailure();
        CompleteFailureIfRequested(completion, &ctx, ctx.reason);

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_GENERATE_FAIL",
            ctx.reason);
        return false;
    }

    ctx.MarkSuccess();

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "SSEM",
        "SSEM_GENERATE_OK",
        "station=" + std::to_string(message.stationId) +
            " " + SsemMessageLogFields(message));

    ctx.AdvancePipeline(PipelineStage::ENCODE);

    const auto encoded = VanetzaSsemCodec::Encode(message);

    if (!encoded.success || encoded.bytes.empty())
    {
        ctx.reason = encoded.error.empty()
            ? "ssem_encode_failed"
            : encoded.error;
        ctx.MarkFailure();
        ctx.payload.Clear();
        CompleteFailureIfRequested(completion, &ctx, ctx.reason);

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_ENCODE_FAIL",
            ctx.reason);
        return false;
    }

    ctx.payload.bytes = encoded.bytes;
    ctx.payload.type = PayloadType::SSEM;
    ctx.MarkSuccess();

    if (!reason.empty())
    {
        ctx.reason = reason;
    }

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "SSEM",
        "SSEM_ENCODE_OK",
        "encoded_bytes=" + std::to_string(encoded.bytes.size()) +
            " statuses=" + std::to_string(message.statuses.size()) +
            " aid=" + std::to_string(txRequest.itsAid) +
            " port=" + std::to_string(txRequest.destinationPort) +
            " " + SsemMessageLogFields(message));

    ctx.AdvancePipeline(PipelineStage::BTP_TX);

    if (completion)
    {
        TxBridgeScope txBridgeScope(context, completion);

        const bool submitted = gateway.Submit(
            ctx,
            encoded.bytes,
            completion);

        if (!submitted)
        {
            ctx.MarkFailure();
            ctx.reason = "ssem_transport_submit_failed";
            CompleteFailureIfRequested(completion, &ctx, ctx.reason);

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "SSEM",
                "SSEM_TRANSPORT_FAIL",
                ctx.reason);
            return false;
        }

        TxBridgeBinding orphanedBinding =
            TxBridgeContext::TakeIfMatches(context, completion);

        if (orphanedBinding.context || orphanedBinding.completion)
        {
            ctx.MarkFailure();
            ctx.reason = "router_accepted_without_dcc_handoff";
            CompleteFailureIfRequested(
                orphanedBinding.completion,
                &ctx,
                ctx.reason);

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "SSEM",
                "SSEM_TRANSPORT_FAIL",
                ctx.reason);
            return false;
        }

        txBridgeScope.Release();
    }
    else
    {
        TxBridgeScope txBridgeScope(context);

        if (!gateway.Send(ctx, encoded.bytes))
        {
            ctx.MarkFailure();
            ctx.reason = "ssem_transport_send_failed";

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "SSEM",
                "SSEM_TRANSPORT_FAIL",
                ctx.reason);
            return false;
        }

        txBridgeScope.Release();
    }

    return true;
}
} // namespace ns3
