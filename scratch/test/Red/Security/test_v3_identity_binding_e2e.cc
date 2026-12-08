// C ITS Node declarations must precede ns3 headers that import ns3 names globally.
#include <vanetza/asn1/its/NodeAttributeSet-addGrpC.h>
#include <vanetza/asn1/its/NodeLink.h>

#include "vanetza_integration/cam/types/cam_input.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/context/vehicle_security/replay/replay_context.h"
#include "vanetza_integration/cpm/codec/cpm_uper_encoder.h"
#include "vanetza_integration/cpm/reception/cpm_reception_queue.h"
#include "vanetza_integration/cpm/replay/cpm_replay_context.h"
#include "vanetza_integration/cpm/rx/cpm_rx_pipeline.h"
#include "vanetza_integration/cpm/transport/cpm_transport_policy.h"
#include "vanetza_integration/cpm/types/cpm_input.h"
#include "vanetza_integration/denm/rx/denm_rx_pipeline.h"
#include "vanetza_integration/denm/types/denm_input.h"
#include "vanetza_integration/rx/rx_verify/rx_verify.h"
#include "vanetza_integration/spatem/rx/spatem_rx_pipeline.h"
#include "vanetza_integration/spatem/replay/spatem_replay_context.h"
#include "vanetza_integration/spatem/types/spatem_input.h"
#include "vanetza_integration/wrappers/vanetza/cam/vanetza_cam_codec.h"
#include "vanetza_integration/wrappers/vanetza/denm/vanetza_denm_codec.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/spatem/spatem_asn1_builder.h"
#include "vanetza_integration/wrappers/vanetza/spatem/uper/spatem_uper_encoder.h"

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/backend_openssl.hpp>
#include <vanetza/security/persistence.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/sign_service.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/v3/sign_header_policy.hpp>
#include <vanetza/security/v3/sign_service.hpp>
#include <vanetza/security/v3/static_certificate_provider.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/variant/get.hpp>
#include <ns3/core-module.h>
#include <ns3/network-module.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace sec = vanetza::security;
namespace v3 = vanetza::security::v3;

namespace {

constexpr std::uint32_t kSenderStationId = 9001;
constexpr std::uint32_t kReceiverStationId = 9002;
constexpr std::uint32_t kMismatchedStationId = 9003;
constexpr std::uint16_t kCamBtpPort = 2001;
constexpr std::uint16_t kDenmBtpPort = 2002;
constexpr std::uint16_t kSpatemBtpPort = 2004;

struct DomainPaths
{
    fs::path pki;
    fs::path crl;
    fs::path root_certificate;
    fs::path aa_certificate;
    fs::path ticket_certificate;
    fs::path ticket_private_key;
};

struct Verification
{
    sec::VerifyConfirm confirm;
    ns3::PacketContext context;
};

struct PipelineOutcome
{
    bool processed;
    ns3::PacketContext context;
    std::size_t replay_entries;
    std::size_t queued_messages;
};

void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

vanetza::Clock::time_point CurrentItsTime()
{
    return vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
}

std::int64_t ItsMilliseconds(vanetza::Clock::time_point now)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
}

DomainPaths MakeDomainPaths(const std::string& profile, const fs::path& run)
{
    DomainPaths paths;
    paths.crl = run / "revocation";

    if (profile == "vehicle-dual-aid")
    {
        paths.pki = run;
        paths.root_certificate = run / "certificate-chain/root.cert";
        paths.aa_certificate = run / "certificate-chain/aa.cert";
        paths.ticket_certificate =
            run / "issued-tickets/dual-aid/veh0-ticket-000.cert";
        paths.ticket_private_key =
            run / "issued-tickets/dual-aid/veh0-ticket-000.pem";
    }
    else if (profile == "spatem-rsu")
    {
        paths.pki = run / "ns3-runtime";
        paths.root_certificate = paths.pki / "spatem-root.cert";
        paths.aa_certificate = paths.pki / "spatem-aa.cert";
        paths.ticket_certificate = paths.pki / "spatem-rsu-ticket-000.cert";
        paths.ticket_private_key = paths.pki / "spatem-rsu-ticket-000.pem";
    }
    else
    {
        paths.pki = run / "cpm-runtime";
        paths.root_certificate = paths.pki / "cpm-root.cert";
        paths.aa_certificate = paths.pki / "cpm-aa.cert";
        paths.ticket_certificate = paths.pki / "cpm-rsu-ticket-000.cert";
        paths.ticket_private_key = paths.pki / "cpm-rsu-ticket-000.pem";
    }
    return paths;
}

