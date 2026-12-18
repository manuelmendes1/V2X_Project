#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.h"

#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/EtsiTs102941Data.h>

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

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/variant/get.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
namespace v3 = vanetza::security::v3;
namespace sec = vanetza::security;

namespace
{

constexpr vanetza::ItsAid kCrlAid = 622;
constexpr std::int64_t kMinimumRemainingSeconds = 660;

using CrlData = Vanetza_Security_EtsiTs102941Data_t;

bool
WriteEnvelope(
    const fs::path& directory,
    const vanetza::ByteBuffer& bytes)
{
    if (bytes.empty())
    {
        return false;
    }

    std::error_code error;
    fs::create_directories(directory, error);

    if (error || !fs::is_directory(directory) || !fs::is_empty(directory))
    {
        return false;
    }

    const auto temporaryPath = directory / "crl.oer.tmp";
    const auto finalPath = directory / "crl.oer";

    {
        std::ofstream output(
            temporaryPath,
            std::ios::binary | std::ios::trunc);

        if (!output)
        {
            return false;
        }

        output.write(
            reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));

        output.flush();
        output.close();

        if (!output.good())
        {
            return false;
        }
    }

    fs::rename(temporaryPath, finalPath, error);

    return !error &&
        fs::is_regular_file(finalPath) &&
        fs::file_size(finalPath) == bytes.size();
}

