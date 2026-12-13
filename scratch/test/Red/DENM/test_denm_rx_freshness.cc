#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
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
bool EncodeDenm(
    std::uint64_t referenceMs,
    std::vector<std::uint8_t>& payload,
    std::uint16_t sequenceNumber = 1)
{
    DenmInput input{};
    input.action = DenmManagementAction::NEW;
    input.actionId.originatingStationId = 9001;
    input.actionId.sequenceNumber = sequenceNumber;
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
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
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
    bool expectedDelivered,
    ns3::PipelineStage expectedStage = ns3::PipelineStage::DECODE,
    const char* certificateIdHex = "aaaaaaaaaaaaaaaa")
{
    static std::uint64_t packetId = 1000;
    auto context = MakeContext(++packetId, receptionMs, mid, linkMac);
    context.verifiedCertificateIdHex = certificateIdHex;
    ns3::DenmRxPipeline::Process(context, payload);

    const bool passed = expectedDelivered
        ? context.pipelineStage == ns3::PipelineStage::DELIVER &&
            context.pipelineResult == ns3::PipelineResult::OK &&
            context.reason.empty()
        : !expectedDelivered &&
            context.pipelineStage == expectedStage &&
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

    vanetza::security::HashedId8 mismatchedCertificateId{};
    mismatchedCertificateId.fill(0xbb);
    if (!identityRegistry.Register(
            mismatchedCertificateId, 9003, registrationError))
    {
        return 2;
    }

    std::vector<std::uint8_t> acceptedPayload;
    std::vector<std::uint8_t> stalePayload;
    std::vector<std::uint8_t> futurePayload;
    std::vector<std::uint8_t> maximumAgePayload;
    std::vector<std::uint8_t> beyondMaximumAgePayload;
    if (!EncodeDenm(1000, acceptedPayload) ||
        !EncodeDenm(1000, stalePayload) ||
        !EncodeDenm(2001, futurePayload) ||
        !EncodeDenm(1000, maximumAgePayload, 2) ||
        !EncodeDenm(1000, beyondMaximumAgePayload, 3))
    {
        return 2;
    }

    bool ok = true;
    ok &= CheckCase("fresh_boundary_accepted", 2000, acceptedPayload,
                    mid, linkMac, "", true);
    ok &= CheckCase("maximum_age_boundary_accepted", 6000, maximumAgePayload,
                    mid, linkMac, "", true);
    ok &= CheckCase("one_ms_past_maximum_age_rejected", 6001,
                    beyondMaximumAgePayload, mid, linkMac, "denm_stale",
                    false);
    ok &= CheckCase("stale_rejected_before_replay", 6001, stalePayload,
                    mid, linkMac, "denm_stale", false);
    ok &= CheckCase("future_rejected_before_replay", 999, futurePayload,
                    mid, linkMac, "denm_future", false);
    ok &= CheckCase(
        "certificate_identity_mismatch_rejected", 2000, acceptedPayload,
        mid, linkMac, "v3_certificate_identity_mismatch", false,
        ns3::PipelineStage::VERIFY, "bbbbbbbbbbbbbbbb");

    registry.Clear();
    std::cout << (ok ? "DENM_RX_FRESHNESS=PASS\n"
                      : "DENM_RX_FRESHNESS=FAIL\n");
    return ok ? 0 : 1;
}
