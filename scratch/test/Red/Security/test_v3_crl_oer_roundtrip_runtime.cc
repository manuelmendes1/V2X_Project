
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
#include <vanetza/security/verify_service.hpp>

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

#include <vanetza/security/v3/revocation_lookup.hpp>
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.h"

#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/variant/get.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace
{

constexpr vanetza::ItsAid kCrlAid = 622;

using CrlData = Vanetza_Security_EtsiTs102941Data_t;
using CrlEntry = Vanetza_Security_CrlEntry_t;

bool
TestDomain(
    const char* domain,
    const std::string& rootCertificatePath,
    const std::string& rootPrivateKeyPath,
    const std::string& aaCertificatePath,
    const std::string& foreignRootCertificatePath,
    const std::string& outputDirectory)
{
    auto root =
        vanetza::security::v3::load_certificate_from_file(
            rootCertificatePath);

    auto aa =
        vanetza::security::v3::load_certificate_from_file(
            aaCertificatePath);

    auto privateKey =
        vanetza::security::load_private_key_from_pem_file(
            rootPrivateKeyPath);

    const auto rootHash = root.calculate_digest();
    const auto aaHash = aa.calculate_digest();

    if (!rootHash || !aaHash)
    {
        std::cout
            << "CRL_CERTIFICATE_DIGEST DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    std::cout
        << "CRL_CERTIFICATE_DIGEST DOMAIN=" << domain
        << " ROOT=" << vanetza::security::to_string(*rootHash)
        << " AA=" << vanetza::security::to_string(*aaHash)
        << " RESULT=PASS\n";

    // Fixed test instant inside the existing credential validity windows.
    vanetza::ManualRuntime runtime{
        vanetza::Clock::at("2026-11-26 14:00:00")
    };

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
        std::cout
            << "CRL_POSITION DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    vanetza::StoredPositionProvider position;
    position.position_fix(fix);

    vanetza::security::BackendOpenSsl backend;

    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;
    vanetza::security::v3::DefaultLocationChecker locationChecker;
    vanetza::security::v3::DefaultCertificateValidator validator;

    trustStore.insert(root);

    if (!issuerLookup.insert(root))
    {
        std::cout
            << "CRL_ROOT_ISSUER_LOOKUP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    validator.use_runtime(&runtime);
    validator.use_position_provider(&position);
    validator.use_location_checker(&locationChecker);
    validator.use_issuer_lookup(&issuerLookup);
    validator.use_trust_store(&trustStore);

    // Build an ETSI TS 102 941 CRL containing the actual AA digest.
    auto crlData =
        vanetza::asn1::make_unique<CrlData>(
            asn_DEF_Vanetza_Security_EtsiTs102941Data);

    crlData->version = Vanetza_Security_Version_v1;

    crlData->content.present =
        Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList;

    auto& tbsCrl =
        crlData->content.choice.certificateRevocationList;

    tbsCrl.version = Vanetza_Security_Version_v1;
    tbsCrl.thisUpdate =
        vanetza::security::v3::convert_time32(runtime.now());
    tbsCrl.nextUpdate =
        vanetza::security::v3::convert_time32(
            runtime.now() + std::chrono::hours(24 * 7));

    if (tbsCrl.nextUpdate <= tbsCrl.thisUpdate)
    {
        std::cout
            << "CRL_TIME_INTERVAL DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    auto entry =
        vanetza::asn1::make_unique<CrlEntry>(
            asn_DEF_Vanetza_Security_CrlEntry);

    if (OCTET_STRING_fromBuf(
            entry.get(),
            reinterpret_cast<const char*>(aaHash->data()),
            static_cast<int>(aaHash->size())) != 0)
    {
        std::cout
            << "CRL_ENTRY_OCTET_STRING DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    if (ASN_SEQUENCE_ADD(&tbsCrl.entries.list, entry.get()) != 0)
    {
        std::cout
            << "CRL_ENTRY_SEQUENCE_ADD DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    // Ownership transfers to the ASN.1 sequence.
    entry.release();

    std::string validationError;

    if (!vanetza::asn1::validate(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            crlData.get(),
            validationError))
    {
        std::cout
            << "CRL_SOURCE_VALIDATION DOMAIN=" << domain
            << " RESULT=FAIL ERROR=" << validationError
            << '\n';
        return false;
    }

    std::cout
        << "CRL_SOURCE_VALIDATION DOMAIN=" << domain
        << " ENTRY_COUNT=" << tbsCrl.entries.list.count
        << " RESULT=PASS\n";

    const auto encodedCrl =
        vanetza::asn1::encode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            crlData.get());

    if (encodedCrl.empty())
    {
        std::cout
            << "CRL_OER_ENCODING DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    std::cout
        << "CRL_OER_ENCODING DOMAIN=" << domain
        << " BYTES=" << encodedCrl.size()
        << " RESULT=PASS\n";

    // Root CA signs the actual encoded ETSI CRL payload with AID 622.
    vanetza::security::v3::StaticCertificateProvider provider(
        root,
        privateKey);

    vanetza::security::v3::DefaultSignHeaderPolicy signPolicy(
        runtime,
        position,
        provider);

    signPolicy.request_certificate();

    vanetza::security::v3::StraightSignService signer(
        provider,
        backend,
        signPolicy,
        validator);

    vanetza::security::SignRequest signRequest{};
    signRequest.its_aid = kCrlAid;
    signRequest.permissions = vanetza::ByteBuffer{0x01};
    signRequest.plain_message[vanetza::OsiLayer::Application] =
        vanetza::ByteBuffer(encodedCrl.begin(), encodedCrl.end());

    auto signConfirm = signer.sign(std::move(signRequest));

    if (!signConfirm.secured_message)
    {
        std::cout
            << "CRL_ROOT_SIGNATURE DOMAIN=" << domain
            << " RESULT=FAIL ERROR="
            << static_cast<unsigned>(signConfirm.error)
            << '\n';
        return false;
    }

    vanetza::security::SecuredMessage envelope{
        *signConfirm.secured_message
    };

    const auto* signedV3 =
        boost::get<vanetza::security::v3::SecuredMessage>(
            &envelope);

    const bool signedEnvelopeCorrect =
        signedV3 &&
        signedV3->protocol_version() == 3 &&
        signedV3->is_signed() &&
        signedV3->its_aid() == kCrlAid &&
        vanetza::security::v3::contains_certificate(
            signedV3->signer_identifier());

    std::cout
        << "CRL_ROOT_SIGNATURE DOMAIN=" << domain
        << " AID=" << (signedV3 ? signedV3->its_aid() : 0)
        << " PROTOCOL_VERSION="
        << (signedV3
                ? static_cast<unsigned>(signedV3->protocol_version())
                : 0)
        << " ROOT_CERT_INCLUDED="
        << (signedV3 &&
            vanetza::security::v3::contains_certificate(
                signedV3->signer_identifier()) ? 1 : 0)
        << " RESULT=" << (signedEnvelopeCorrect ? "PASS" : "FAIL")
        << '\n';

    if (!signedEnvelopeCorrect)
    {
        return false;
    }

    // Verify with the same domain-specific trust and issuer configuration.
    vanetza::security::StraightVerifyService verifier(
        runtime,
        backend,
        position);

    verifier.use_certificate_validator(&validator);

    const vanetza::security::SecuredMessageView view{envelope};
    const vanetza::security::VerifyRequest verifyRequest{view};
    const auto verifyConfirm = verifier.verify(verifyRequest);

    const bool verifyCorrect =
        verifyConfirm.report ==
            vanetza::security::VerificationReport::Success &&
        verifyConfirm.its_aid == kCrlAid;

    std::cout
        << "CRL_ROOT_SIGNATURE_VERIFY DOMAIN=" << domain
        << " AID=" << verifyConfirm.its_aid
        << " REPORT=" << static_cast<unsigned>(verifyConfirm.report)
        << " RESULT=" << (verifyCorrect ? "PASS" : "FAIL")
        << '\n';

    if (!verifyCorrect)
    {
        return false;
    }

    // Verify that the identity returned by StraightVerifyService is
    // exactly the digest of the configured Root certificate.
    const std::string expectedRootId =
        vanetza::security::to_string(*rootHash);

    const std::string reportedRootId =
        verifyConfirm.certificate_id
            ? vanetza::security::to_string(
                  *verifyConfirm.certificate_id)
            : std::string{};

    const bool rootIdentityCorrect =
        !reportedRootId.empty() &&
        reportedRootId == expectedRootId;

    std::cout
        << "CRL_ROOT_CERTIFICATE_IDENTITY DOMAIN=" << domain
        << " EXPECTED=" << expectedRootId
        << " REPORTED=" << reportedRootId
        << " RESULT="
        << (rootIdentityCorrect ? "PASS" : "FAIL")
        << '\n';

    if (!rootIdentityCorrect)
    {
        return false;
    }

    // Persist the complete V3 secured message, not merely its CRL payload.
    // SecuredMessage::encode() returns the outer ETSI OER representation.
    const vanetza::ByteBuffer envelopeOer = signedV3->encode();

    const auto domainDirectory =
        std::filesystem::path(outputDirectory) / domain;

    std::error_code directoryError;
    std::filesystem::create_directories(
        domainDirectory,
        directoryError);

    const auto persistedPath =
        domainDirectory / "crl.oer";

    bool writeSucceeded = false;

    if (!directoryError && !envelopeOer.empty())
    {
        std::ofstream output(
            persistedPath,
            std::ios::binary | std::ios::trunc);

        if (output)
        {
            output.write(
                reinterpret_cast<const char*>(envelopeOer.data()),
                static_cast<std::streamsize>(envelopeOer.size()));

            output.flush();
            output.close();
            writeSucceeded = output.good();
        }
    }

    std::vector<char> diskBytes;

    if (writeSucceeded)
    {
        std::ifstream input(persistedPath, std::ios::binary);

        if (input)
        {
            diskBytes.assign(
                std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
        }
    }

    const bool diskBytesMatch =
        writeSucceeded &&
        diskBytes.size() == envelopeOer.size() &&
        std::equal(
            envelopeOer.begin(),
            envelopeOer.end(),
            diskBytes.begin(),
            [](std::uint8_t expected, char actual)
            {
                return expected ==
                    static_cast<std::uint8_t>(
                        static_cast<unsigned char>(actual));
            });

    std::cout
        << "CRL_OER_FILE_PERSISTENCE DOMAIN=" << domain
        << " BYTES=" << diskBytes.size()
        << " RESULT=" << (diskBytesMatch ? "PASS" : "FAIL")
        << '\n';

    if (!diskBytesMatch)
    {
        return false;
    }

    vanetza::ByteBuffer persistedBytes;
    persistedBytes.reserve(diskBytes.size());

    for (const char byte : diskBytes)
    {
        persistedBytes.push_back(
            static_cast<std::uint8_t>(
                static_cast<unsigned char>(byte)));
    }

    // Decode the persisted outer V3 message and require exact OER
    // re-encoding equality.
    vanetza::security::v3::SecuredMessage decodedEnvelope;

    const bool decodeSucceeded =
        decodedEnvelope.decode(persistedBytes);

    vanetza::ByteBuffer reencodedOer;

    if (decodeSucceeded)
    {
        reencodedOer = decodedEnvelope.encode();
    }

    const bool roundtripCorrect =
        decodeSucceeded &&
        decodedEnvelope.protocol_version() == 3 &&
        decodedEnvelope.is_signed() &&
        decodedEnvelope.its_aid() == kCrlAid &&
        reencodedOer == envelopeOer;

    std::cout
        << "CRL_OER_ROUNDTRIP DOMAIN=" << domain
        << " DECODED=" << (decodeSucceeded ? 1 : 0)
        << " REENCODED_BYTES=" << reencodedOer.size()
        << " RESULT=" << (roundtripCorrect ? "PASS" : "FAIL")
        << '\n';

    if (!roundtripCorrect)
    {
        return false;
    }

    // Verify the decoded message again with the original domain validator.
    vanetza::security::SecuredMessage decodedVariant{
        decodedEnvelope
    };

    const vanetza::security::SecuredMessageView decodedView{
        decodedVariant
    };

    const vanetza::security::VerifyRequest decodedRequest{
        decodedView
    };

    const auto roundtripConfirm =
        verifier.verify(decodedRequest);

    const std::string roundtripRootId =
        roundtripConfirm.certificate_id
            ? vanetza::security::to_string(
                  *roundtripConfirm.certificate_id)
            : std::string{};

    const bool roundtripVerifyCorrect =
        roundtripConfirm.report ==
            vanetza::security::VerificationReport::Success &&
        roundtripConfirm.its_aid == kCrlAid &&
        roundtripRootId == expectedRootId;

    std::cout
        << "CRL_ROUNDTRIP_VERIFY DOMAIN=" << domain
        << " AID=" << roundtripConfirm.its_aid
        << " REPORT="
        << static_cast<unsigned>(roundtripConfirm.report)
        << " ROOT_ID_MATCH="
        << (roundtripRootId == expectedRootId ? 1 : 0)
        << " RESULT="
        << (roundtripVerifyCorrect ? "PASS" : "FAIL")
        << '\n';

    if (!roundtripVerifyCorrect)
    {
        return false;
    }

    // A CRL signed by this domain's Root must not validate in the
    // other domain's trust store.
    const auto foreignRoot =
        vanetza::security::v3::load_certificate_from_file(
            foreignRootCertificatePath);

    const auto foreignRootHash = foreignRoot.calculate_digest();

    if (!foreignRootHash ||
        vanetza::security::to_string(*foreignRootHash) == expectedRootId)
    {
        std::cout
            << "CRL_CROSS_DOMAIN_SETUP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    vanetza::security::v3::TrustStore foreignTrustStore;
    vanetza::security::v3::IssuerMemoryLookup foreignIssuerLookup;
    vanetza::security::v3::DefaultLocationChecker foreignLocationChecker;
    vanetza::security::v3::DefaultCertificateValidator foreignValidator;

    foreignTrustStore.insert(foreignRoot);

    if (!foreignIssuerLookup.insert(foreignRoot))
    {
        std::cout
            << "CRL_CROSS_DOMAIN_SETUP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    foreignValidator.use_runtime(&runtime);
    foreignValidator.use_position_provider(&position);
    foreignValidator.use_location_checker(&foreignLocationChecker);
    foreignValidator.use_issuer_lookup(&foreignIssuerLookup);
    foreignValidator.use_trust_store(&foreignTrustStore);

    vanetza::security::StraightVerifyService foreignVerifier(
        runtime,
        backend,
        position);

    foreignVerifier.use_certificate_validator(&foreignValidator);

    const auto foreignConfirm =
        foreignVerifier.verify(decodedRequest);

    const bool crossDomainRejected =
        foreignConfirm.report !=
        vanetza::security::VerificationReport::Success;

    std::cout
        << "CRL_CROSS_DOMAIN_REJECTION DOMAIN=" << domain
        << " FOREIGN_ROOT="
        << vanetza::security::to_string(*foreignRootHash)
        << " REPORT="
        << static_cast<unsigned>(foreignConfirm.report)
        << " RESULT="
        << (crossDomainRejected ? "PASS" : "FAIL")
        << '\n';

    if (!crossDomainRejected)
    {
        return false;
    }

    // Load the persisted, Root-signed CRL through the production loader.
    // The returned lookup must contain the AA digest under this domain's
    // Root digest.
    bool validLoaderResult = false;

    try
    {
        const auto loadedSnapshot =
            ns3::V2xV3CrlLoader::LoadSnapshot(
                domainDirectory,
                domain,
                *rootHash,
                verifier,
                runtime.now());

        validLoaderResult =
            loadedSnapshot.lookup &&
            loadedSnapshot.lookup->is_revoked(*rootHash, *aaHash);
    }
    catch (const std::exception& error)
    {
        std::cout
            << "CRL_LOADER_VALID_EXCEPTION DOMAIN=" << domain
            << " ERROR=" << error.what()
            << '\n';
    }

    std::cout
        << "CRL_LOADER_VALID DOMAIN=" << domain
        << " ROOT_ENTRY_REVOKED="
        << (validLoaderResult ? 1 : 0)
        << " RESULT=" << (validLoaderResult ? "PASS" : "FAIL")
        << '\n';

    if (!validLoaderResult)
    {
        return false;
    }

    // Negative filesystem and identity cases.
    const auto negativeRoot =
        domainDirectory / "loader-negative-cases";

    std::error_code filesystemError;
    std::filesystem::create_directories(
        negativeRoot,
        filesystemError);

    if (filesystemError)
    {
        std::cout
            << "CRL_LOADER_NEGATIVE_SETUP DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    auto writeBuffer =
        [](const std::filesystem::path& file,
           const vanetza::ByteBuffer& bytes) -> bool
    {
        std::error_code ec;
        std::filesystem::create_directories(
            file.parent_path(),
            ec);

        if (ec)
        {
            return false;
        }

        std::ofstream output(
            file,
            std::ios::binary | std::ios::trunc);

        if (!output)
        {
            return false;
        }

        if (!bytes.empty())
        {
            output.write(
                reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
        }

        output.flush();
        output.close();

        return output.good();
    };

    // Build signed test payloads from controlled ETSI CRL fields.
    // These fixtures use the same Root signer as the valid production
    // envelope, so rejection tests exercise loader policy after signature
    // verification rather than relying on invalid signatures.
    auto encodeCrlPayload =
        [&](long dataVersion,
            long crlVersion,
            vanetza::security::v3::Time32 thisUpdate,
            vanetza::security::v3::Time32 nextUpdate,
            const std::vector<vanetza::security::HashedId8>& hashes,
            int encodedHashLength) -> vanetza::ByteBuffer
    {
        auto candidate =
            vanetza::asn1::make_unique<CrlData>(
                asn_DEF_Vanetza_Security_EtsiTs102941Data);

        candidate->version = dataVersion;
        candidate->content.present =
            Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList;

        auto& candidateCrl =
            candidate->content.choice.certificateRevocationList;

        candidateCrl.version = crlVersion;
        candidateCrl.thisUpdate = thisUpdate;
        candidateCrl.nextUpdate = nextUpdate;

        for (const auto& hash : hashes)
        {
            auto entry =
                vanetza::asn1::make_unique<CrlEntry>(
                    asn_DEF_Vanetza_Security_CrlEntry);

            if (OCTET_STRING_fromBuf(
                    entry.get(),
                    reinterpret_cast<const char*>(hash.data()),
                    encodedHashLength) != 0)
            {
                return {};
            }

            if (ASN_SEQUENCE_ADD(
                    &candidateCrl.entries.list,
                    entry.get()) != 0)
            {
                return {};
            }

            entry.release();
        }

        return vanetza::asn1::encode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            candidate.get());
    };

    auto persistSignedPayload =
        [&](const vanetza::ByteBuffer& payload,
            const std::filesystem::path& directory) -> bool
    {
        if (payload.empty())
        {
            return false;
        }

        vanetza::security::SignRequest request{};
        request.its_aid = kCrlAid;
        request.permissions = vanetza::ByteBuffer{0x01};

        vanetza::ByteBuffer payloadCopy(
            payload.begin(),
            payload.end());

        request.plain_message[vanetza::OsiLayer::Application] =
            std::move(payloadCopy);

        auto signedConfirm = signer.sign(std::move(request));

        if (!signedConfirm.secured_message)
        {
            return false;
        }

        vanetza::security::SecuredMessage signedVariant{
            *signedConfirm.secured_message
        };

        const auto* signedMessage =
            boost::get<vanetza::security::v3::SecuredMessage>(
                &signedVariant);

        if (!signedMessage ||
            signedMessage->protocol_version() != 3 ||
            !signedMessage->is_signed() ||
            signedMessage->its_aid() != kCrlAid)
        {
            return false;
        }

        const auto bytes = signedMessage->encode();

        return !bytes.empty() &&
            writeBuffer(directory / "crl.oer", bytes);
    };

    // Alternative, ASN.1-valid ETSI 102941 content. The loader must reject
    // it specifically because the CHOICE is not certificateRevocationList.
    auto encodeTlmPayload =
        [&]() -> vanetza::ByteBuffer
    {
        auto candidate =
            vanetza::asn1::make_unique<CrlData>(
                asn_DEF_Vanetza_Security_EtsiTs102941Data);

        candidate->version = Vanetza_Security_Version_v1;
        candidate->content.present =
            Vanetza_Security_EtsiTs102941DataContent_PR_certificateTrustListTlm;

        auto& ctl =
            candidate->content.choice.certificateTrustListTlm;

        ctl.version = Vanetza_Security_Version_v1;
        ctl.nextUpdate =
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24));
        ctl.isFullCtl = 1;
        ctl.ctlSequence = 1;

        std::string validationError;

        const bool valid =
            vanetza::asn1::validate(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                candidate.get(),
                validationError);

        std::cout
            << "CRL_TLM_FIXTURE DOMAIN=" << domain
            << " ASN1_VALID=" << (valid ? 1 : 0)
            << " ERROR=" << validationError
            << " RESULT=" << (valid ? "PASS" : "FAIL")
            << '\n';

        if (!valid)
        {
            return {};
        }

        return vanetza::asn1::encode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            candidate.get());
    };

    auto expectLoaderReject =
        [&](const std::filesystem::path& directory,
            const vanetza::security::HashedId8& expectedRoot) -> bool
    {
        try
        {
            auto candidate =
                ns3::V2xV3CrlLoader::LoadSnapshot(
                    directory,
                    domain,
                    expectedRoot,
                    verifier,
                    runtime.now());

            (void) candidate;
            return false;
        }
        catch (const std::exception&)
        {
            return true;
        }
    };

    auto reportNegative =
        [&](const char* testCase, bool rejected) -> bool
    {
        std::cout
            << "CRL_LOADER_NEGATIVE DOMAIN=" << domain
            << " CASE=" << testCase
            << " RESULT=" << (rejected ? "PASS" : "FAIL")
            << '\n';

        return rejected;
    };

    auto runSignedNegative =
        [&](const char* testCase,
            const vanetza::ByteBuffer& payload) -> bool
    {
        const auto caseDirectory =
            negativeRoot / testCase;

        const bool persisted =
            persistSignedPayload(payload, caseDirectory);

        return reportNegative(
            testCase,
            persisted &&
            expectLoaderReject(caseDirectory, *rootHash));
    };

    // The configured directory exists, but crl.oer is absent.
    const auto missingDirectory =
        negativeRoot / "missing";

    std::filesystem::create_directories(missingDirectory);

    const bool missingRejected =
        reportNegative(
            "missing-file",
            expectLoaderReject(missingDirectory, *rootHash));

    // Invalid OER bytes must not be accepted.
    const auto malformedDirectory =
        negativeRoot / "malformed";

    const vanetza::ByteBuffer malformedBytes{
        0xff, 0x00, 0x7f, 0x13
    };

    const bool malformedWritten =
        writeBuffer(
            malformedDirectory / "crl.oer",
            malformedBytes);

    const bool malformedRejected =
        reportNegative(
            "malformed-oer",
            malformedWritten &&
            expectLoaderReject(malformedDirectory, *rootHash));

    // Alter the persisted signed envelope. Verification or decoding must
    // reject it; it must never produce an active revocation lookup.
    const auto tamperedDirectory =
        negativeRoot / "tampered";

    auto tamperedBytes = envelopeOer;

    if (!tamperedBytes.empty())
    {
        tamperedBytes.back() ^= 0x01;
    }

    const bool tamperedWritten =
        !tamperedBytes.empty() &&
        writeBuffer(
            tamperedDirectory / "crl.oer",
            tamperedBytes);

    const bool tamperedRejected =
        reportNegative(
            "tampered-envelope",
            tamperedWritten &&
            expectLoaderReject(tamperedDirectory, *rootHash));

    // A valid CRL must not be accepted when the caller expects a different
    // Root identity, even when the domain verifier accepts its signature.
    const bool wrongRootRejected =
        reportNegative(
            "wrong-expected-root",
            expectLoaderReject(domainDirectory, *foreignRootHash));

    // Final-component symlinks must not be followed.
    const auto symlinkDirectory =
        negativeRoot / "symlink";

    std::filesystem::create_directories(symlinkDirectory);

    std::error_code symlinkError;
    std::filesystem::create_symlink(
        persistedPath,
        symlinkDirectory / "crl.oer",
        symlinkError);

    const bool symlinkRejected =
        reportNegative(
            "file-symlink",
            !symlinkError &&
            expectLoaderReject(symlinkDirectory, *rootHash));

    // The loader has a documented 1 MiB application-level input bound.
    const auto oversizedDirectory =
        negativeRoot / "oversized";

    const vanetza::ByteBuffer oversizedBytes(
        1024 * 1024 + 1,
        static_cast<std::uint8_t>(0x41));

    const bool oversizedWritten =
        writeBuffer(
            oversizedDirectory / "crl.oer",
            oversizedBytes);

    const bool oversizedRejected =
        reportNegative(
            "oversized-file",
            oversizedWritten &&
            expectLoaderReject(oversizedDirectory, *rootHash));

    const auto nowTime32 =
        vanetza::security::v3::convert_time32(runtime.now());

    const auto futurePayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(1)),
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24)),
            {*aaHash},
            8);

    const bool futureRejected =
        runSignedNegative("future-this-update", futurePayload);

    const auto expiredPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            vanetza::security::v3::convert_time32(
                runtime.now() - std::chrono::hours(48)),
            vanetza::security::v3::convert_time32(
                runtime.now() - std::chrono::hours(24)),
            {*aaHash},
            8);

    const bool expiredRejected =
        runSignedNegative("expired-next-update", expiredPayload);

    const auto invertedPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(2)),
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(1)),
            {*aaHash},
            8);

    const bool invertedRejected =
        runSignedNegative("inverted-time-range", invertedPayload);

    const auto equalPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            nowTime32,
            nowTime32,
            {*aaHash},
            8);

    const bool equalRejected =
        runSignedNegative("equal-time-range", equalPayload);

    const auto unsupportedDataVersionPayload =
        encodeCrlPayload(
            2,
            Vanetza_Security_Version_v1,
            nowTime32,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24)),
            {*aaHash},
            8);

    const bool unsupportedDataVersionRejected =
        runSignedNegative(
            "unsupported-data-version",
            unsupportedDataVersionPayload);

    const auto unsupportedCrlVersionPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            2,
            nowTime32,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24)),
            {*aaHash},
            8);

    const bool unsupportedCrlVersionRejected =
        runSignedNegative(
            "unsupported-crl-version",
            unsupportedCrlVersionPayload);

    const auto duplicatePayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            nowTime32,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24)),
            {*aaHash, *aaHash},
            8);

    const bool duplicateRejected =
        runSignedNegative("duplicate-hash", duplicatePayload);

    // CrlEntry is ASN.1 HashedId8 (fixed SIZE(8)). The ASN.1 encoder
    // correctly refuses to create a seven-byte entry. Instead, encode a
    // valid CRL and truncate its final hash octet before signing the raw
    // application payload. This produces an authenticated but incomplete
    // OER payload for the loader to reject.
    auto truncatedHashPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            nowTime32,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24)),
            {*aaHash},
            8);

    if (!truncatedHashPayload.empty())
    {
        truncatedHashPayload.pop_back();
    }

    const bool invalidHashLengthRejected =
        runSignedNegative(
            "truncated-hash-entry",
            truncatedHashPayload);

    const auto wrongChoicePayload = encodeTlmPayload();

    const bool wrongChoiceRejected =
        runSignedNegative("wrong-payload-choice", wrongChoicePayload);

    // Change the PSID/AID after signing. The loader must reject the wrong
    // AID at the envelope gate before attempting cryptographic verification.
    const auto wrongAidDirectory =
        negativeRoot / "wrong-aid";

    vanetza::security::v3::SecuredMessage wrongAidMessage;

    const bool wrongAidDecoded =
        wrongAidMessage.decode(envelopeOer);

    if (wrongAidDecoded)
    {
        wrongAidMessage.set_its_aid(
            static_cast<vanetza::ItsAid>(621));
    }

    const auto wrongAidBytes =
        wrongAidDecoded ? wrongAidMessage.encode()
                        : vanetza::ByteBuffer{};

    const bool wrongAidWritten =
        !wrongAidBytes.empty() &&
        writeBuffer(
            wrongAidDirectory / "crl.oer",
            wrongAidBytes);

    const bool wrongAidRejected =
        reportNegative(
            "wrong-aid",
            wrongAidWritten &&
            expectLoaderReject(wrongAidDirectory, *rootHash));

    // A signed and valid CRL with an empty entries SEQUENCE is accepted.
    const auto emptyPayload =
        encodeCrlPayload(
            Vanetza_Security_Version_v1,
            Vanetza_Security_Version_v1,
            nowTime32,
            vanetza::security::v3::convert_time32(
                runtime.now() + std::chrono::hours(24 * 7)),
            {},
            8);

    const auto emptyDirectory =
        negativeRoot / "empty-crl";

    bool emptyCrlAccepted = false;

    if (persistSignedPayload(emptyPayload, emptyDirectory))
    {
        try
        {
            const auto emptySnapshot =
                ns3::V2xV3CrlLoader::LoadSnapshot(
                    emptyDirectory,
                    domain,
                    *rootHash,
                    verifier,
                    runtime.now());

            emptyCrlAccepted =
                emptySnapshot.lookup &&
                !emptySnapshot.lookup->is_revoked(*rootHash, *aaHash);
        }
        catch (const std::exception& error)
        {
            std::cout
                << "CRL_LOADER_EMPTY_EXCEPTION DOMAIN=" << domain
                << " ERROR=" << error.what()
                << '\n';
        }
    }

    std::cout
        << "CRL_LOADER_EMPTY DOMAIN=" << domain
        << " ACCEPTED=" << (emptyCrlAccepted ? 1 : 0)
        << " RESULT=" << (emptyCrlAccepted ? "PASS" : "FAIL")
        << '\n';

    const bool loaderNegativeCasesPass =
        missingRejected &&
        malformedRejected &&
        tamperedRejected &&
        wrongRootRejected &&
        symlinkRejected &&
        oversizedRejected &&
        futureRejected &&
        expiredRejected &&
        invertedRejected &&
        equalRejected &&
        unsupportedDataVersionRejected &&
        unsupportedCrlVersionRejected &&
        duplicateRejected &&
        invalidHashLengthRejected &&
        wrongChoiceRejected &&
        wrongAidRejected;

    std::cout
        << "CRL_LOADER_NEGATIVE_SUITE DOMAIN=" << domain
        << " RESULT="
        << (loaderNegativeCasesPass ? "PASS" : "FAIL")
        << '\n';

    if (!loaderNegativeCasesPass)
    {
        return false;
    }

    // Access the authenticated SignedData payload through the installed
    // Vanetza helper, not through the old local Vanetza source checkout.
    const auto* outerData = signedV3->content();

    if (!outerData ||
        !outerData->content ||
        outerData->content->present !=
            Vanetza_Security_Ieee1609Dot2Content_PR_signedData ||
        !outerData->content->choice.signedData)
    {
        std::cout
            << "CRL_SIGNED_PAYLOAD_EXTRACTION DOMAIN=" << domain
            << " RESULT=FAIL REASON=SIGNED_DATA_NOT_PRESENT\n";
        return false;
    }

    const auto extractedPayload =
        vanetza::security::v3::get_payload(
            outerData->content->choice.signedData);

    if (extractedPayload.empty())
    {
        std::cout
            << "CRL_SIGNED_PAYLOAD_EXTRACTION DOMAIN=" << domain
            << " RESULT=FAIL REASON=EMPTY_PAYLOAD\n";
        return false;
    }

    std::cout
        << "CRL_SIGNED_PAYLOAD_EXTRACTION DOMAIN=" << domain
        << " BYTES=" << extractedPayload.size()
        << " RESULT=PASS\n";

    // Decode the payload recovered from the verified signed envelope.
    void* decoded = nullptr;

    const bool decodedOk =
        vanetza::asn1::decode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            &decoded,
            extractedPayload);

    if (!decodedOk || !decoded)
    {
        if (decoded)
        {
            vanetza::asn1::free(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                decoded);
        }

        std::cout
            << "CRL_OER_DECODING DOMAIN=" << domain
            << " RESULT=FAIL\n";
        return false;
    }

    auto* recovered =
        static_cast<CrlData*>(decoded);

    validationError.clear();

    const bool recoveredValid =
        vanetza::asn1::validate(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            recovered,
            validationError);

    bool payloadMatches = false;

    if (recoveredValid &&
        recovered->content.present ==
            Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList)
    {
        const auto& recoveredCrl =
            recovered->content.choice.certificateRevocationList;

        if (recoveredCrl.entries.list.count == 1 &&
            recoveredCrl.entries.list.array != nullptr &&
            recoveredCrl.entries.list.array[0] != nullptr)
        {
            const auto* recoveredEntry =
                recoveredCrl.entries.list.array[0];

            const bool bytesMatch =
                recoveredEntry->size == aaHash->size() &&
                std::equal(
                    recoveredEntry->buf,
                    recoveredEntry->buf + recoveredEntry->size,
                    aaHash->begin());

            payloadMatches =
                bytesMatch &&
                recoveredCrl.thisUpdate == tbsCrl.thisUpdate &&
                recoveredCrl.nextUpdate == tbsCrl.nextUpdate;
        }
    }

    vanetza::asn1::free(
        asn_DEF_Vanetza_Security_EtsiTs102941Data,
        decoded);

    const bool payloadCorrect =
        recoveredValid && payloadMatches;

    std::cout
        << "CRL_OER_DECODING DOMAIN=" << domain
        << " ASN1_VALID=" << (recoveredValid ? 1 : 0)
        << " RESULT=" << (recoveredValid ? "PASS" : "FAIL")
        << '\n';

    std::cout
        << "CRL_REVOKED_AA_HASH_MATCH DOMAIN=" << domain
        << " RESULT=" << (payloadCorrect ? "PASS" : "FAIL")
        << '\n';

    return payloadCorrect;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 8)
    {
        std::cerr
            << "Usage: crl_signed_payload "
            << "vehicle-root.cert vehicle-root.pem vehicle-aa.cert "
            << "spatem-root.cert spatem-root.pem spatem-aa.cert "
            << "output-directory\n";
        return 2;
    }

    try
    {
        const bool vehicle = TestDomain(
            "vehicle-v3",
            argv[1],
            argv[2],
            argv[3],
            argv[4],
            argv[7]);

        const bool spatem = TestDomain(
            "rsu-spatem-v3",
            argv[4],
            argv[5],
            argv[6],
            argv[1],
            argv[7]);

        const bool success = vehicle && spatem;

        std::cout
            << "CRL_SIGNED_PAYLOAD_TEST="
            << (success ? "PASS" : "FAIL")
            << '\n';

        return success ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "CRL_SIGNED_PAYLOAD_EXCEPTION="
            << error.what() << '\n';
        return 10;
    }
    catch (...)
    {
        std::cerr << "CRL_SIGNED_PAYLOAD_EXCEPTION=unknown\n";
        return 11;
    }
}
