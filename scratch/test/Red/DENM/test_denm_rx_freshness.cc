#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/denm/rx/denm_rx_pipeline.h"
#include "vanetza_integration/wrappers/vanetza/denm/vanetza_denm_codec.h"

#include <ns3/mac48-address.h>

#include <array>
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

ns3::PacketContext MakeContext(
    std::uint64_t packetId,
    std::int64_t receptionItsMs,
    const ns3::GeoNetMid& mid,
    const ns3::Mac48Address& linkMac)
{
    ns3::PacketContext context{};
    context.packetId = packetId;
    context.btpDestinationPort = 2002;
    context.senderVehId = "sender";
    context.senderNodeId = 1;
    context.senderStationId = 9001;
    context.receiverVehId = "receiver";
    context.receiverNodeId = 2;
    context.receiverStationId = 9002;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = 37;
    context.geonet.hasSenderMid = true;
    context.geonet.senderMid = mid;
    context.geonet.hasSenderLinkMac = true;
    context.geonet.senderLinkMac = linkMac;
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verifiedItsAid = 37;
    context.itsTimestampMs = receptionItsMs;
    return context;
}

bool CheckCase(
    const char* name,
    std::int64_t receptionMs,
    const std::vector<std::uint8_t>& payload,
    const ns3::GeoNetMid& mid,
    const ns3::Mac48Address& linkMac,
    const std::string& expectedReason,
    bool expectedDelivered)
{
    static std::uint64_t packetId = 1000;
    auto context = MakeContext(++packetId, receptionMs, mid, linkMac);
    ns3::DenmRxPipeline::Process(context, payload);

    const bool passed = expectedDelivered
        ? context.pipelineStage == ns3::PipelineStage::DELIVER &&
            context.pipelineResult == ns3::PipelineResult::OK &&
            context.reason.empty()
        : !expectedDelivered &&
            context.pipelineStage == ns3::PipelineStage::DECODE &&
            context.pipelineResult == ns3::PipelineResult::DROP &&
            context.reason == expectedReason;

    std::cout << (passed ? "[PASS] " : "[FAIL] ") << name
              << " stage=" << ns3::ToString(context.pipelineStage)
              << " reason=\"" << context.reason << "\"\n";
    return passed;
}
}

int main()
{
    auto& registry = ns3::VehicleRegistry::Instance();
    registry.Clear();
    auto* sender = registry.CreateOrGet(0, "sender");
    auto* receiver = registry.CreateOrGet(0, "receiver");
    if (!sender || !receiver)
    {
        return 2;
    }

    sender->identity.vehId = "sender";
    sender->identity.nodeId = 1;
    sender->identity.stationId = 9001;
    receiver->identity.vehId = "receiver";
    receiver->identity.nodeId = 2;
    receiver->identity.stationId = 9002;
    registry.RegisterNodeId(0, "sender", 1);
    registry.RegisterStationId(0, "sender", 9001);
    registry.RegisterNodeId(0, "receiver", 2);
    registry.RegisterStationId(0, "receiver", 9002);

    const ns3::GeoNetMid mid{0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    const ns3::Mac48Address linkMac("00:00:00:00:00:01");
    registry.RegisterMid(mid, *sender);
    registry.RegisterLinkMac(linkMac, *sender);

    std::vector<std::uint8_t> acceptedPayload;
    std::vector<std::uint8_t> stalePayload;
    std::vector<std::uint8_t> futurePayload;
    if (!EncodeDenm(1000, acceptedPayload) ||
        !EncodeDenm(1000, stalePayload) ||
        !EncodeDenm(2001, futurePayload))
    {
        return 2;
    }

    bool ok = true;
    ok &= CheckCase("fresh_boundary_accepted", 2000, acceptedPayload,
                    mid, linkMac, "", true);
    ok &= CheckCase("stale_rejected_before_replay", 6001, stalePayload,
                    mid, linkMac, "denm_stale", false);
    ok &= CheckCase("future_rejected_before_replay", 999, futurePayload,
                    mid, linkMac, "denm_future", false);

    registry.Clear();
    std::cout << (ok ? "DENM_RX_FRESHNESS=PASS\n"
                      : "DENM_RX_FRESHNESS=FAIL\n");
    return ok ? 0 : 1;
}
