#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.h"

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
constexpr vanetza::ItsAid kCamAid = 36;

class SingleCredentialProvider final
    : public ns3::ActiveCredentialProvider
{
public:
    explicit SingleCredentialProvider(
        ns3::VehicleCredential credential)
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

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(
            argc == 3,
            "usage: test_srem_v3_sign_verify_runtime "
            "<signing-srem-run> <wrong-srem-trust-run>");

        const fs::path run{argv[1]};
        const fs::path wrongTrustRun{argv[2]};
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
            "srem-ticket-000",
            "veh0",
            0,
            (run / "issued-tickets/srem-only/veh0-ticket-000.cert")
                .string(),
            (run / "issued-tickets/srem-only/veh0-ticket-000.pem")
                .string());

        SingleCredentialProvider credentialProvider(
            std::move(credential));
        ns3::FileCredentialMaterialResolver materialResolver;
        ns3::DenmV3SignService signer(
            runtime,
            position,
            63801,
            credentialProvider,
            materialResolver,
            run.string());

        const std::vector<std::uint8_t> payload{0x01, 0x02, 0x03, 0x04};

        sec::SignRequest signRequest{};
        signRequest.its_aid = kSremAid;
        signRequest.plain_message[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer(payload.begin(), payload.end());

        const auto signConfirm = signer.sign(std::move(signRequest));
        Require(
            signConfirm.secured_message.has_value(),
            "SREM V3 signing failed");

        const auto* signedV3 = boost::get<v3::SecuredMessage>(
            &*signConfirm.secured_message);
        Require(
            signedV3 != nullptr &&
                signedV3->is_signed() &&
                signedV3->its_aid() == kSremAid,
            "SREM V3 signer returned an invalid envelope");

        // A SREM-only ticket must not be usable for CAM.
        sec::SignRequest camRequest{};
        camRequest.its_aid = kCamAid;
        camRequest.plain_message[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer(payload.begin(), payload.end());
        const auto camConfirm = signer.sign(std::move(camRequest));
        const bool camRejected =
            !camConfirm.secured_message.has_value();
        Require(
            camRejected,
            "SREM-only credential was accepted for CAM signing");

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
            ""
        );

        const sec::SecuredMessage envelope{*signedV3};
        const sec::SecuredMessageView view{envelope};
        const sec::VerifyRequest verifyRequest{view};

        // Vehicle profile must reject SREM AID 638 even when configured
        // with a valid PKI and CRL directory.
        ns3::DenmV3VerifyService vehicleProfileVerifier(
            runtime,
            position,
            run.string(),
            (run / "revocation").string(),
            ns3::DenmV3VerifyProfile::Vehicle);

        ns3::PacketContext vehicleContext{};
        sec::VerifyConfirm vehicleProfileConfirm{};
        {
            ns3::RxBridgeContext::Scope scope(&vehicleContext);
            vehicleProfileConfirm =
                vehicleProfileVerifier.verify(verifyRequest);
        }

        const bool vehicleRejectsSremAid =
            vehicleProfileConfirm.report ==
                sec::VerificationReport::Configuration_Problem &&
            vehicleContext.verificationPerformed &&
            !vehicleContext.verificationSucceeded &&
            vehicleContext.verifiedItsAid == kSremAid;

        // Verify the exact same AID=638 signed envelope using a second,
        // independently issued SREM trust domain. This must reach the SREM
        // verifier, not fail at the profile/AID dispatch gate.
        ns3::V2xV3VerifyService wrongTrustVerifier(
            runtime,
            position,
            wrongTrustRun.string(),
            "",
            "",
            "",
            (wrongTrustRun / "revocation").string(),
            "",
            "",
            ""
        );

        ns3::PacketContext wrongTrustContext{};
        sec::VerifyConfirm wrongTrustConfirm{};
        {
            ns3::RxBridgeContext::Scope scope(&wrongTrustContext);
            wrongTrustConfirm =
                wrongTrustVerifier.verify(verifyRequest);
        }

        const bool wrongTrustRejected =
            wrongTrustConfirm.report !=
                sec::VerificationReport::Success &&
            wrongTrustContext.verificationPerformed &&
            !wrongTrustContext.verificationSucceeded &&
            wrongTrustContext.verifiedItsAid == kSremAid;

        ns3::PacketContext context{};
        sec::VerifyConfirm confirm{};
        {
            ns3::RxBridgeContext::Scope scope(&context);
            confirm = verifier.verify(verifyRequest);
        }

        const bool correctTrustAccepted =
            confirm.report == sec::VerificationReport::Success &&
            context.verificationPerformed &&
            context.verificationSucceeded &&
            context.verifiedItsAid == kSremAid;

const vanetza::ByteBuffer expectedSremPermissions{
    0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};

const std::vector<std::uint8_t> expectedPacketSsp{
    0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};

const bool confirmAidCorrect =
    confirm.its_aid == kSremAid;

const bool confirmPermissionsCorrect =
    confirm.permissions == expectedSremPermissions;

const bool packetSspTransferred =
    context.verifiedSsp == expectedPacketSsp;

// Tamper with the payload while retaining the original signature.
sec::SecuredMessage tamperedEnvelope{envelope};
auto* tamperedV3 =
    boost::get<v3::SecuredMessage>(&tamperedEnvelope);

Require(
    tamperedV3 != nullptr,
    "SREM tamper setup failed: not a V3 envelope");

const std::string alteredText = "SREM-V3-RUNTIME-TAMPERED";
const vanetza::ByteBuffer alteredPayload(
    alteredText.begin(), alteredText.end());
tamperedV3->set_payload(alteredPayload);

const sec::SecuredMessageView tamperedView{tamperedEnvelope};
const sec::VerifyRequest tamperedRequest{tamperedView};

ns3::PacketContext tamperedContext{};
sec::VerifyConfirm tamperedConfirm{};
{
    ns3::RxBridgeContext::Scope scope(&tamperedContext);
    tamperedConfirm = verifier.verify(tamperedRequest);
}

const bool tamperedRejected =
    tamperedConfirm.report ==
        sec::VerificationReport::False_Signature &&
    tamperedContext.verificationPerformed &&
    !tamperedContext.verificationSucceeded &&
    tamperedContext.verifiedSsp.empty();


                const bool successCertificateIdPublished =
            confirm.certificate_id.has_value() &&
            !context.verifiedCertificateIdHex.empty();

        const bool wrongTrustFailureEvidenceCleared =
            wrongTrustContext.verifiedCertificateIdHex.empty() &&
            wrongTrustContext.verifiedSsp.empty();

        const bool tamperedFailureEvidenceCleared =
            tamperedContext.verifiedCertificateIdHex.empty() &&
            tamperedContext.verifiedSsp.empty();

const bool passed =
    camRejected &&
    vehicleRejectsSremAid &&
    correctTrustAccepted &&
    wrongTrustRejected &&
    confirmAidCorrect &&
    confirmPermissionsCorrect &&
    packetSspTransferred &&
    tamperedRejected &&
            successCertificateIdPublished &&
            wrongTrustFailureEvidenceCleared &&
            tamperedFailureEvidenceCleared;

        std::cout
            << "SREM_V3_VERIFY_REPORT="
            << static_cast<std::uint32_t>(confirm.report)
            << '\n'
            << "SREM_V3_CONTEXT_PERFORMED="
            << (context.verificationPerformed ? 1 : 0)
            << '\n'
            << "SREM_V3_CONTEXT_SUCCESS="
            << (context.verificationSucceeded ? 1 : 0)
            << '\n'
            << "SREM_V3_CONTEXT_AID="
            << context.verifiedItsAid
            << '\n'
            << "SREM_ONLY_CAM_REJECTED="
            << (camRejected ? "PASS" : "FAIL")
            << '\n'
            << "VEHICLE_PROFILE_REJECTS_SREM_AID="
            << (vehicleRejectsSremAid ? "PASS" : "FAIL")
            << '\n'
            << "SREM_CORRECT_TRUST_ANCHOR_ACCEPTED="
            << (correctTrustAccepted ? "PASS" : "FAIL")
            << '\n'
            << "SREM_WRONG_TRUST_ANCHOR_REPORT="
            << static_cast<std::uint32_t>(wrongTrustConfirm.report)
            << '\n'
            << "SREM_WRONG_TRUST_ANCHOR_REJECTED="
            << (wrongTrustRejected ? "PASS" : "FAIL")
            << '\n'
            << "SREM_V3_SIGN_VERIFY="
            << (passed ? "PASS" : "FAIL")
            << '\n';

        std::cout
            << "SREM_VERIFY_CONFIRM_AID="
            << (confirmAidCorrect ? "PASS" : "FAIL") << '\n'
            << "SREM_VERIFY_CONFIRM_PERMISSIONS="
            << (confirmPermissionsCorrect ? "PASS" : "FAIL") << '\n'
            << "SREM_PACKET_CONTEXT_SSP_TRANSFER="
            << (packetSspTransferred ? "PASS" : "FAIL") << '\n'
            << "SREM_TAMPER_REJECTED="
            << (tamperedRejected ? "PASS" : "FAIL") << '\n';


        std::cout
            << "SREM_SUCCESS_CERTIFICATE_ID_PUBLISHED="
            << (successCertificateIdPublished ? "PASS" : "FAIL") << '\n'
            << "SREM_WRONG_TRUST_FAILURE_EVIDENCE_CLEARED="
            << (wrongTrustFailureEvidenceCleared ? "PASS" : "FAIL") << '\n'
            << "SREM_TAMPER_FAILURE_EVIDENCE_CLEARED="
            << (tamperedFailureEvidenceCleared ? "PASS" : "FAIL") << '\n'
            << "SREM_WRONG_TRUST_CONFIRM_CERTIFICATE_ID_PRESENT="
            << (wrongTrustConfirm.certificate_id.has_value() ? 1 : 0) << '\n'
            << "SREM_WRONG_TRUST_CONFIRM_PERMISSIONS_SIZE="
            << wrongTrustConfirm.permissions.size() << '\n'
            << "SREM_TAMPER_CONFIRM_CERTIFICATE_ID_PRESENT="
            << (tamperedConfirm.certificate_id.has_value() ? 1 : 0) << '\n'
            << "SREM_TAMPER_CONFIRM_PERMISSIONS_SIZE="
            << tamperedConfirm.permissions.size() << '\n';

        return passed ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "SREM_V3_SIGN_VERIFY=FAIL ERROR="
            << error.what()
            << '\n';
        return 1;
    }
}
