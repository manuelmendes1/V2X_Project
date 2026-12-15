#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/srem/replay/srem_replay_context.h"
#include "vanetza_integration/srem/rx/srem_rx_pipeline.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/sign_service.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/variant/get.hpp>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace sec = vanetza::security;
namespace v3 = vanetza::security::v3;

namespace
{

constexpr vanetza::ItsAid kSremAid = 140;

constexpr std::uint32_t kRequestorStationId = 9001;
constexpr std::uint32_t kSignerStationId = 9001;
constexpr std::uint32_t kSenderNodeId = 7;

const std::vector<std::uint8_t> kAuthorizedSsp{
    0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};

class SingleCredentialProvider final
    : public ns3::ActiveCredentialProvider
{
public:
    explicit SingleCredentialProvider(ns3::VehicleCredential credential)
        : m_credential(std::move(credential))
    {
    }

    const ns3::VehicleCredential* GetActiveCredential() const override
    {
        return &m_credential;
    }

private:
    ns3::VehicleCredential m_credential;
};

class CaptureConsumer final : public ns3::ISremRequestConsumer
{
public:
    bool OnSrem(
        const ns3::SremMessage& message,
        const ns3::SremReceiveMetadata& metadata) override
    {
        ++calls;
        receivedMessage = message;
        receivedMetadata = metadata;
        return accept;
    }

    unsigned calls{0};
    bool accept{true};
    ns3::SremMessage receivedMessage{};
    ns3::SremReceiveMetadata receivedMetadata{};
};

void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cout << "FAIL " << message << '\n';
        throw std::runtime_error(message);
    }

    std::cout << "PASS " << message << '\n';
}

vanetza::Clock::time_point CurrentItsTime()
{
    return vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
}

ns3::SremMessage MakeSremMessage(
    const vanetza::Clock::time_point& generationTime)
{
    ItsUtcTimeReference utcTimestamp{};
    std::string timestampError;

    if (!ItsStartTimeParser::ConvertToUtc(
            generationTime,
            utcTimestamp,
            timestampError))
    {
        throw std::runtime_error(
            "Unable to convert SREM generation time: " +
            timestampError);
    }

    ns3::SremMessage message{};
    message.timestamp.minuteOfYear = utcTimestamp.minuteOfYear;
    message.timestamp.dSecond = utcTimestamp.dSecond;
    message.sequenceNumber = 7;
    message.requestor.stationId = kRequestorStationId;
    message.requestor.role = 1;

    ns3::SremRequestPackage request{};
    request.intersection.id = 321;
    request.requestId = 42;
    request.requestType = ns3::SremRequestType::PriorityRequest;
    request.inbound.lane = 3;

    message.requests =
        std::vector<ns3::SremRequestPackage>{request};

    return message;
}

ns3::PacketContext MakeTransportContext(
    const vanetza::Clock::time_point& receptionTime)
{
    ns3::PacketContext context{};

    // Transport and simulation metadata only.
    // Security evidence must be produced by the real V3 verifier.
    context.timestamp = 123456;

    // ITS time in milliseconds; timestamp remains simulation microseconds.
    context.itsTimestampMs =
        receptionTime.time_since_epoch().count() / 1000;

    context.senderNodeId = kSenderNodeId;
    context.senderStationId = kRequestorStationId;
    context.receiverNodeId = 8;
    context.receiverStationId = 9002;

    context.btpDestinationPort = ns3::kSremBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = ns3::kSremItsAid;

    return context;
}

sec::VerifyConfirm VerifyEnvelope(
    ns3::V2xV3VerifyService& verifier,
    const sec::SecuredMessage& envelope,
    ns3::PacketContext& context)
{
    const sec::SecuredMessageView view{envelope};
    const sec::VerifyRequest request{view};

    ns3::RxBridgeContext::Scope scope(&context);
    return verifier.verify(request);
}