std::vector<vanetza::ItsAid> ProfileAids(const std::string& profile)
{
    if (profile == "vehicle-dual-aid")
    {
        return {36, 37};
    }
    if (profile == "spatem-rsu")
    {
        return {137};
    }
    return {639};
}

vanetza::ByteBuffer Permissions(vanetza::ItsAid aid)
{
    switch (aid)
    {
    case 36:
        return {0x01, 0x00, 0x00};
    case 37:
        return {0x01, 0x00, 0x00, 0x00};
    case 137:
        return {0x01, 0x80};
    default:
        return {0x01};
    }
}

std::vector<std::uint8_t> BuildPayload(
    vanetza::ItsAid aid, vanetza::Clock::time_point now)
{
    if (aid == 36)
    {
        CamInput input{};
        input.stationId = kSenderStationId;
        input.latitude = 38.7223;
        input.longitude = -9.1393;
        input.speed = 12.5;
        input.heading = 90.0;
        input.generationDeltaTime = 100;
        const auto encoded = VanetzaCamCodec::Encode(input);
        Require(encoded.success && !encoded.bytes.empty(), "CAM payload encoding failed");
        return encoded.bytes;
    }

    if (aid == 37)
    {
        DenmInput input{};
        input.action = DenmManagementAction::NEW;
        input.actionId.originatingStationId = kSenderStationId;
        input.actionId.sequenceNumber = 1;
        input.detectionTimeItsMs = ItsMilliseconds(now);
        input.referenceTimeItsMs = ItsMilliseconds(now);
        input.eventPosition.latitude = 38.7223;
        input.eventPosition.longitude = -9.1393;
        input.informationQuality = 1;
        input.eventType.causeCode = 2;
        const auto encoded = VanetzaDenmCodec::Encode(input);
        Require(encoded.success && !encoded.bytes.empty(), "DENM payload encoding failed");
        return encoded.bytes;
    }

    if (aid == 137)
    {
        SpatemInput input{};
        input.stationId = kSenderStationId;
        SpatemIntersection intersection;
        intersection.intersectionId = 42;
        ItsUtcTimeReference utc_reference;
        std::string time_error;
        Require(ItsStartTimeParser::ConvertToUtc(
                    now, utc_reference, time_error),
                "SPATEM UTC conversion failed: " + time_error);
        intersection.minuteOfYear = utc_reference.minuteOfYear;
        intersection.dSecond = utc_reference.dSecond;
        SpatemMovement movement;
        movement.signalGroup = 1;
        SpatemMovementEvent event;
        event.phaseState = SpatemMovementPhaseState::PROTECTED_MOVEMENT_ALLOWED;
        movement.events.push_back(event);
        intersection.movements.push_back(movement);
        input.intersections.push_back(intersection);
        const auto asn = SpatemAsn1Builder::Build(input);
        Require(static_cast<bool>(asn), "SPATEM ASN.1 building failed");
        const auto encoded = SpatemUperEncoder::Encode(*asn);
        Require(encoded.success && !encoded.bytes.empty(), "SPATEM payload encoding failed");
        return encoded.bytes;
    }

    CpmInput input{};
    input.station.stationId = kSenderStationId;
    input.station.origin = CpmRoadSideUnitStationData{};
    input.referenceTimeItsMs = ItsMilliseconds(now);
    input.referencePosition.latitudeDeg = 41.3852;
    input.referencePosition.longitudeDeg = -8.4328;
    input.knownObjectCount = 1;
    CpmPerceivedObject object;
    object.objectId = 501;
    object.measurementDeltaTimeMs = -12;
    object.position.xEast.value = 12.0;
    object.position.yNorth.value = -3.5;
    object.objectAgeMs = 400;
    input.perceivedObjects.push_back(object);
    const auto encoded = CpmUperEncoder::Encode(input);
    Require(encoded.success && !encoded.bytes.empty(), "CPM payload encoding failed");
    return encoded.bytes;
}

