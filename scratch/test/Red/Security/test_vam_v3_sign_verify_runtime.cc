#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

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

constexpr vanetza::ItsAid kVamAid = 638;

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
            argc == 2,
            "usage: test_vam_v3_sign_verify_runtime <vehicle-vam-run>");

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

        const auto root = v3::load_certificate_from_file(
            (run / "certificate-chain/root.cert").string());
        const auto aa = v3::load_certificate_from_file(
            (run / "certificate-chain/aa.cert").string());
        const auto ticket = v3::load_certificate_from_file(
            (run / "issued-tickets/vam-only/veh0-ticket-000.cert").string());
        const auto privateKey = sec::load_private_key_from_pem_file(
            (run / "issued-tickets/vam-only/veh0-ticket-000.pem").string());

        sec::BackendOpenSsl backend;
        v3::TrustStore trustStore;
        trustStore.insert(root);

        v3::IssuerMemoryLookup issuerLookup;
        Require(
            issuerLookup.insert(aa) && issuerLookup.insert(root),
            "VAM issuer lookup setup failed");

        v3::DefaultLocationChecker locationChecker;
        v3::DefaultCertificateValidator validator;
        validator.use_runtime(&runtime);
        validator.use_position_provider(&position);
        validator.use_location_checker(&locationChecker);
        validator.use_issuer_lookup(&issuerLookup);
        validator.use_trust_store(&trustStore);

        v3::StaticCertificateProvider provider(ticket, privateKey);
        v3::DefaultSignHeaderPolicy policy(runtime, position, provider);
        policy.request_certificate();
        v3::StraightSignService signer(
            provider, backend, policy, validator);

        const std::vector<std::uint8_t> payload{0x01, 0x02, 0x03, 0x04};
        sec::SignRequest signRequest{};
        signRequest.its_aid = kVamAid;
        signRequest.plain_message[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer(payload.begin(), payload.end());

        const auto signConfirm = signer.sign(std::move(signRequest));
        Require(
            signConfirm.secured_message.has_value(),
            "VAM V3 signing failed");

        const auto* signedV3 = boost::get<v3::SecuredMessage>(
            &*signConfirm.secured_message);
        Require(
            signedV3 != nullptr &&
                signedV3->is_signed() &&
                signedV3->its_aid() == kVamAid,
            "VAM V3 signer returned an invalid envelope");

        ns3::V2xV3VerifyService verifier(
            runtime,
            position,
            run.string(),
            "",
            "",
            (run / "revocation").string(),
            "",
            "");

        const sec::SecuredMessage envelope{*signedV3};
        const sec::SecuredMessageView view{envelope};
        const sec::VerifyRequest verifyRequest{view};

        ns3::PacketContext context{};
        sec::VerifyConfirm confirm{};
        {
            ns3::RxBridgeContext::Scope scope(&context);
            confirm = verifier.verify(verifyRequest);
        }

        const bool passed =
            confirm.report == sec::VerificationReport::Success &&
            context.verificationPerformed &&
            context.verificationSucceeded &&
            context.verifiedItsAid == kVamAid;

        std::cout
            << "VAM_V3_VERIFY_REPORT="
            << static_cast<std::uint32_t>(confirm.report)
            << '\n'
            << "VAM_V3_CONTEXT_PERFORMED="
            << (context.verificationPerformed ? 1 : 0)
            << '\n'
            << "VAM_V3_CONTEXT_SUCCESS="
            << (context.verificationSucceeded ? 1 : 0)
            << '\n'
            << "VAM_V3_CONTEXT_AID="
            << context.verifiedItsAid
            << '\n'
            << "VAM_V3_SIGN_VERIFY="
            << (passed ? "PASS" : "FAIL")
            << '\n';

        return passed ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "VAM_V3_SIGN_VERIFY=FAIL ERROR="
            << error.what()
            << '\n';
        return 1;
    }
}
