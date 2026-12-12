#include "vanetza_integration/srem/service/srem_service.h"

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

namespace ns3
{

bool
SremService::Send(
    const std::shared_ptr<PacketContext>& context,
    const SremMessage& message,
    const SremTransportGateway& gateway,
    const std::string& reason)
{
    if (!context)
    {
        return false;
    }

    PacketContext& ctx = *context;
    ctx.AdvancePipeline(PipelineStage::GENERATE);
    ctx.AdvancePipeline(PipelineStage::ENCODE);

    const auto encoded = VanetzaSremCodec::Encode(message);
    if (!encoded.success)
    {
        ctx.reason = encoded.error.empty()
            ? "srem_encode_failed"
            : encoded.error;
        ctx.MarkFailure();
        return false;
    }

    ctx.payload.bytes = encoded.bytes;
    ctx.payload.type = PayloadType::SREM;
    ctx.MarkSuccess();

    if (!reason.empty())
    {
        ctx.reason = reason;
    }

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "SREM",
        "SREM_ENCODE_OK",
        "bytes=" + std::to_string(encoded.bytes.size()) +
        " aid=" + std::to_string(kSremItsAid) +
        " port=" + std::to_string(kSremBtpPort));

    TxBridgeScope txBridgeScope(context);
    const bool sent = gateway.Send(ctx, encoded.bytes);
    if (!sent)
    {
        ctx.MarkFailure();
        ctx.reason = "srem_transport_send_failed";
        return false;
    }

    txBridgeScope.Release();
    return true;
}

} // namespace ns3
