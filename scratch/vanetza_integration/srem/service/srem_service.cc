#include "vanetza_integration/srem/service/srem_service.h"

#include <cstddef>

#include <ns3/simulator.h>

#include "vanetza_integration/context/tx_bridge/tx_completion.h"

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_metadata.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

namespace ns3
{
namespace
{

struct SremRequestCounts
{
    std::size_t total{0};
    std::size_t newRequests{0};
    std::size_t updates{0};
    std::size_t cancellations{0};
};

SremRequestCounts
CountRequests(const SremMessage& message)
{
    SremRequestCounts counts;

    if (!message.requests)
    {
        return counts;
    }

    counts.total = message.requests->size();

    for (const auto& request : *message.requests)
    {
        switch (request.requestType)
        {
        case SremRequestType::PriorityRequest:
            ++counts.newRequests;
            break;

        case SremRequestType::PriorityRequestUpdate:
            ++counts.updates;
            break;

        case SremRequestType::PriorityCancellation:
            ++counts.cancellations;
            break;
        }
    }

    return counts;
}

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
SremService::Send(
    const std::shared_ptr<PacketContext>& context,
    const SremMessage& message,
    const SremTransportGateway& gateway,
    const std::string& reason,
    std::shared_ptr<TxCompletion> completion)
{
    if (!context)
    {
        CompleteFailureIfRequested(
            completion,
            nullptr,
            "srem_null_packet_context");
        return false;
    }

    PacketContext& ctx = *context;

    // The same fixed SREM policy defines the metadata exposed to the
    // application and the request used by the transport gateway.
    const BtpTxRequest txRequest = MakeSremBtpRequest();
    SetPacketContextTxBtpMetadata(ctx, txRequest);

    // A PacketContext may be reused. Never retain an earlier payload.
    ctx.payload.Clear();

    ctx.AdvancePipeline(PipelineStage::GENERATE);

    // The station identity in the SREM ASN.1 header must match the
    // authenticated local sender identity represented by PacketContext.
    if (message.requestor.stationId == 0 ||
        ctx.senderStationId == 0 ||
        message.requestor.stationId != ctx.senderStationId)
    {
        ctx.reason = "srem_sender_station_id_mismatch";
        ctx.MarkFailure();

        CompleteFailureIfRequested(
            completion,
            &ctx,
            ctx.reason);

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "SREM",
            "SREM_GENERATE_FAIL",
            ctx.reason +
                " message_station=" +
                std::to_string(message.requestor.stationId) +
                " context_station=" +
                std::to_string(ctx.senderStationId));

        return false;
    }

    ctx.MarkSuccess();

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "SREM",
        "SREM_GENERATE_OK",
        "station=" + std::to_string(message.requestor.stationId));

    ctx.AdvancePipeline(PipelineStage::ENCODE);

    const auto encoded = VanetzaSremCodec::Encode(message);

    if (!encoded.success || encoded.bytes.empty())
    {
        ctx.reason = encoded.error.empty()
            ? "srem_encode_failed"
            : encoded.error;
        ctx.MarkFailure();
        ctx.payload.Clear();

        CompleteFailureIfRequested(
            completion,
            &ctx,
            ctx.reason);

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "SREM",
            "SREM_ENCODE_FAIL",
            ctx.reason +
                " encoded_bytes=" +
                std::to_string(encoded.bytes.size()));

        return false;
    }

    ctx.payload.bytes = encoded.bytes;
    ctx.payload.type = PayloadType::SREM;
    ctx.MarkSuccess();

    if (!reason.empty())
    {
        ctx.reason = reason;
    }

    const SremRequestCounts counts = CountRequests(message);

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "SREM",
        "SREM_ENCODE_OK",
        "encoded_bytes=" + std::to_string(encoded.bytes.size()) +
        " request_count=" + std::to_string(counts.total) +
        " new_request_count=" + std::to_string(counts.newRequests) +
        " update_count=" + std::to_string(counts.updates) +
        " cancellation_count=" + std::to_string(counts.cancellations) +
        " aid=" + std::to_string(txRequest.itsAid) +
        " port=" + std::to_string(txRequest.destinationPort));

    ctx.AdvancePipeline(PipelineStage::BTP_TX);

    if (completion)
    {
        // Publish the context and completion together. DCC consumes this
        // binding and retains it while the packet is queued; Access resolves
        // the terminal result after the actual socket operation.
        TxBridgeScope txBridgeScope(context, completion);

        const bool submitted = gateway.Submit(
            ctx,
            encoded.bytes,
            completion);

        if (!submitted)
        {
            ctx.MarkFailure();
            ctx.reason = "srem_transport_submit_failed";

            CompleteFailureIfRequested(
                completion,
                &ctx,
                ctx.reason);

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "SREM",
                "SREM_TRANSPORT_FAIL",
                ctx.reason);

            return false;
        }

        // Successful submission transfers ownership to DCC/Access.
        // Do not complete here: Router acceptance is not TX completion.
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
                "SREM",
                "SREM_TRANSPORT_FAIL",
                ctx.reason);

            return false;
        }

        txBridgeScope.Release();
    }
    else
    {
        // Keep the original synchronous API and its bridge contract.
        TxBridgeScope txBridgeScope(context);

        const bool sent = gateway.Send(ctx, encoded.bytes);

        if (!sent)
        {
            ctx.MarkFailure();
            ctx.reason = "srem_transport_send_failed";

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "SREM",
                "SREM_TRANSPORT_FAIL",
                ctx.reason);

            return false;
        }

        txBridgeScope.Release();
    }

    return true;
}
} // namespace ns3