std::vector<std::uint8_t> ExtractSremPayload(
    const sec::SecuredMessage& envelope)
{
    const auto packet = sec::get_payload_copy(envelope);

    const auto* cohesive =
        boost::get<vanetza::CohesivePacket>(&packet);

    if (!cohesive)
    {
        throw std::runtime_error(
            "V3 payload did not produce a CohesivePacket");
    }

    const auto& buffer = cohesive->buffer();

    return {
        buffer.begin(),
        buffer.end()
    };
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(
            argc == 2,
            "usage: test_srem_v3_rx_e2e_runtime <vehicle-srem-run>");

        const fs::path run{argv[1]};
        const auto now = CurrentItsTime();

        vanetza::ManualRuntime runtime{now};

        vanetza::PositionFix fix{};
        fix.timestamp = now;
        fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.confidence.semi_major =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.semi_minor =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.orientation =
            vanetza::units::TrueNorth::from_value(0.0);

        vanetza::StoredPositionProvider position;
        position.position_fix(fix);

        ns3::VehicleCredential credential(
            "srem-ticket-000",
            "veh0",
            0,
            (run / "issued-tickets/srem-only/veh0-ticket-000.cert").string(),
            (run / "issued-tickets/srem-only/veh0-ticket-000.pem").string());

        SingleCredentialProvider credentialProvider(std::move(credential));
        ns3::FileCredentialMaterialResolver materialResolver;

        ns3::DenmV3SignService signer(
            runtime,
            position,
            kSignerStationId,
            credentialProvider,
            materialResolver,
            run.string());

        ns3::V2xV3VerifyService verifier(
            runtime,
            position,
            run.string(),
            "",
            "",
            "",
            (run / "revocation").string(),
            "",
            "",
            "");

        // ------------------------------------------------------------
        // 1. Generate a real SREM message and encode it in UPER.
        // ------------------------------------------------------------

        const auto sourceMessage = MakeSremMessage(now);
        const auto encoded = ns3::VanetzaSremCodec::Encode(sourceMessage);

        Require(
            encoded.success && !encoded.bytes.empty(),
            "SREM_UPER_ENCODING");

        Require(
            ns3::IsValidSremMessage(sourceMessage),
            "SREM_SOURCE_MESSAGE_VALID");

        // ------------------------------------------------------------
        // 2. Sign the actual UPER bytes with AID 140.
        // ------------------------------------------------------------

        sec::SignRequest signRequest{};
        signRequest.its_aid = kSremAid;
        signRequest.plain_message[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer(
                encoded.bytes.begin(),
                encoded.bytes.end());

        const auto signConfirm = signer.sign(std::move(signRequest));

        Require(
            signConfirm.secured_message.has_value(),
            "SREM_V3_SIGNING");

        const auto* signedV3 =
            boost::get<v3::SecuredMessage>(
                &*signConfirm.secured_message);

        Require(
            signedV3 != nullptr &&
                signedV3->is_signed() &&
                signedV3->its_aid() == kSremAid,
            "SREM_V3_ENVELOPE_AID_140");

        const sec::SecuredMessage envelope{*signedV3};

        // ------------------------------------------------------------
        // 3. First reception: verify, extract, decode and deliver.
        // ------------------------------------------------------------

        ns3::PacketContext firstContext = MakeTransportContext(now);

        Require(
            !firstContext.verificationPerformed &&
                !firstContext.verificationSucceeded &&
                firstContext.verifiedItsAid == 0 &&
                firstContext.verifiedCertificateIdHex.empty() &&
                firstContext.verifiedSsp.empty(),
            "FIRST_CONTEXT_HAS_NO_PRESEEDED_SECURITY_EVIDENCE");

        const auto firstVerify =
            VerifyEnvelope(verifier, envelope, firstContext);

        Require(
            firstVerify.report == sec::VerificationReport::Success,
            "FIRST_V3_VERIFICATION_SUCCESS");

        Require(
            firstContext.verificationPerformed &&
                firstContext.verificationSucceeded &&
                firstContext.verifiedItsAid == kSremAid,
            "FIRST_V3_EVIDENCE_PUBLISHED_TO_PACKET_CONTEXT");

        Require(
            firstContext.verifiedSsp == kAuthorizedSsp,
            "FIRST_AUTHENTICATED_SREM_SSP");

        Require(
            firstVerify.certificate_id.has_value() &&
                !firstContext.verifiedCertificateIdHex.empty(),
            "FIRST_VERIFIED_CERTIFICATE_ID");

        const auto firstPayload = ExtractSremPayload(envelope);

        Require(
            firstPayload == encoded.bytes,
            "SREM_V3_PAYLOAD_BYTE_EXACT");

        ns3::SremReplayContext replay{};
        ns3::SremReceiveMetadata firstMetadata{};
        ns3::SremMessage firstDelivered{};
        CaptureConsumer consumer{};

        const bool firstAccepted = ns3::SremRxPipeline::Process(
            firstContext,
            firstPayload,
            firstDelivered,
            firstMetadata,
            replay,
            consumer);

        Require(firstAccepted, "FIRST_SREM_RX_ACCEPTED");

        Require(
            firstContext.pipelineStage == ns3::PipelineStage::DELIVER,
            "FIRST_SREM_RX_REACHES_DELIVER");

        Require(
            consumer.calls == 1,
            "FIRST_SREM_RX_CONSUMER_CALLED_ONCE");

        Require(
            firstDelivered.requestor.stationId == kRequestorStationId &&
                firstDelivered.sequenceNumber == sourceMessage.sequenceNumber &&
                firstDelivered.requests.has_value() &&
                firstDelivered.requests->size() == 1,
            "FIRST_SREM_RX_DECODED_MESSAGE_FIELDS");

        Require(
            consumer.receivedMetadata.receivedAtSimUs == 123456 &&
                consumer.receivedMetadata.senderNodeId == kSenderNodeId &&
                consumer.receivedMetadata.senderStationId ==
                    kRequestorStationId,
            "FIRST_SREM_RX_METADATA");

        Require(
            replay.database.size() == 1,
            "FIRST_SREM_RX_REPLAY_ENTRY_CREATED");

        // ------------------------------------------------------------
        // 4. Second reception: same signed message, new PacketContext,
        //    but the same replay database.
        // ------------------------------------------------------------

        ns3::PacketContext duplicateContext = MakeTransportContext(now);

        const auto duplicateVerify =
            VerifyEnvelope(verifier, envelope, duplicateContext);

        Require(
            duplicateVerify.report == sec::VerificationReport::Success &&
                duplicateContext.verificationSucceeded,
            "DUPLICATE_V3_VERIFICATION_SUCCESS");

        Require(
            duplicateContext.verifiedCertificateIdHex ==
                firstContext.verifiedCertificateIdHex,
            "DUPLICATE_USES_SAME_VERIFIED_CERTIFICATE");

        const auto duplicatePayload = ExtractSremPayload(envelope);

        Require(
            duplicatePayload == encoded.bytes,
            "DUPLICATE_PAYLOAD_BYTE_EXACT");

        ns3::SremReceiveMetadata duplicateMetadata{};
        ns3::SremMessage duplicateMessage{};

        const bool duplicateAccepted = ns3::SremRxPipeline::Process(
            duplicateContext,
            duplicatePayload,
            duplicateMessage,
            duplicateMetadata,
            replay,
            consumer);

        Require(
            !duplicateAccepted &&
                duplicateContext.reason == "srem_duplicate",
            "SREM_DUPLICATE_REJECTED");

        Require(
            duplicateContext.pipelineResult ==
                ns3::PipelineResult::DROP,
            "SREM_DUPLICATE_MARKED_DROP");

        Require(
            duplicateContext.pipelineStage ==
                ns3::PipelineStage::REPLAY,
            "SREM_DUPLICATE_REJECTED_AT_REPLAY");

        Require(
            consumer.calls == 1,
            "SREM_DUPLICATE_NOT_DELIVERED");

        Require(
            replay.database.size() == 1,
            "SREM_DUPLICATE_DID_NOT_CREATE_REPLAY_ENTRY");

        // ------------------------------------------------------------
        // 5. Tampering: alter the signed payload but retain the
        //    original signature.
        // ------------------------------------------------------------

        sec::SecuredMessage tamperedEnvelope{envelope};

        auto* tamperedV3 =
            boost::get<v3::SecuredMessage>(&tamperedEnvelope);

        Require(
            tamperedV3 != nullptr,
            "TAMPER_SETUP_V3_ENVELOPE");

        const std::string alteredText =
            "SREM-V3-RUNTIME-TAMPERED";

        const vanetza::ByteBuffer alteredPayload(
            alteredText.begin(),
            alteredText.end());

        tamperedV3->set_payload(alteredPayload);

        ns3::PacketContext tamperedContext = MakeTransportContext(now);

        const auto tamperedVerify =
            VerifyEnvelope(verifier, tamperedEnvelope, tamperedContext);

        Require(
            tamperedVerify.report ==
                sec::VerificationReport::False_Signature,
            "TAMPERED_V3_SIGNATURE_REJECTED");

        Require(
            tamperedContext.verificationPerformed &&
                !tamperedContext.verificationSucceeded,
            "TAMPERED_V3_FAILURE_RECORDED");

        Require(
            tamperedContext.verifiedCertificateIdHex.empty() &&
                tamperedContext.verifiedSsp.empty(),
            "TAMPERED_V3_SECURITY_EVIDENCE_CLEARED");

        const auto tamperedExtracted =
            ExtractSremPayload(tamperedEnvelope);

        Require(
            tamperedExtracted != encoded.bytes,
            "TAMPERED_PAYLOAD_DIFFERS_FROM_ORIGINAL");

        ns3::SremReceiveMetadata tamperedMetadata{};
        ns3::SremMessage tamperedMessage{};

        const auto replayEntriesBeforeTamperedRx =
            replay.database.size();

        const bool tamperedAccepted = ns3::SremRxPipeline::Process(
            tamperedContext,
            tamperedExtracted,
            tamperedMessage,
            tamperedMetadata,
            replay,
            consumer);

        Require(
            !tamperedAccepted &&
                tamperedContext.reason ==
                    "srem_security_verification_failed",
            "TAMPERED_SREM_REJECTED_AT_VERIFY");

        Require(
            tamperedContext.pipelineStage == ns3::PipelineStage::VERIFY,
            "TAMPERED_SREM_DID_NOT_REACH_DECODE");

        Require(
            consumer.calls == 1,
            "TAMPERED_SREM_NOT_DELIVERED");

        Require(
            replay.database.size() == replayEntriesBeforeTamperedRx,
            "TAMPERED_SREM_DID_NOT_MODIFY_REPLAY_STATE");

        std::cout
            << "SREM_RX_E2E_BYTE_EXACT=PASS\n"
            << "SREM_RX_E2E_FIRST_DELIVERY=PASS\n"
            << "SREM_RX_E2E_DUPLICATE_REJECTED=PASS\n"
            << "SREM_RX_E2E_TAMPER_REJECTED=PASS\n"
            << "SREM_RX_E2E_NO_TAMPER_DELIVERY=PASS\n"
            << "SREM_RX_E2E=PASS\n";

        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "SREM_RX_E2E=FAIL ERROR="
            << error.what()
            << '\n';
        return 1;
    }
}
