#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/secured_message.hpp>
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

constexpr vanetza::ItsAid kSsemAid = static_cast<vanetza::ItsAid>(637);
constexpr std::uint32_t kRequestorStationId = 9001;
constexpr std::uint32_t kControllerStationId = 9002;
constexpr std::uint16_t kRegion = 1;
constexpr std::uint16_t kIntersectionId = 42;
constexpr std::uint8_t kRequestId = 7;
constexpr std::uint16_t kRole = 3;

const std::vector<std::uint8_t> kAuthorizedSsp{0x01};

class SingleCredentialProvider final : public ns3::ActiveCredentialProvider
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

void Require(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';
    if (!condition)
    {
        throw std::runtime_error(label);
    }
}

vanetza::Clock::time_point CurrentItsTime()
{
    return vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
}

ns3::SremRequestCommand MakeRequest()
{
    ns3::SremRequestCommand command;
    command.requestorStationId = kRequestorStationId;
    command.role = kRole;
    command.timestamp.minuteOfYear = 12345;
    command.timestamp.dSecond = 678;
    command.intent.intersection.region = kRegion;
    command.intent.intersection.id = kIntersectionId;
    command.intent.requestType = ns3::SremRequestType::PriorityRequest;
    command.intent.inbound.lane = 3;
    command.intent.durationMs = 5000;
    return command;
}

ns3::SsemMessage MakeSsemMessage(const ns3::SremMessage& request)
{
    const auto& sremRequest = request.requests->front();

    ns3::SsemMessage message;
    message.stationId = kControllerStationId;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 900;
    message.sequenceNumber = 1;

    ns3::SsemStatus status;
    status.sequenceNumber = sremRequest.requestId;
    status.intersection.region = kRegion;
    status.intersection.id = kIntersectionId;

    ns3::SsemStatusPackage package;
    ns3::SsemRequester requester;
    requester.stationId = kRequestorStationId;
    requester.requestId = sremRequest.requestId;
    requester.sequenceNumber = request.sequenceNumber.value_or(0);
    requester.role = kRole;
    package.requester = requester;
    package.inbound.lane = sremRequest.inbound.lane;
    package.durationMs = sremRequest.durationMs;
    package.status = ns3::SsemResponseStatus::Granted;
    status.packages.push_back(package);
    message.statuses.push_back(status);

    return message;
}

