#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.h"

#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/CrlEntry.h>
#include <vanetza/asn1/security/EtsiTs102941Data.h>
#include <vanetza/asn1/security/EtsiTs102941DataContent.h>
#include <vanetza/asn1/security/ToBeSignedCrl.h>
#include <vanetza/asn1/support/asn_SEQUENCE_OF.h>
#include <vanetza/asn1/support/OCTET_STRING.h>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/backend_openssl.hpp>
#include <vanetza/security/persistence.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/sign_service.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/basic_elements.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/v3/sign_header_policy.hpp>
#include <vanetza/security/v3/sign_service.hpp>
#include <vanetza/security/v3/static_certificate_provider.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/security/verify_service.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/variant/get.hpp>
#include <ns3/simulator.h>

#include <chrono>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace fs = std::filesystem;
namespace sec = vanetza::security;
namespace v3 = vanetza::security::v3;

namespace {

constexpr vanetza::ItsAid kCrlAid = 622;
using CrlData = Vanetza_Security_EtsiTs102941Data_t;

struct Domain
{
    std::string label;
    vanetza::ItsAid aid;
    fs::path run;
    fs::path pki;
    fs::path root_certificate;
    fs::path aa_certificate;
    fs::path root_private_key;
};

void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void WriteBytesAtomically(const fs::path& path, const vanetza::ByteBuffer& bytes)
{
    const fs::path temporary = path.string() + ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    Require(static_cast<bool>(output), "cannot create domain CRL temporary file");
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.flush();
    output.close();
    Require(static_cast<bool>(output), "cannot write domain CRL temporary file");
    fs::rename(temporary, path);
}

void WriteSignedCrl(const fs::path& directory,
                    const v3::Certificate& root,
                    const sec::PrivateKey& root_private_key,
                    sec::Backend& backend,
                    vanetza::ManualRuntime& runtime,
                    vanetza::StoredPositionProvider& position,
                    v3::DefaultCertificateValidator& validator,
                    unsigned validity_seconds)
{
    auto data = vanetza::asn1::make_unique<CrlData>(
        asn_DEF_Vanetza_Security_EtsiTs102941Data);
    data->version = Vanetza_Security_Version_v1;
    data->content.present =
        Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList;
    auto& crl = data->content.choice.certificateRevocationList;
    crl.version = Vanetza_Security_Version_v1;
    crl.thisUpdate = v3::convert_time32(runtime.now());
    crl.nextUpdate = crl.thisUpdate + validity_seconds;

    std::string validation_error;
    Require(vanetza::asn1::validate(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                data.get(), validation_error),
            "domain-test CRL is invalid: " + validation_error);
    const auto payload = vanetza::asn1::encode_oer(
        asn_DEF_Vanetza_Security_EtsiTs102941Data, data.get());
    Require(!payload.empty(), "cannot encode domain-test CRL");

    v3::StaticCertificateProvider provider(root, root_private_key);
    v3::DefaultSignHeaderPolicy sign_policy(runtime, position, provider);
    sign_policy.request_certificate();
    v3::StraightSignService signer(provider, backend, sign_policy, validator);

    sec::SignRequest request{};
    request.its_aid = kCrlAid;
    request.permissions = vanetza::ByteBuffer{0x01};
    request.plain_message[vanetza::OsiLayer::Application] =
        vanetza::ByteBuffer(payload.begin(), payload.end());
    const auto confirmation = signer.sign(std::move(request));
    Require(static_cast<bool>(confirmation.secured_message),
            "cannot sign domain-test CRL");
    const auto* secured = boost::get<v3::SecuredMessage>(
        &*confirmation.secured_message);
    Require(secured && secured->is_signed() && secured->its_aid() == kCrlAid,
            "domain-test CRL envelope is invalid");

    fs::create_directories(directory);
    WriteBytesAtomically(directory / "crl.oer", secured->encode());
}

sec::VerifyConfirm VerifyGate(sec::VerifyService& verifier,
                              vanetza::ItsAid aid,
                              ns3::PacketContext& context)
{
    auto message = v3::SecuredMessage::with_signed_data();
    message.set_its_aid(aid);
    sec::SecuredMessage envelope{std::move(message)};
    sec::SecuredMessageView view{envelope};
    sec::VerifyRequest request{view};
    ns3::RxBridgeContext::Scope scope(&context);
    return verifier.verify(request);
}

bool CheckClosed(const std::string& label,
                 const sec::VerifyConfirm& confirm,
                 const ns3::PacketContext& context,
                 vanetza::ItsAid aid)
{
    const bool success =
        confirm.report == sec::VerificationReport::Configuration_Problem &&
        confirm.its_aid == aid &&
        context.verificationPerformed &&
        !context.verificationSucceeded &&
        context.verificationReport ==
            static_cast<std::uint32_t>(confirm.report) &&
        context.verifiedItsAid == static_cast<std::uint32_t>(aid) &&
        context.reason == "crl_unavailable";
    std::cout << label << "=" << (success ? "PASS" : "FAIL") << '\n';
    return success;
}

bool CheckOpen(const std::string& label,
               const sec::VerifyConfirm& confirm,
               const ns3::PacketContext& context,
               vanetza::ItsAid aid)
{
    const bool success =
        confirm.report != sec::VerificationReport::Configuration_Problem &&
        context.verificationPerformed &&
        context.verifiedItsAid == static_cast<std::uint32_t>(aid) &&
        context.reason.empty();
    std::cout << label << "=" << (success ? "PASS" : "FAIL") << '\n';
    return success;
}

bool TestDomain(const Domain& domain, const fs::path& work_directory)
{
    const auto root = v3::load_certificate_from_file(
        domain.root_certificate.string());
    const auto aa = v3::load_certificate_from_file(
        domain.aa_certificate.string());
    const auto root_private_key = sec::load_private_key_from_pem_file(
        domain.root_private_key.string());
    const auto root_digest = root.calculate_digest();
    Require(static_cast<bool>(root_digest), "domain Root digest is unavailable");

    const auto now = vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
    vanetza::ManualRuntime runtime{now};
    vanetza::PositionFix fix{};
    fix.timestamp = now;
    fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
    fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
    fix.confidence.semi_major = vanetza::units::Length::from_value(1.0);
    fix.confidence.semi_minor = vanetza::units::Length::from_value(1.0);
    fix.confidence.orientation = vanetza::units::TrueNorth::from_value(0.0);
    vanetza::StoredPositionProvider position;
    position.position_fix(fix);

    sec::BackendOpenSsl backend;
    v3::TrustStore trust_store;
    trust_store.insert(root);
    v3::IssuerMemoryLookup issuer_lookup;
    Require(issuer_lookup.insert(aa) && issuer_lookup.insert(root),
            "domain issuer lookup setup failed");
    v3::DefaultLocationChecker location_checker;
    v3::DefaultCertificateValidator crl_validator;
    crl_validator.use_runtime(&runtime);
    crl_validator.use_position_provider(&position);
    crl_validator.use_location_checker(&location_checker);
    crl_validator.use_issuer_lookup(&issuer_lookup);
    crl_validator.use_trust_store(&trust_store);

    const fs::path crl_directory = work_directory / domain.label;
    fs::create_directories(crl_directory);
    std::unique_ptr<sec::VerifyService> verifier;

    if (domain.label == "vehicle")
    {
        verifier = std::make_unique<ns3::DenmV3VerifyService>(
            runtime,
            position,
            domain.pki.string(),
            crl_directory.string(),
            ns3::DenmV3VerifyProfile::Vehicle);
    }
    else if (domain.label == "vam")
    {
        verifier = std::make_unique<ns3::DenmV3VerifyService>(
            runtime,
            position,
            domain.pki.string(),
            crl_directory.string(),
            ns3::DenmV3VerifyProfile::Vam);
    }
    else if (domain.label == "spatem")
    {
        verifier = std::make_unique<ns3::SpatemV3VerifyService>(
            runtime, position, domain.pki.string(), crl_directory.string());
    }
    else
    {
        verifier = std::make_unique<ns3::CpmV3VerifyService>(
            runtime, position, domain.pki.string(), crl_directory.string());
    }

    bool success = true;
    ns3::PacketContext missing_context{};
    const auto missing = VerifyGate(*verifier, domain.aid, missing_context);
    success &= CheckClosed("CRL_DOMAIN_" + domain.label + "_MISSING_CLOSED",
                           missing, missing_context, domain.aid);

    WriteSignedCrl(crl_directory, root, root_private_key, backend, runtime,
                   position, crl_validator, 60);
    ns3::PacketContext recovered_context{};
    const auto recovered = VerifyGate(*verifier, domain.aid, recovered_context);
    success &= CheckOpen("CRL_DOMAIN_" + domain.label + "_RECOVERED",
                         recovered, recovered_context, domain.aid);

    runtime.trigger(std::chrono::seconds(60));
    ns3::PacketContext expired_context{};
    const auto expired = VerifyGate(*verifier, domain.aid, expired_context);
    success &= CheckClosed("CRL_DOMAIN_" + domain.label + "_EXPIRED_CLOSED",
                           expired, expired_context, domain.aid);

    WriteSignedCrl(crl_directory, root, root_private_key, backend, runtime,
                   position, crl_validator, 120);
    ns3::PacketContext refreshed_context{};
    const auto refreshed = VerifyGate(*verifier, domain.aid, refreshed_context);
    success &= CheckOpen("CRL_DOMAIN_" + domain.label + "_REFRESH_RECOVERED",
                         refreshed, refreshed_context, domain.aid);

    verifier.reset();
    ns3::Simulator::Destroy();
    return success;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 6,
                "usage: test_v3_crl_domain_runtime VEHICLE_RUN SPATEM_RUN CPM_RUN VAM_RUN WORK_DIR");
        const fs::path vehicle = argv[1];
        const fs::path spatem = argv[2];
        const fs::path cpm = argv[3];
        const fs::path vam = argv[4];
        const fs::path work = argv[5];
        fs::create_directories(work);

