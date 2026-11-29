#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_manager.h"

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
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/variant/get.hpp>
#include <ns3/nstime.h>
#include <ns3/simulator.h>

#include <boost/date_time/posix_time/posix_time.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace fs = std::filesystem;
namespace sec = vanetza::security;
namespace v3 = vanetza::security::v3;

namespace {

constexpr vanetza::ItsAid kCrlAid = 622;
using CrlData = Vanetza_Security_EtsiTs102941Data_t;
using CrlEntry = Vanetza_Security_CrlEntry_t;

void Require(bool condition, const std::string& message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void WriteBytesAtomically(const fs::path& path, const vanetza::ByteBuffer& bytes)
{
    const fs::path temporary = path.string() + ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    Require(static_cast<bool>(output), "cannot create CRL temporary file");
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.flush();
    output.close();
    Require(static_cast<bool>(output), "cannot write CRL temporary file");
    fs::rename(temporary, path);
}

void WriteSignedCrl(const fs::path& directory,
                    const v3::Certificate& root,
                    const sec::PrivateKey& root_private_key,
                    const v3::Certificate& aa,
                    sec::Backend& backend,
                    vanetza::ManualRuntime& runtime,
                    vanetza::StoredPositionProvider& position,
                    v3::DefaultCertificateValidator& validator,
                    unsigned validity_seconds,
                    bool revoke_aa)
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

    if (revoke_aa) {
        const auto aa_digest = aa.calculate_digest();
        Require(static_cast<bool>(aa_digest), "AA digest is unavailable");
        auto entry = vanetza::asn1::make_unique<CrlEntry>(
            asn_DEF_Vanetza_Security_CrlEntry);
        Require(OCTET_STRING_fromBuf(
                    entry.get(),
                    reinterpret_cast<const char*>(aa_digest->data()),
                    static_cast<int>(aa_digest->size())) == 0,
                "cannot encode AA digest");
        Require(ASN_SEQUENCE_ADD(&crl.entries.list, entry.get()) == 0,
                "cannot add AA digest to CRL");
        entry.release();
    }

    std::string validation_error;
    Require(vanetza::asn1::validate(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                data.get(), validation_error),
            "generated manager-test CRL is invalid: " + validation_error);
    const auto payload = vanetza::asn1::encode_oer(
        asn_DEF_Vanetza_Security_EtsiTs102941Data, data.get());
    Require(!payload.empty(), "cannot encode manager-test CRL");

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
            "cannot sign manager-test CRL");
    const auto* secured = boost::get<v3::SecuredMessage>(
        &*confirmation.secured_message);
    Require(secured && secured->is_signed() && secured->its_aid() == kCrlAid,
            "manager-test CRL has an invalid envelope");

    fs::create_directories(directory);
    WriteBytesAtomically(directory / "crl.oer", secured->encode());
}