sec::SecuredMessage SignPayload(
    const DomainPaths& paths,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position,
    vanetza::ItsAid aid,
    const std::vector<std::uint8_t>& payload)
{
    const auto root = v3::load_certificate_from_file(paths.root_certificate.string());
    const auto aa = v3::load_certificate_from_file(paths.aa_certificate.string());
    const auto ticket = v3::load_certificate_from_file(paths.ticket_certificate.string());
    const auto private_key = sec::load_private_key_from_pem_file(
        paths.ticket_private_key.string());

    sec::BackendOpenSsl backend;
    v3::TrustStore trust_store;
    trust_store.insert(root);
    v3::IssuerMemoryLookup issuer_lookup;
    Require(issuer_lookup.insert(aa) && issuer_lookup.insert(root),
            "E2E issuer lookup setup failed");
    v3::DefaultLocationChecker location_checker;
    v3::DefaultCertificateValidator validator;
    validator.use_runtime(&runtime);
    validator.use_position_provider(&position);
    validator.use_location_checker(&location_checker);
    validator.use_issuer_lookup(&issuer_lookup);
    validator.use_trust_store(&trust_store);

    v3::StaticCertificateProvider provider(ticket, private_key);
    v3::DefaultSignHeaderPolicy policy(runtime, position, provider);
    policy.request_certificate();
    v3::StraightSignService signer(provider, backend, policy, validator);

    sec::SignRequest request{};
    request.its_aid = aid;
    request.permissions = Permissions(aid);
    request.plain_message[vanetza::OsiLayer::Application] =
        vanetza::ByteBuffer(payload.begin(), payload.end());
    const auto confirmation = signer.sign(std::move(request));
    Require(confirmation.secured_message.has_value(), "E2E signing failed");
    const auto* signed_v3 = boost::get<v3::SecuredMessage>(
        &*confirmation.secured_message);
    Require(signed_v3 && signed_v3->is_signed() && signed_v3->its_aid() == aid,
            "E2E signer returned an invalid envelope");
    return sec::SecuredMessage{*signed_v3};
}

std::unique_ptr<ns3::V2xV3VerifyService> MakeVerifier(
    const std::string& profile,
    const DomainPaths& paths,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position)
{
    if (profile == "vehicle-dual-aid")
    {
        return std::make_unique<ns3::V2xV3VerifyService>(
            runtime, position,
            paths.pki.string(), "", "", "",
            paths.crl.string(), "", "", "");
    }
    if (profile == "spatem-rsu")
    {
        return std::make_unique<ns3::V2xV3VerifyService>(
            runtime, position,
            "", paths.pki.string(), "", "",
            "", paths.crl.string(), "", "");
    }
    return std::make_unique<ns3::V2xV3VerifyService>(
        runtime, position,
        "", "", paths.pki.string(), "",
        "", "", paths.crl.string(), "");
}

Verification VerifyEnvelope(
    ns3::V2xV3VerifyService& verifier,
    const sec::SecuredMessage& envelope)
{
    const sec::SecuredMessageView view{envelope};
    const sec::VerifyRequest request{view};
    ns3::PacketContext context;
    const auto confirm = [&]()
    {
        ns3::RxBridgeContext::Scope scope(&context);
        return verifier.verify(request);
    }();
    return Verification{confirm, std::move(context)};
}