bool
GenerateDomain(
    const std::string& domain,
    const std::string& rootCertificatePath,
    const std::string& rootPrivateKeyPath,
    const std::string& aaCertificatePath,
    const fs::path& outputDirectory,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position,
    sec::BackendOpenSsl& backend,
    std::uint64_t validitySeconds)
{
    const auto root =
        v3::load_certificate_from_file(rootCertificatePath);

    const auto aa =
        v3::load_certificate_from_file(aaCertificatePath);

    auto privateKey =
        sec::load_private_key_from_pem_file(rootPrivateKeyPath);

    const auto rootHash = root.calculate_digest();
    const auto aaHash = aa.calculate_digest();

    if (!rootHash || !aaHash)
    {
        std::cerr
            << "CRL_LIVE_CERTIFICATE_DIGEST DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    v3::TrustStore trustStore;
    v3::IssuerMemoryLookup issuerLookup;
    v3::DefaultLocationChecker locationChecker;
    v3::DefaultCertificateValidator validator;

    trustStore.insert(root);

    if (!issuerLookup.insert(root))
    {
        std::cerr
            << "CRL_LIVE_ROOT_ISSUER_LOOKUP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    validator.use_runtime(&runtime);
    validator.use_position_provider(&position);
    validator.use_location_checker(&locationChecker);
    validator.use_issuer_lookup(&issuerLookup);
    validator.use_trust_store(&trustStore);

    auto crlData =
        vanetza::asn1::make_unique<CrlData>(
            asn_DEF_Vanetza_Security_EtsiTs102941Data);

    crlData->version = Vanetza_Security_Version_v1;

    crlData->content.present =
        Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList;

    auto& crl =
        crlData->content.choice.certificateRevocationList;

    crl.version = Vanetza_Security_Version_v1;
    crl.thisUpdate = v3::convert_time32(runtime.now());
    crl.nextUpdate = v3::convert_time32(
        runtime.now() +
        std::chrono::seconds{
            static_cast<std::chrono::seconds::rep>(validitySeconds)});

    // The live CRL must contain no revocation entries.
    if (crl.entries.list.count != 0 ||
        crl.thisUpdate >= crl.nextUpdate)
    {
        std::cerr
            << "CRL_LIVE_FIELDS DOMAIN=" << domain
            << " ENTRY_COUNT=" << crl.entries.list.count
            << " RESULT=FAIL\n";
        return false;
    }

    std::string validationError;

    if (!vanetza::asn1::validate(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            crlData.get(),
            validationError))
    {
        std::cerr
            << "CRL_LIVE_ASN1_VALIDATION DOMAIN=" << domain
            << " ERROR=" << validationError
            << " RESULT=FAIL\n";
        return false;
    }

    const auto payload =
        vanetza::asn1::encode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            crlData.get());

    if (payload.empty())
    {
        std::cerr
            << "CRL_LIVE_OER_ENCODING DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    v3::StaticCertificateProvider provider(root, privateKey);

    v3::DefaultSignHeaderPolicy signPolicy(
        runtime,
        position,
        provider);

    signPolicy.request_certificate();

    v3::StraightSignService signer(
        provider,
        backend,
        signPolicy,
        validator);

    sec::SignRequest signRequest{};
    signRequest.its_aid = kCrlAid;
    signRequest.permissions = vanetza::ByteBuffer{0x01};
    signRequest.plain_message[vanetza::OsiLayer::Application] =
        vanetza::ByteBuffer(payload.begin(), payload.end());

    auto signConfirm = signer.sign(std::move(signRequest));

    if (!signConfirm.secured_message)
    {
        std::cerr
            << "CRL_LIVE_SIGNATURE DOMAIN=" << domain
            << " RESULT=FAIL ERROR="
            << static_cast<unsigned>(signConfirm.error)
            << '\n';
        return false;
    }

    sec::SecuredMessage envelope{
        *signConfirm.secured_message
    };

    const auto* signedV3 =
        boost::get<v3::SecuredMessage>(&envelope);

    if (!signedV3 ||
        signedV3->protocol_version() != 3 ||
        !signedV3->is_signed() ||
        signedV3->its_aid() != kCrlAid ||
        !v3::contains_certificate(signedV3->signer_identifier()))
    {
        std::cerr
            << "CRL_LIVE_ENVELOPE DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    const auto envelopeBytes = signedV3->encode();

    if (envelopeBytes.empty())
    {
        std::cerr
            << "CRL_LIVE_ENVELOPE_ENCODING DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    // Verify the signature and the Root identity before persisting.
    sec::StraightVerifyService verifier(
        runtime,
        backend,
        position);

    verifier.use_certificate_validator(&validator);

    const sec::SecuredMessageView view{envelope};
    const sec::VerifyRequest verifyRequest{view};
    const auto verifyConfirm = verifier.verify(verifyRequest);

    const std::string expectedRootId =
        sec::to_string(*rootHash);

    const std::string reportedRootId =
        verifyConfirm.certificate_id
            ? sec::to_string(*verifyConfirm.certificate_id)
            : std::string{};

    const bool signatureValid =
        verifyConfirm.report == sec::VerificationReport::Success &&
        verifyConfirm.its_aid == kCrlAid &&
        reportedRootId == expectedRootId;

    if (!signatureValid)
    {
        std::cerr
            << "CRL_LIVE_SIGNATURE_VERIFY DOMAIN=" << domain
            << " REPORTED_ROOT=" << reportedRootId
            << " EXPECTED_ROOT=" << expectedRootId
            << " RESULT=FAIL\n";
        return false;
    }

    // Require exact outer OER decoding/re-encoding before writing.
    v3::SecuredMessage decodedEnvelope;

    if (!decodedEnvelope.decode(envelopeBytes) ||
        decodedEnvelope.encode() != envelopeBytes ||
        decodedEnvelope.protocol_version() != 3 ||
        !decodedEnvelope.is_signed() ||
        decodedEnvelope.its_aid() != kCrlAid)
    {
        std::cerr
            << "CRL_LIVE_OER_ROUNDTRIP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    if (!WriteEnvelope(outputDirectory, envelopeBytes))
    {
        std::cerr
            << "CRL_LIVE_PERSISTENCE DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    // Validate the persisted file using the production loader.
    const auto snapshot =
        ns3::V2xV3CrlLoader::LoadSnapshot(
            outputDirectory,
            domain,
            *rootHash,
            verifier,
            runtime.now());

    const auto nowTime32 = v3::convert_time32(runtime.now());

    const auto remainingSeconds =
        static_cast<std::int64_t>(snapshot.nextUpdate) -
        static_cast<std::int64_t>(nowTime32);

    const bool accepted =
        snapshot.lookup &&
        !snapshot.lookup->is_revoked(*rootHash, *aaHash) &&
        remainingSeconds >= kMinimumRemainingSeconds;

    if (!accepted)
    {
        std::cerr
            << "CRL_LIVE_PRODUCTION_LOADER DOMAIN=" << domain
            << " REMAINING_SECONDS=" << remainingSeconds
            << " RESULT=FAIL\n";
        return false;
    }

    std::cout
        << "CRL_LIVE_DOMAIN=" << domain
        << " ROOT=" << expectedRootId
        << " AA=" << sec::to_string(*aaHash)
        << " ENTRY_COUNT=0"
        << " PAYLOAD_BYTES=" << payload.size()
        << " ENVELOPE_BYTES=" << envelopeBytes.size()
        << " RESULT=PASS\n";

    std::cout
        << "CRL_LIVE_SIGNATURE_VERIFY DOMAIN=" << domain
        << " AID=622 ROOT_IDENTITY=PASS RESULT=PASS\n";

    std::cout
        << "CRL_LIVE_OER_ROUNDTRIP DOMAIN=" << domain
        << " RESULT=PASS\n";

    std::cout
        << "CRL_LIVE_PRODUCTION_LOADER DOMAIN=" << domain
        << " REMAINING_SECONDS=" << remainingSeconds
        << " RESULT=PASS\n";

    std::cout
        << "CRL_LIVE_FILE=" << (outputDirectory / "crl.oer")
        << '\n';

    return true;
}

} // namespace

int
main(int argc, char** argv)
{
    if (argc != 8 && argc != 9)
    {
        std::cerr
            << "Usage: v3_crl_live_generator "
            << "vehicle-root.cert vehicle-root.pem vehicle-aa.cert "
            << "spatem-root.cert spatem-root.pem spatem-aa.cert "
            << "output-root [validity-seconds]\n";
        return 2;
    }

    try
    {
        const std::uint64_t validitySeconds =
            argc == 9 ? std::stoull(argv[8]) : 86400ULL;

        if (validitySeconds < 1200ULL ||
            validitySeconds > 31536000ULL)
        {
            throw std::runtime_error(
                "VALIDITY_SECONDS_OUT_OF_RANGE");
        }

        const fs::path outputRoot = argv[7];

        std::error_code directoryError;
        fs::create_directories(outputRoot, directoryError);

        if (directoryError ||
            !fs::is_directory(outputRoot) ||
            !fs::is_empty(outputRoot))
        {
            throw std::runtime_error(
                "OUTPUT_ROOT_MUST_BE_AN_EMPTY_DIRECTORY");
        }

        const auto utcNow =
            boost::posix_time::microsec_clock::universal_time();

        const auto itsNow = vanetza::Clock::at(utcNow);
        vanetza::ManualRuntime runtime{itsNow};

        vanetza::PositionFix fix{};
        fix.timestamp = runtime.now();
        fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.confidence.semi_major =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.semi_minor =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.orientation =
            vanetza::units::TrueNorth::from_value(0.0);

        if (!static_cast<bool>(fix.confidence))
        {
            throw std::runtime_error("CRL_LIVE_POSITION_INVALID");
        }

        vanetza::StoredPositionProvider position;
        position.position_fix(fix);

        sec::BackendOpenSsl backend;

        std::cout
            << "CRL_LIVE_UTC="
            << boost::posix_time::to_iso_extended_string(utcNow)
            << "Z\n";

        std::cout
            << "CRL_LIVE_VALIDITY_SECONDS="
            << validitySeconds << '\n';

        const bool vehicle = GenerateDomain(
            "vehicle-v3",
            argv[1],
            argv[2],
            argv[3],
            outputRoot / "vehicle" / "revocation",
            runtime,
            position,
            backend,
            validitySeconds);

        if (!vehicle)
        {
            return 1;
        }

        const bool spatem = GenerateDomain(
            "rsu-spatem-v3",
            argv[4],
            argv[5],
            argv[6],
            outputRoot / "spatem" / "revocation",
            runtime,
            position,
            backend,
            validitySeconds);

        if (!spatem)
        {
            return 1;
        }

        std::cout << "CRL_LIVE_GENERATOR=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "CRL_LIVE_GENERATOR_EXCEPTION="
            << error.what() << '\n';
        return 10;
    }
    catch (...)
    {
        std::cerr << "CRL_LIVE_GENERATOR_EXCEPTION=unknown\n";
        return 11;
    }
}