        const std::array<Domain, 4> domains{{
            {"vehicle", 37, vehicle, vehicle,
             vehicle / "certificate-chain/root.cert",
             vehicle / "certificate-chain/aa.cert",
             vehicle / "authorities/root/root.pem"},
            {"spatem", 137, spatem, spatem / "ns3-runtime",
             spatem / "ns3-runtime/spatem-root.cert",
             spatem / "ns3-runtime/spatem-aa.cert",
             spatem / "authorities/root/root.pem"},
            {"cpm", 639, cpm, cpm / "cpm-runtime",
             cpm / "cpm-runtime/cpm-root.cert",
             cpm / "cpm-runtime/cpm-aa.cert",
             cpm / "authorities/root/root.pem"},
            {"vam", 638, vam, vam,
             vam / "certificate-chain/root.cert",
             vam / "certificate-chain/aa.cert",
             vam / "authorities/root/root.pem"},
        }};

        bool success = true;
        for (const auto& domain : domains)
        {
            success &= TestDomain(domain, work);
        }
        std::cout << "CRL_DOMAIN_RUNTIME=" << (success ? "PASS" : "FAIL") << '\n';
        return success ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        ns3::Simulator::Destroy();
        std::cerr << "CRL_DOMAIN_RUNTIME=FAIL ERROR=" << error.what() << '\n';
        return 1;
    }
}
