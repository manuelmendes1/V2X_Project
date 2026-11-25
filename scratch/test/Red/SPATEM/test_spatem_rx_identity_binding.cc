#include <iostream>
#include <string>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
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

    context.btpDestinationPort = 2004;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = 137;

    // The fixture exercises post-verification SPATEM RX behavior.
    // Model the successful V3 verdict normally supplied by RxVerify.
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verifiedItsAid = 137;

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
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "spatem_sender_identity_missing" &&
        replay.database.empty();

    return Report(
        "missing_sender_identity_rejected",
        passed, context, processed, replay);
}

bool CheckWrongSenderIdentity(const std::vector<uint8_t>& payload)
{
    auto context = MakeContext(9002, 5, 9003, 6, 102);
    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "spatem_sender_identity_mismatch" &&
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


bool CheckV3VerificationGate(
    const std::vector<uint8_t>& payload,
    const char* caseName,
    uint64_t packetId,
    bool verificationPerformed,
    bool verificationSucceeded,
    uint32_t verifiedItsAid)
{
    auto context = MakeContext(9001, 5, 9002, 6, packetId);

    // Override the successful verdict seeded by MakeContext.
    context.verificationPerformed = verificationPerformed;
    context.verificationSucceeded = verificationSucceeded;
    context.verifiedItsAid = verifiedItsAid;

    SpatemMessage message{};
    ns3::SpatemReplayContext replay;

    const bool processed = ns3::SpatemRxPipeline::Process(
        context, payload, message, replay);

    const bool passed =
        !processed &&
        context.reason == "spatem_cryptographic_verification_failed" &&
        context.pipelineStage == ns3::PipelineStage::VERIFY &&
        context.payload.type == ns3::PayloadType::RAW &&
        replay.database.empty();

    std::cout
        << (passed ? "[PASS] " : "[FAIL] ")
        << caseName
        << " processed=" << processed
        << " stage=" << ns3::ToString(context.pipelineStage)
        << " verification_performed=" << verificationPerformed
        << " verification_succeeded=" << verificationSucceeded
        << " verified_aid=" << verifiedItsAid
        << " reason=\"" << context.reason << "\""
        << " replay_entries=" << replay.database.size()
        << '\n';

    return passed;
}

} // namespace

int main()
{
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
        CheckRemoteSenderDelivery(payload)
    };

    for (const bool result : results)
    {
        result ? ++passed : ++failed;
    }

    unsigned gatePassed = 0;
    unsigned gateFailed = 0;

    const bool verificationResults[] = {
        CheckV3VerificationGate(
            payload,
            "missing_v3_verification_rejected",
            201,
            false, true, 137),
        CheckV3VerificationGate(
            payload,
            "unsuccessful_v3_verification_rejected",
            202,
            true, false, 137),
        CheckV3VerificationGate(
            payload,
            "wrong_verified_aid_rejected",
            203,
            true, true, 36)
    };

    for (const bool result : verificationResults)
    {
        result ? ++gatePassed : ++gateFailed;
    }

    std::cout << "SPATEM_RX_SECURITY_GATE_CASES="
              << gatePassed + gateFailed << '\n';
    std::cout << "SPATEM_RX_SECURITY_GATE_PASSED="
              << gatePassed << '\n';
    std::cout << "SPATEM_RX_SECURITY_GATE_FAILED="
              << gateFailed << '\n';
    std::cout << "SPATEM_RX_SECURITY_GATE_TESTS="
              << (gateFailed == 0 ? "PASS" : "FAIL") << '\n';

    std::cout << "SPATEM_RX_IDENTITY_CASES="
              << passed + failed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_PASSED="
              << passed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_FAILED="
              << failed << '\n';
    std::cout << "SPATEM_RX_IDENTITY_TESTS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return (failed == 0 && gateFailed == 0) ? 0 : 1;
}
