#include "cam_service.h"

#include "vanetza_integration/cam/encoder/cam_encoder.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/core/v2x_log.h"

#include <ns3/simulator.h>

std::vector<uint8_t> CamService::GenerateRawPayload(ns3::CamGenerationContext& context, const std::string& reason) {

    ns3::PacketContext& ctx = *context.packetContext;

    auto& packetIds = ns3::PacketIdManager::Instance();
    ctx.packetId        = packetIds.NextPacketId();
    ctx.vehiclePacketId = packetIds.NextVehiclePacketId(ctx.senderVehId);
    ctx.sequenceId      = packetIds.NextSequenceId(ctx.senderVehId, ns3::PayloadType::CAM);

    //=========================================================================
    // Step 1/8: GENERATE
    //=========================================================================
    ctx.AdvancePipeline(ns3::PipelineStage::GENERATE);
    ctx.reason = reason;
    ctx.MarkSuccess();
    V2XWriteLog(ctx, V2XLogLevel::DEBUG, "CAM", "GENERATE_OK", "reason=" + reason);

    //=========================================================================
    // Step 2/8: ENCODE
    //=========================================================================
    ctx.AdvancePipeline(ns3::PipelineStage::ENCODE);
    std::vector<uint8_t> payload = CamEncoder::Encode(ctx, context.camInput);
    if (payload.empty()) {
        ctx.MarkFailure();
        ctx.reason = "encode_failed";
        V2XWriteLog(ctx, V2XLogLevel::ERROR, "CAM", "ENCODE_FAIL", "ASN.1 encoding failed");
        return {};
    }
    ctx.payload.type = ns3::PayloadType::CAM;
    ctx.payload.bytes = payload;
    ctx.payload.signatureSize = 0;
    ctx.MarkSuccess();

    //=========================================================================
    // Step 3/8: SIGN (delegated to the GeoNetworking V3 security entity)
    //
    // The CAM application payload is exactly the ASN.1 CAM. A second
    // application-layer signature must never be appended: the V3 security
    // entity signs the BTP payload and produces the only signature on the
    // wire. This mirrors the DENM path (SIGN_DEFERRED).
    //=========================================================================
    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "CAM",
        "SIGN_DEFERRED",
        "CAM V3 security envelope handled by the GeoNetworking security entity");

    // O pipeline permanece no step 2/8 (ENCODE). Os steps 3-8
    // (SIGN -> BTP_TX -> GEONET_TX -> ACCESS_TX -> SEND -> TX_COMPLETE)
    // são executados pela segurança V3 e pelo transporte.
    return payload;
}