void SetupDenmRegistry(std::uint32_t sender_station)
{
    auto& registry = ns3::VehicleRegistry::Instance();
    registry.Clear();
    auto* sender = registry.CreateOrGet(0, "sender");
    auto* receiver = registry.CreateOrGet(0, "receiver");
    Require(sender && receiver, "DENM registry setup failed");
    sender->identity.vehId = "sender";
    sender->identity.nodeId = 1;
    sender->identity.stationId = sender_station;
    receiver->identity.vehId = "receiver";
    receiver->identity.nodeId = 2;
    receiver->identity.stationId = kReceiverStationId;
    registry.RegisterNodeId(0, "sender", 1);
    registry.RegisterStationId(0, "sender", sender_station);
    registry.RegisterNodeId(0, "receiver", 2);
    registry.RegisterStationId(0, "receiver", kReceiverStationId);
    const ns3::GeoNetMid mid{0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    const ns3::Mac48Address link_mac("00:00:00:00:00:01");
    registry.RegisterMid(mid, *sender);
    registry.RegisterLinkMac(link_mac, *sender);
}

ns3::PacketContext MakeBaseContext(
    vanetza::ItsAid aid,
    const ns3::PacketContext& verified,
    const std::vector<std::uint8_t>& payload,
    vanetza::Clock::time_point now)
{
    ns3::PacketContext context = verified;
    context.pipelineStage = ns3::PipelineStage::NONE;
    context.pipelineResult = ns3::PipelineResult::NONE;
    context.reason.clear();
    context.senderVehId = "sender";
    context.senderNodeId = 1;
    context.senderStationId = kSenderStationId;
    context.receiverVehId = "receiver";
    context.receiverNodeId = 2;
    context.receiverStationId = kReceiverStationId;
    context.btpDestinationPort = aid == 36 ? kCamBtpPort :
        aid == 37 ? kDenmBtpPort :
        aid == 137 ? kSpatemBtpPort : ns3::kCpmBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = aid;
    context.geonet.hasSenderMid = true;
    context.geonet.senderMid = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    context.geonet.hasSenderLinkMac = true;
    context.geonet.senderLinkMac = ns3::Mac48Address("00:00:00:00:00:01");
    context.itsTimestampMs = ItsMilliseconds(now);
    context.payload.type = ns3::PayloadType::RAW;
    context.payload.bytes = payload;
    return context;
}

PipelineOutcome RunPipeline(
    vanetza::ItsAid aid,
    const ns3::PacketContext& base,
    const std::vector<std::uint8_t>& payload,
    const std::string& case_name,
    const vanetza::security::HashedId8& certificate_id,
    vanetza::Clock::time_point now)
{
    ns3::PacketContext context = base;
    context.senderStationId = case_name == "TICKET_A_ENDPOINT_B"
        ? kMismatchedStationId : kSenderStationId;
    auto& identities = ns3::V2xV3IdentityRegistry::Instance();
    identities.Clear();

    if (case_name == "MISSING_ID")
    {
        context.verifiedCertificateIdHex.clear();
    }
    else if (case_name != "UNREGISTERED_ID")
    {
        std::string error;
        Require(identities.Register(certificate_id, kSenderStationId, error),
                "E2E identity registration failed: " + error);
    }

    if (aid == 36)
    {
        context.AdvancePipeline(ns3::PipelineStage::VERIFY);
        ns3::VehicleState sender{};
        ns3::VehicleState receiver{};
        sender.identity.stationId = context.senderStationId;
        receiver.identity.stationId = kReceiverStationId;
        const bool processed = RxVerify::Process(
            context, {}, {}, sender, receiver);
        if (processed)
        {
            context.MarkSuccess();
        }
        return {processed, std::move(context), 0, 0};
    }

    if (aid == 37)
    {
        SetupDenmRegistry(context.senderStationId);
        ns3::DenmRxPipeline::Process(context, payload);
        return {
            context.pipelineStage == ns3::PipelineStage::DELIVER &&
                context.pipelineResult == ns3::PipelineResult::OK,
            std::move(context), 0, 0};
    }

    if (aid == 137)
    {
        SpatemMessage message{};
        ns3::SpatemReplayContext replay;
        const bool processed = ns3::SpatemRxPipeline::Process(
            context, payload, message, replay);
        return {processed, std::move(context), replay.database.size(), 0};
    }

    CpmMessage message{};
    ns3::CpmReplayContext replay;
    ns3::CpmReceptionQueue queue;
    const bool processed = ns3::CpmRxPipeline::Process(
        context, payload, message,
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count(),
        replay, queue);
    return {processed, std::move(context), replay.fingerprints.size(), queue.Size()};
}

bool CheckBindingCase(
    vanetza::ItsAid aid,
    const std::string& case_name,
    const ns3::PacketContext& base,
    const std::vector<std::uint8_t>& payload,
    const vanetza::security::HashedId8& certificate_id,
    vanetza::Clock::time_point now)
{
    const PipelineOutcome outcome = RunPipeline(
        aid, base, payload, case_name, certificate_id, now);
    const bool positive = case_name == "VALID";
    const bool stage_correct = positive
        ? (aid == 36
            ? outcome.context.pipelineStage == ns3::PipelineStage::VERIFY
            : outcome.context.pipelineStage == ns3::PipelineStage::DELIVER)
        : outcome.context.pipelineStage == ns3::PipelineStage::VERIFY;
    const bool reason_expected = positive
        ? outcome.context.reason.empty()
        : outcome.context.reason ==
            (case_name == "MISSING_ID"
                ? "v3_certificate_identity_missing"
                : case_name == "UNREGISTERED_ID"
                    ? "v3_certificate_identity_unregistered"
                    : "v3_certificate_identity_mismatch");
    const bool passed = outcome.processed == positive &&
        stage_correct && reason_expected &&
        (!positive
            ? outcome.context.pipelineResult == ns3::PipelineResult::DROP &&
                outcome.replay_entries == 0 && outcome.queued_messages == 0
            : true);
    std::cout << "E2E_AID_" << aid << "_" << case_name << "="
              << (passed ? "PASS" : "FAIL")
              << " stage=" << ns3::ToString(outcome.context.pipelineStage)
              << " reason=" << outcome.context.reason << '\n';
    return passed;
}

bool CheckRevokedAa(
    vanetza::ItsAid aid,
    const DomainPaths& paths,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position,
    const std::vector<std::uint8_t>& payload)
{
    const auto envelope = SignPayload(paths, runtime, position, aid, payload);
    const std::string profile = aid == 36 || aid == 37
        ? "vehicle-dual-aid" : aid == 137 ? "spatem-rsu" : "cpm-rsu";
    auto verifier = MakeVerifier(profile, paths, runtime, position);
    const auto verified = VerifyEnvelope(*verifier, envelope);
    const bool passed = verified.context.verificationPerformed &&
        !verified.context.verificationSucceeded &&
        verified.confirm.report == sec::VerificationReport::Invalid_Certificate;
    std::cout << "E2E_AID_" << aid << "_REVOKED_AA="
              << (passed ? "PASS" : "FAIL")
              << " report=" << static_cast<unsigned>(verified.confirm.report)
              << '\n';
    return passed;
}

bool CheckExpiredCrl(
    const std::string& profile,
    vanetza::ItsAid aid,
    const DomainPaths& paths,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position,
    const std::vector<std::uint8_t>& payload)
{
    const auto envelope = SignPayload(paths, runtime, position, aid, payload);
    auto verifier = MakeVerifier(profile, paths, runtime, position);
    const auto before_expiry = VerifyEnvelope(*verifier, envelope);
    Require(before_expiry.confirm.report == sec::VerificationReport::Success,
            "short-lived CRL did not verify before expiry");
    runtime.trigger(std::chrono::seconds(60));
    const auto after_expiry = VerifyEnvelope(*verifier, envelope);
    const bool passed =
        after_expiry.confirm.report ==
            sec::VerificationReport::Configuration_Problem &&
        after_expiry.context.reason == "crl_unavailable";
    std::cout << "E2E_AID_" << aid << "_EXPIRED_CRL="
              << (passed ? "PASS" : "FAIL")
              << " report=" << static_cast<unsigned>(after_expiry.confirm.report)
              << " reason=" << after_expiry.context.reason << '\n';
    return passed;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 5,
                "usage: test_v3_identity_binding_e2e PROFILE NORMAL_RUN REVOKED_RUN EXPIRING_RUN");
        const std::string profile = argv[1];
        const DomainPaths normal = MakeDomainPaths(profile, fs::path{argv[2]});
        const DomainPaths revoked = MakeDomainPaths(profile, fs::path{argv[3]});
        const DomainPaths expiring = MakeDomainPaths(profile, fs::path{argv[4]});

        const auto now = CurrentItsTime();
        vanetza::ManualRuntime normal_runtime{now};
        vanetza::ManualRuntime revoked_runtime{now};
        vanetza::ManualRuntime expiring_runtime{now};
        vanetza::PositionFix fix{};
        fix.timestamp = now;
        fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.confidence.semi_major = vanetza::units::Length::from_value(1.0);
        fix.confidence.semi_minor = vanetza::units::Length::from_value(1.0);
        fix.confidence.orientation = vanetza::units::TrueNorth::from_value(0.0);
        vanetza::StoredPositionProvider position;
        position.position_fix(fix);

        unsigned passed = 0;
        unsigned failed = 0;
        const auto aids = ProfileAids(profile);
        for (const auto aid : aids)
        {
            const auto payload = BuildPayload(aid, now);
            const auto envelope = SignPayload(
                normal, normal_runtime, position, aid, payload);
            auto verifier = MakeVerifier(
                profile, normal, normal_runtime, position);
            const auto verified = VerifyEnvelope(*verifier, envelope);
            Require(verified.confirm.report == sec::VerificationReport::Success,
                    "normal E2E envelope did not verify");
            Require(verified.confirm.certificate_id.has_value(),
                    "normal E2E verification omitted certificate identity");
            vanetza::security::HashedId8 certificate_id{};
            Require(V2xV3CertificateId::FromHex(
                        verified.context.verifiedCertificateIdHex, certificate_id),
                    "normal E2E certificate identity is malformed");
            const auto base = MakeBaseContext(
                aid, verified.context, payload, now);

            for (const std::string case_name :
                 {"VALID", "MISSING_ID", "UNREGISTERED_ID", "TICKET_A_ENDPOINT_B"})
            {
                CheckBindingCase(
                    aid, case_name, base, payload, certificate_id, now)
                    ? ++passed : ++failed;
            }
            CheckRevokedAa(
                aid, revoked, revoked_runtime, position, payload)
                ? ++passed : ++failed;
            expiring_runtime.reset(now);
            CheckExpiredCrl(
                profile, aid, expiring, expiring_runtime, position, payload)
                ? ++passed : ++failed;
        }

        ns3::VehicleRegistry::Instance().Clear();
        ns3::V2xV3IdentityRegistry::Instance().Clear();
        std::cout << "E2E_CASES=" << passed + failed << '\n'
                  << "E2E_PASSED=" << passed << '\n'
                  << "E2E_FAILED=" << failed << '\n'
                  << "V3_IDENTITY_BINDING_E2E="
                  << (failed == 0 ? "PASS" : "FAIL") << '\n';
        return failed == 0 ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << "V3_IDENTITY_BINDING_E2E=FAIL ERROR="
                  << error.what() << '\n';
        return 1;
    }
}
