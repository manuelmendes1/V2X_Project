#include <iostream>
#include <string>
#include <vector>

#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/spatem/rx/spatem_rx_pipeline.h"
#include "vanetza_integration/spatem/replay/spatem_replay_context.h"
#include "vanetza_integration/wrappers/vanetza/spatem/spatem_asn1_builder.h"
#include "vanetza_integration/wrappers/vanetza/spatem/uper/spatem_uper_encoder.h"

void V2XWriteLog(
    const ns3::PacketContext&,
    V2XLogLevel,
    const std::string&,
    const std::string&,
    const std::string&)
{
}

namespace
{

bool BuildPayload(std::vector<uint8_t>& payload)
{
    SpatemInput input;
    input.stationId = 9001;

    SpatemIntersection intersection;
    intersection.intersectionId = 42;
    intersection.minuteOfYear = 100U;
    intersection.dSecond = 1000U;

    SpatemMovement movement;
    movement.signalGroup = 1;

    SpatemMovementEvent event;
    event.phaseState =
        SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED;

    movement.events.push_back(event);
    intersection.movements.push_back(movement);
    input.intersections.push_back(intersection);

    const auto asn = SpatemAsn1Builder::Build(input);
    if (!asn)
    {
        std::cerr << "TEST_SETUP_FAILURE=asn1_builder\n";
        return false;
    }

    const auto encoded = SpatemUperEncoder::Encode(*asn);
    if (!encoded.success)
    {
        std::cerr << "TEST_SETUP_FAILURE=uper_encoder "
                  << encoded.failedType << '\n';
        return false;
    }

    payload = encoded.bytes;
    return true;
}

ns3::PacketContext MakeContext(
    uint32_t senderStation,
    uint32_t senderNode,
    uint32_t receiverStation,
    uint32_t receiverNode,
    uint64_t packetId)
{
    ns3::PacketContext context;
    context.packetId = packetId;
    context.timestamp = 123456 + packetId;
    vanetza::Clock::time_point reception{};
    std::string timeError;
    if (ItsStartTimeParser::ParseUtc("2007-01-01T01:40:01", reception, timeError))
    {
        context.itsTimestampMs = reception.time_since_epoch().count() / 1000;
    }

    context.btpDestinationPort = 2004;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = 137;

    // These cases exercise identity binding after successful V3 verification.
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verifiedItsAid = 137;
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";

    context.senderStationId = senderStation;
    context.senderNodeId = senderNode;
    context.receiverStationId = receiverStation;
    context.receiverNodeId = receiverNode;

    context.payload.type = ns3::PayloadType::RAW;
    context.payload.bytes = {0xDE, 0xAD, 0xBE, 0xEF};

    return context;
}

bool Report(
    const char* name,
    bool passed,
    const ns3::PacketContext& context,
    bool processed,
    const ns3::SpatemReplayContext& replay)
{
    std::cout << (passed ? "[PASS] " : "[FAIL] ")
              << name
              << " processed=" << processed
              << " reason=\"" << context.reason << "\""
              << " replay_entries=" << replay.database.size()
              << '\n';

    return passed;
}

bool CheckMissingSenderIdentity(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(0, 5, 9002, 6, 101);
    context.verifiedCertificateIdHex.clear();
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "v3_certificate_identity_missing" &&
        context.pipelineStage == ns3::PipelineStage::VERIFY &&
        replay.database.empty();

    return Report(
        "missing_sender_identity_rejected",
        passed, context, processed, replay);
}

bool CheckWrongSenderIdentity(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(9002, 5, 9003, 6, 102);
    std::string bindingError;
    if (!ns3::V2xV3IdentityRegistry::Instance().Register(
            vanetza::security::HashedId8{{
                0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc}},
            9003, bindingError))
    {
        std::cerr << "TEST_SETUP_FAILURE=wrong_sender_registry\n";
        return false;
    }
    context.verifiedCertificateIdHex = "cccccccccccccccc";
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "v3_certificate_identity_mismatch" &&
        context.pipelineStage == ns3::PipelineStage::VERIFY &&
        replay.database.empty();

    return Report(
        "wrong_sender_identity_rejected",
        passed, context, processed, replay);
}

bool CheckSelfOrigin(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(9001, 5, 9001, 5, 103);
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "self_reception" &&
        replay.database.empty();

    return Report(
        "self_origin_dropped_before_replay",
        passed, context, processed, replay);
}

bool CheckRemoteSenderDelivery(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(9001, 5, 9002, 6, 104);
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        processed &&
        context.payload.type == ns3::PayloadType::SPATEM &&
        message.stationId == 9001 &&
        !replay.database.empty();

    return Report(
        "valid_remote_sender_accepted",
        passed, context, processed, replay);
}

bool CheckCertificateIdentityMismatch(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(9001, 5, 9002, 6, 105);
    context.verifiedCertificateIdHex = "bbbbbbbbbbbbbbbb";
    std::string bindingError;
    if (!ns3::V2xV3IdentityRegistry::Instance().Register(
            vanetza::security::HashedId8{{
                0xbb, 0xbb, 0xbb, 0xbb, 0xbb, 0xbb, 0xbb, 0xbb}},
            9003, bindingError))
    {
        std::cerr << "TEST_SETUP_FAILURE=binding_registry\n";
        return false;
    }
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);
    const bool passed = !processed &&
        context.reason == "v3_certificate_identity_mismatch" &&
        context.pipelineStage == ns3::PipelineStage::VERIFY &&
        replay.database.empty();

    return Report(
        "certificate_identity_mismatch_rejected",
        passed, context, processed, replay);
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

    std::vector<uint8_t> payload;
    if (!BuildPayload(payload))
    {
        return 2;
    }

    unsigned passed = 0;
    unsigned failed = 0;

    const bool results[] = {
        CheckMissingSenderIdentity(payload),
        CheckWrongSenderIdentity(payload),
        CheckSelfOrigin(payload),
        CheckRemoteSenderDelivery(payload),
        CheckCertificateIdentityMismatch(payload)
    };

    for (const bool result : results)
    {
        result ? ++passed : ++failed;
    }

    std::cout << "SPATEM_RX_IDENTITY_CASES="
              << passed + failed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_PASSED="
              << passed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_FAILED="
              << failed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_TESTS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