void TestManager(const fs::path& run_directory, const fs::path& work_directory)
{
    const auto root = v3::load_certificate_from_file(
        (run_directory / "certificate-chain/root.cert").string());
    const auto aa = v3::load_certificate_from_file(
        (run_directory / "certificate-chain/aa.cert").string());
    const auto root_private_key = sec::load_private_key_from_pem_file(
        (run_directory / "authorities/root/root.pem").string());
    const auto root_digest = root.calculate_digest();
    const auto aa_digest = aa.calculate_digest();
    Require(root_digest && aa_digest, "cannot calculate fixture certificate digests");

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
    Require(issuer_lookup.insert(root), "cannot register fixture Root");
    v3::DefaultLocationChecker location_checker;
    v3::DefaultCertificateValidator validator;
    validator.use_runtime(&runtime);
    validator.use_position_provider(&position);
    validator.use_location_checker(&location_checker);
    validator.use_issuer_lookup(&issuer_lookup);
    validator.use_trust_store(&trust_store);
    sec::StraightVerifyService verifier(runtime, backend, position);
    verifier.use_certificate_validator(&validator);

    fs::create_directories(work_directory);
    const fs::path revocation = run_directory / "revocation";
    WriteSignedCrl(revocation, root, root_private_key, aa, backend, runtime,
                   position, validator, 60, false);

    std::string error;
    ns3::V2xV3CrlManager manager(
        revocation, "vehicle-v3", *root_digest, verifier, runtime, false);
    Require(manager.EnsureValid(runtime.now(), error),
            "initial CRL was rejected: " + error);
    Require(!manager.is_revoked(*root_digest, *aa_digest),
            "empty CRL revoked the AA");
    std::cout << "CRL_MANAGER_INITIAL=PASS\n";

    runtime.trigger(std::chrono::seconds(60));
    Require(!manager.EnsureValid(runtime.now(), error),
            "expired CRL was accepted without refresh");
    Require(!error.empty(), "expired CRL did not report an error");
    std::cout << "CRL_MANAGER_EXPIRED=PASS\n";

    WriteSignedCrl(revocation, root, root_private_key, aa, backend, runtime,
                   position, validator, 120, true);
    Require(manager.EnsureValid(runtime.now(), error),
            "valid replacement CRL did not recover: " + error);
    Require(manager.is_revoked(*root_digest, *aa_digest),
            "refreshed CRL did not revoke the AA");
    std::cout << "CRL_MANAGER_RECOVERED=PASS\n"
              << "CRL_MANAGER_REVOKED_DELEGATION=PASS\n";

    WriteBytesAtomically(revocation / "crl.oer",
                         vanetza::ByteBuffer{'t', 'a', 'm', 'p', 'e', 'r', 'e', 'd'});
    Require(!manager.Refresh(runtime.now(), error),
            "tampered explicit refresh was accepted");
    Require(manager.EnsureValid(runtime.now(), error),
            "failed refresh invalidated the current snapshot: " + error);
    Require(manager.is_revoked(*root_digest, *aa_digest),
            "failed refresh replaced the current snapshot");
    std::cout << "CRL_MANAGER_INVALID_RETAINED=PASS\n";

    runtime.trigger(std::chrono::seconds(120));
    Require(!manager.EnsureValid(runtime.now(), error),
            "expired CRL with tampered replacement was accepted");
    Require(manager.is_revoked(*root_digest, *aa_digest),
            "expired retained snapshot lost its revocation state");
    std::cout << "CRL_MANAGER_EXPIRED_INVALID=PASS\n";

    WriteSignedCrl(revocation, root, root_private_key, aa, backend, runtime,
                   position, validator, 120, false);
    Require(manager.EnsureValid(runtime.now(), error),
            "valid CRL after tampering did not recover: " + error);
    Require(!manager.is_revoked(*root_digest, *aa_digest),
            "new empty CRL retained an old revocation");
    std::cout << "CRL_MANAGER_FINAL_RECOVERY=PASS\n";

    const fs::path missing = work_directory / "missing";
    fs::create_directories(missing);
    ns3::V2xV3CrlManager missing_manager(
        missing, "vehicle-v3", *root_digest, verifier, runtime, false);
    Require(missing_manager.is_revoked(*root_digest, *aa_digest),
            "manager without a snapshot did not fail closed");
    Require(!missing_manager.EnsureValid(runtime.now(), error),
            "manager without a CRL was accepted");
    std::cout << "CRL_MANAGER_MISSING_CLOSED=PASS\n";

    ns3::Simulator::Destroy();
    const fs::path scheduled = work_directory / "scheduled";
    WriteSignedCrl(scheduled, root, root_private_key, aa, backend, runtime,
                   position, validator, 60, false);
    {
        ns3::V2xV3CrlManager scheduled_manager(
            scheduled, "vehicle-v3", *root_digest, verifier, runtime, true);
        Require(scheduled_manager.EnsureValid(runtime.now(), error),
                "scheduled manager rejected its initial CRL: " + error);
        runtime.trigger(std::chrono::seconds(30));
        WriteSignedCrl(scheduled, root, root_private_key, aa, backend, runtime,
                       position, validator, 120, true);
        ns3::Simulator::Stop(ns3::Seconds(31.0));
        ns3::Simulator::Run();
        Require(scheduled_manager.is_revoked(*root_digest, *aa_digest),
                "scheduled refresh did not publish the new CRL");
    }
    ns3::Simulator::Destroy();
    std::cout << "CRL_MANAGER_SCHEDULED_REFRESH=PASS\n"
              << "CRL_MANAGER_TEST=PASS\n";
}

} // namespace

int main(int argc, char** argv)
{
    try {
        Require(argc == 3, "usage: test_v3_crl_manager RUN_DIR WORK_DIR");
        TestManager(fs::path{argv[1]}, fs::path{argv[2]});
        return 0;
    } catch (const std::exception& error) {
        ns3::Simulator::Destroy();
        std::cerr << "CRL_MANAGER_TEST=FAIL ERROR=" << error.what() << '\n';
        return 1;
    }
}
