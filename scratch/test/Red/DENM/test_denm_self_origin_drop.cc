#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/denm/rx/denm_rx_pipeline.h"
#include "vanetza_integration/wrappers/vanetza/denm/vanetza_denm_codec.h"

#include <ns3/mac48-address.h>

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace
{

bool EncodeDenm(std::uint64_t referenceMs, std::vector<std::uint8_t>& payload)
{
    DenmInput input{};
    input.action = DenmManagementAction::NEW;
    input.actionId.originatingStationId = 9001;
    input.actionId.sequenceNumber = 1;
    input.detectionTimeItsMs = referenceMs;
    input.referenceTimeItsMs = referenceMs;
    input.eventPosition.latitude = 38.7223;
    input.eventPosition.longitude = -9.1393;
    input.informationQuality = 1;
    input.eventType.causeCode = 2;

    const auto encoded = VanetzaDenmCodec::Encode(input);
    if (!encoded.success)
    {
        return false;
    }

    payload = encoded.bytes;
    return true;
}

ns3::PacketContext MakeSelfOriginContext(
    std::uint64_t packetId,
    std::int64_t receptionItsMs,
    const ns3::GeoNetMid& mid,
    const ns3::Mac48Address& linkMac)
{
    ns3::PacketContext context{};
    context.packetId = packetId;
    context.btpDestinationPort = 2002;
    context.senderVehId = "origin";
    context.senderNodeId = 1;
    context.senderStationId = 9001;
    context.receiverVehId = "origin";
    context.receiverNodeId = 1;
    context.receiverStationId = 9001;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = 37;
    context.geonet.hasSenderMid = true;
    context.geonet.senderMid = mid;
    context.geonet.hasSenderLinkMac = true;
    context.geonet.senderLinkMac = linkMac;
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verifiedItsAid = 37;
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    context.itsTimestampMs = receptionItsMs;
    return context;
}

} // namespace

int main()
{
    vanetza::security::HashedId8 certificateId{};
    certificateId.fill(0xaa);

    std::string registrationError;
    auto& identityRegistry = ns3::V2xV3IdentityRegistry::Instance();
    identityRegistry.Clear();

    if (!identityRegistry.Register(certificateId, 9001, registrationError))
    {
        return 2;
    }

    auto& registry = ns3::VehicleRegistry::Instance();
    registry.Clear();

    auto* origin = registry.CreateOrGet(0, "origin");
    if (!origin)
    {
        return 2;
    }

    origin->identity.vehId = "origin";
    origin->identity.nodeId = 1;
    origin->identity.stationId = 9001;

    registry.RegisterNodeId(0, "origin", 1);
    registry.RegisterStationId(0, "origin", 9001);

    const ns3::GeoNetMid mid{0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    const ns3::Mac48Address linkMac("00:00:00:00:00:01");
    registry.RegisterMid(mid, *origin);
    registry.RegisterLinkMac(linkMac, *origin);

    std::vector<std::uint8_t> payload;
    if (!EncodeDenm(1000, payload))
    {
        return 2;
    }

    auto context = MakeSelfOriginContext(1001, 2000, mid, linkMac);
    ns3::DenmRxPipeline::Process(context, payload);

    const bool dropped =
        context.pipelineStage == ns3::PipelineStage::DECODE &&
        context.pipelineResult == ns3::PipelineResult::DROP &&
        context.reason == "denm_self_originated";

    std::cout << (dropped ? "[PASS] " : "[FAIL] ")
              << "denm_self_origin_is_drop"
              << " stage=" << ns3::ToString(context.pipelineStage)
              << " result="
              << (context.pipelineResult == ns3::PipelineResult::DROP
                      ? "DROP"
                      : context.pipelineResult == ns3::PipelineResult::FAIL
                          ? "FAIL"
                          : "OK")
              << " reason=\"" << context.reason << "\"\n";

    registry.Clear();

    if (!dropped)
    {
        std::cout << "DENM_SELF_ORIGIN_DROP=FAIL\n";
        return 1;
    }

    std::cout << "DENM_SELF_ORIGIN_DROP=PASS\n";
    return 0;
}
