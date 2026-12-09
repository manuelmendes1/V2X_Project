#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/vam/codec/vam_uper_encoder.h"
#include "vanetza_integration/vam/reception/vam_reception_queue.h"
#include "vanetza_integration/vam/replay/vam_replay_context.h"
#include "vanetza_integration/vam/rx/vam_rx_pipeline.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/vam/types/vam_input.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace
{

using namespace vanetza_integration::vam;
using ns3::PacketContext;
using ns3::V2xV3IdentityRegistry;

bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

VamInput MakePedestrianInput()
{
    VamInput input{};
    input.originatingStation.stationId.value = 9001;
    input.vruProfile = VruProfile::Pedestrian;
    input.vruRole.role =
        vanetza_integration::vru::role::VruRoleStatus::On;
    input.vruRole.vbs =
        vanetza_integration::vru::role::VbsState::ActiveStandalone;

    input.generationTimeIts = std::chrono::microseconds{123445000};
    input.referencePositionTimeIts =
        std::chrono::microseconds{123445000};

    input.referencePosition.latitudeDeg = 41.42528995;
    input.referencePosition.longitudeDeg = -8.43407620;
    input.highFrequencyState.headingDeg = 90.0;
    input.highFrequencyState.speedMps = 5.12;
    input.highFrequencyState.longitudinalAccelerationMps2 = -0.3;

    return input;
}

vanetza::security::HashedId8 MakeCertificateId()
{
    vanetza::security::HashedId8 id{};

    for (std::size_t index = 0; index < id.size(); ++index)
    {
        id[index] = static_cast<std::uint8_t>(index + 1);
    }

    return id;
}

PacketContext MakeAcceptedContext()
{
    PacketContext context{};
    context.btpDestinationPort = ns3::kVamBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = ns3::kVamItsAid;
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verifiedItsAid = ns3::kVamItsAid;
    context.verifiedCertificateIdHex =
        V2xV3CertificateId::ToHex(MakeCertificateId());
    context.senderStationId = 9001;
    context.receiverStationId = 9002;
    context.senderNodeId = 1;
    context.receiverNodeId = 2;
    context.itsTimestampMs = 123445;
    return context;
}

bool TestPipelineAcceptance()
{
    bool passed = true;

    V2xV3IdentityRegistry::Instance().Clear();

    std::string identityError;
    passed = Check(
        V2xV3IdentityRegistry::Instance().Register(
            MakeCertificateId(),
            9001,
            identityError),
        "PIPELINE_IDENTITY_REGISTERED") && passed;

    const VamUperEncodeResult encoded =
        VamUperEncoder::Encode(MakePedestrianInput());

    passed = Check(
        encoded.success && !encoded.bytes.empty(),
        "PIPELINE_PAYLOAD_ENCODED") && passed;

    PacketContext context = MakeAcceptedContext();
    ns3::VamReplayContext replay;
    ns3::VamReceptionQueue reception;
    VamMessage message{};

    passed = Check(
        ns3::VamRxPipeline::Process(
            context,
            encoded.bytes,
            message,
            1765000000000LL,
            replay,
            reception),
        "PIPELINE_ACCEPTS_VERIFIED_FRESH_VAM") && passed;

    passed = Check(
        message.originatingStation.stationId.value == 9001 &&
        message.receivedAtUnixMs == 1765000000000LL &&
        reception.Size() == 1,
        "PIPELINE_DELIVERS_NEUTRAL_MESSAGE") && passed;

    VamMessage delivered{};
    passed = Check(
        reception.TryPop(delivered) &&
        delivered.originatingStation.stationId.value == 9001,
        "PIPELINE_QUEUES_MESSAGE_FOR_APPLICATION") && passed;

    return passed;
}

bool TestPipelineRejections()
{
    bool passed = true;

    const VamUperEncodeResult encoded =
        VamUperEncoder::Encode(MakePedestrianInput());

    if (!encoded.success)
    {
        return Check(false, "PIPELINE_REJECTION_PAYLOAD_ENCODED");
    }

    {
        PacketContext context = MakeAcceptedContext();
        context.btpDestinationPort = 2019;
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_BTP_RX_FAIL",
            "PIPELINE_REJECTS_WRONG_BTP_PORT") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        context.verificationPerformed = false;
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_CRYPTO_VERIFY_FAIL",
            "PIPELINE_REJECTS_MISSING_VERIFICATION") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        context.geonet.itsAid = 36;
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_PROFILE_CHECK_FAIL",
            "PIPELINE_REJECTS_WRONG_AID") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        context.itsTimestampMs = 130000;
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_FRESHNESS_DROP",
            "PIPELINE_REJECTS_STALE_GENERATION") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        context.receiverStationId = context.senderStationId;
        context.receiverNodeId = context.senderNodeId;
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_SELF_RECEPTION_DROP",
            "PIPELINE_REJECTS_SELF_RECEPTION") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;
        VamMessage message{};

        const bool first = ns3::VamRxPipeline::Process(
            context,
            encoded.bytes,
            message,
            1,
            replay,
            reception);

        PacketContext duplicate = MakeAcceptedContext();
        VamMessage duplicateMessage{};
        const bool second = ns3::VamRxPipeline::Process(
            duplicate,
            encoded.bytes,
            duplicateMessage,
            1,
            replay,
            reception);

        passed = Check(
            first &&
            !second &&
            duplicate.reason == "VAM_REPLAY_DROP" &&
            reception.Size() == 1,
            "PIPELINE_REJECTS_EXACT_REPLAY") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;

        while (reception.CanAccept())
        {
            VamMessage seed{};
            reception.TryPush(seed);
        }

        VamMessage message{};

        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_APPLICATION_QUEUE_FULL",
            "PIPELINE_REJECTS_FULL_APPLICATION_QUEUE") && passed;
    }

    {
        PacketContext context = MakeAcceptedContext();
        ns3::VamReplayContext replay;
        ns3::VamReceptionQueue reception;

        for (std::size_t index = 0;
             index < ns3::VamReplayContext::kMaximumFingerprints;
             ++index)
        {
            const std::vector<std::uint8_t> distinct{
                static_cast<std::uint8_t>(index & 0xffU),
                static_cast<std::uint8_t>((index >> 8) & 0xffU),
                static_cast<std::uint8_t>((index >> 16) & 0xffU)};
            const auto decision = replay.AcceptIfNew(
                context.senderStationId,
                distinct,
                context.timestamp);

            if (decision != ns3::VamReplayDecision::Accepted)
            {
                passed = Check(
                    false,
                    "PIPELINE_REPLAY_CACHE_FIXTURE_FILLED") && passed;
                return passed;
            }
        }

        VamMessage message{};
        passed = Check(
            !ns3::VamRxPipeline::Process(
                context,
                encoded.bytes,
                message,
                1,
                replay,
                reception) &&
            context.reason == "VAM_REPLAY_CACHE_FULL" &&
            reception.Size() == 0,
            "PIPELINE_FAILS_CLOSED_WHEN_REPLAY_CACHE_FULL") && passed;
    }

    return passed;
}

} // namespace

int main()
{
    bool passed = true;

    passed = TestPipelineAcceptance() && passed;
    passed = TestPipelineRejections() && passed;

    if (passed)
    {
        std::cout << "VAM_RX_PIPELINE_TESTS=PASS\n";
        return 0;
    }

    std::cout << "VAM_RX_PIPELINE_TESTS=FAIL\n";
    return 1;
}