ns3::PacketContext MakeTransportContext()
{
    ns3::PacketContext context{};
    context.timestamp = 123456;
    context.senderNodeId = 7;
    context.senderStationId = kControllerStationId;
    context.receiverNodeId = 8;
    context.receiverStationId = kRequestorStationId;
    context.btpDestinationPort = 2008;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = kSsemAid;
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

std::vector<std::uint8_t> ExtractPayload(const sec::SecuredMessage& envelope)
{
    const auto packet = sec::get_payload_copy(envelope);
    const auto* cohesive = boost::get<vanetza::CohesivePacket>(&packet);
    if (!cohesive)
    {
        throw std::runtime_error("V3 payload is not a CohesivePacket");
    }
    const auto& buffer = cohesive->buffer();
    return {buffer.begin(), buffer.end()};
}

ns3::SremStatusView MakeStatusView(const ns3::SsemMessage& message)
{
    ns3::SremStatusView view;
    const auto& status = message.statuses.front();
    const auto& package = status.packages.front();
    view.region = status.intersection.region;
    view.intersectionId = status.intersection.id;
    view.requesterStationId = package.requester->stationId;
    view.requestId = package.requester->requestId;
    view.requestSequence = package.requester->sequenceNumber;
    view.role = package.requester->role;
    ns3::SremLaneAccess inbound;
    inbound.lane = package.inbound.lane;
    view.inbound = inbound;
    view.status = static_cast<std::uint16_t>(package.status);
    view.durationMs = package.durationMs;
    view.statusSequence = message.sequenceNumber.value_or(0);
    return view;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 2, "usage: test_ssem_v3_rx_e2e_runtime <vehicle-ssem-run>");

        const fs::path run{argv[1]};
        const auto now = CurrentItsTime();
        vanetza::ManualRuntime runtime{now};

        vanetza::PositionFix fix{};
        fix.timestamp = now;
        fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.confidence.semi_major = vanetza::units::Length::from_value(1.0);
        fix.confidence.semi_minor = vanetza::units::Length::from_value(1.0);
        fix.confidence.orientation =
            vanetza::units::TrueNorth::from_value(0.0);
        vanetza::StoredPositionProvider position;
        position.position_fix(fix);

        ns3::VehicleCredential credential(
            "ssem-ticket-000",
            "veh0",
            0,
            (run / "issued-tickets/rsu/veh0-ticket-000.cert").string(),
            (run / "issued-tickets/rsu/veh0-ticket-000.pem").string());
        SingleCredentialProvider credentialProvider(std::move(credential));
        ns3::FileCredentialMaterialResolver materialResolver;

        ns3::DenmV3SignService signer(
            runtime, position, kControllerStationId, credentialProvider,
            materialResolver, run.string());
        ns3::V2xV3VerifyService verifier(
            runtime, position, run.string(), "", "", "",
            (run / "revocation").string(), "", "", "");

        ns3::SremRequestManager manager;
        const auto decision = manager.Submit(MakeRequest());
        Require(
            decision.action == ns3::SremGenerationDecision::Action::Send &&
                decision.message.has_value(),
            "SREM_REQUEST_SUBMITTED");

        const auto ssemSource = MakeSsemMessage(*decision.message);
        Require(
            ns3::IsValidSsemMessage(ssemSource),
            "SSEM_SOURCE_MESSAGE_VALID");

        const auto encoded = ns3::VanetzaSsemCodec::Encode(ssemSource);
        Require(encoded.success && !encoded.bytes.empty(), "SSEM_UPER_ENCODING");

        sec::SignRequest signRequest;
        signRequest.its_aid = kSsemAid;
        signRequest.plain_message[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer(encoded.bytes.begin(), encoded.bytes.end());
        const auto signConfirm = signer.sign(std::move(signRequest));
        Require(signConfirm.secured_message.has_value(), "SSEM_V3_SIGNING");

        const auto* signedV3 =
            boost::get<v3::SecuredMessage>(&*signConfirm.secured_message);
        Require(
            signedV3 != nullptr && signedV3->is_signed() &&
                signedV3->its_aid() == kSsemAid,
            "SSEM_V3_ENVELOPE_AID_637");

        const sec::SecuredMessage envelope{*signedV3};
        ns3::PacketContext context = MakeTransportContext();
        const auto confirm = VerifyEnvelope(verifier, envelope, context);
        Require(
            confirm.report == sec::VerificationReport::Success,
            "SSEM_V3_VERIFICATION_SUCCESS");
        Require(
            context.verificationPerformed && context.verificationSucceeded &&
                context.verifiedItsAid == kSsemAid,
            "SSEM_V3_EVIDENCE_PUBLISHED");
        Require(
            context.verifiedSsp == kAuthorizedSsp,
            "SSEM_AUTHENTICATED_SSP_01");

        const auto payload = ExtractPayload(envelope);
        Require(payload == encoded.bytes, "SSEM_V3_PAYLOAD_BYTE_EXACT");

        const auto decoded = ns3::VanetzaSsemCodec::Decode(payload);
        Require(decoded.success && decoded.message.has_value(), "SSEM_UPER_DECODE");

        const auto& delivered = *decoded.message;
        Require(
            delivered.statuses.size() == 1 &&
                delivered.statuses.front().packages.size() == 1,
            "SSEM_DECODED_STATUS_STRUCTURE");
        Require(
            delivered.statuses.front().packages.front().status ==
                ns3::SsemResponseStatus::Granted,
            "SSEM_DECODED_GRANTED_STATUS");

        const auto correlation = manager.OnStatus(MakeStatusView(delivered));
        Require(correlation.matched, "SREM_SSEM_DECODED_CORRELATION");
        Require(
            correlation.reason == "granted",
            "SREM_SSEM_CORRELATION_REASON_GRANTED");

        std::cout << "SSEM_V3_RX_E2E=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "SSEM_V3_RX_E2E=FAIL ERROR=" << error.what() << '\n';
        return 1;
    }
}
