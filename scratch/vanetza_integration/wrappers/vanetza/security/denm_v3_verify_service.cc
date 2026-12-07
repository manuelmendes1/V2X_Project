#include "denm_v3_verify_service.h"
#include "v2x_pki_path_validator.h"
#include "v2x_v3_crl_manager.h"
#include "v2x_v3_crl_verifier.h"
#include "v2x_v3_certificate_id.h"

#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/runtime.hpp>
#include <vanetza/common/position_provider.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/certificate_validity.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/verify_service.hpp>
#include <vanetza/security/v3/certificate_cache.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/security/v3/secured_message.hpp>

#include <ns3/log.h>

#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"

#include <algorithm>
#include <filesystem>
#include <optional>
#include <stdexcept>

namespace ns3
{

namespace
{

bool
SameCertificateEncoding(
    const vanetza::security::v3::Certificate& left,
    const vanetza::security::v3::Certificate& right)
{
    const auto leftEncoding = left.encode();
    const auto rightEncoding = right.encode();

    return leftEncoding.size() == rightEncoding.size() &&
           std::equal(
               leftEncoding.begin(),
               leftEncoding.end(),
               rightEncoding.begin());
}

const char*
VerificationReportToString(

    vanetza::security::VerificationReport report)
{
    using vanetza::security::VerificationReport;

    switch (report)
    {
    case VerificationReport::Success:
        return "SUCCESS";

    case VerificationReport::False_Signature:
        return "FALSE_SIGNATURE";

    case VerificationReport::Invalid_Certificate:
        return "INVALID_CERTIFICATE";

    case VerificationReport::Revoked_Certificate:
        return "REVOKED_CERTIFICATE";

    case VerificationReport::Inconsistent_Chain:
        return "INCONSISTENT_CHAIN";

    case VerificationReport::Invalid_Timestamp:
        return "INVALID_TIMESTAMP";

    case VerificationReport::Duplicate_Message:
        return "DUPLICATE_MESSAGE";

    case VerificationReport::Invalid_Mobility_Data:
        return "INVALID_MOBILITY_DATA";

    case VerificationReport::Unsigned_Message:
        return "UNSIGNED_MESSAGE";

    case VerificationReport::Signer_Certificate_Not_Found:
        return "SIGNER_CERTIFICATE_NOT_FOUND";

    case VerificationReport::Unsupported_Signer_Identifier_Type:
        return "UNSUPPORTED_SIGNER_IDENTIFIER_TYPE";

    case VerificationReport::Incompatible_Protocol:
        return "INCOMPATIBLE_PROTOCOL";

    case VerificationReport::Configuration_Problem:
        return "CONFIGURATION_PROBLEM";
    }

    return "UNKNOWN";
}

} // namespace

struct DenmV3VerifyService::Impl
{
    const vanetza::Runtime& runtime;
    std::unique_ptr<vanetza::security::Backend> backend;

    vanetza::security::v3::CertificateCache certificateCache;

    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;
    vanetza::security::v3::Certificate configuredRoot;
    vanetza::security::v3::Certificate configuredAa;

    vanetza::security::v3::DefaultLocationChecker locationChecker;
    // The CRL verifier and manager must outlive the application validator.
    std::unique_ptr<V2xV3CrlVerifier> crlVerifier;
    std::unique_ptr<V2xV3CrlManager> crlManager;
    vanetza::security::v3::DefaultCertificateValidator certificateValidator;

    std::unique_ptr<vanetza::security::StraightVerifyService> realVerifier;
    bool vehiclePkiConfigured{false};


    explicit Impl(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        const std::string& vehiclePkiRunDirectory,
        const std::string& revocationDirectory) :
        runtime(runtime)
    {
        if (vehiclePkiRunDirectory.empty() && !revocationDirectory.empty())
        {
            throw std::runtime_error(
                "DENM vehicle CRL directory requires explicit Vehicle PKI");
        }
        vanetza::security::HashedId8 expectedRoot{};
        bool hasExpectedRoot = false;

        if (!vehiclePkiRunDirectory.empty())
        {
            const auto directory =
                V2xPkiPathValidator::RequireDirectory(std::filesystem::path(vehiclePkiRunDirectory), "DENM vehicle");

            const auto trustedRootFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "trust-store/trusted-root.cert",
                    "DENM vehicle", "certificate");

            const auto aaFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/aa.cert",
                    "DENM vehicle", "certificate");

            const auto chainRootFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/root.cert",
                    "DENM vehicle", "certificate");

            const auto trustedRoot =
                vanetza::security::v3::load_certificate_from_file(
                    trustedRootFile.path());

            const auto aa =
                vanetza::security::v3::load_certificate_from_file(
                    aaFile.path());

            configuredRoot = trustedRoot;
            configuredAa = aa;

            const auto chainRoot =
                vanetza::security::v3::load_certificate_from_file(
                    chainRootFile.path());

            // The trust-store anchor and the issuer-chain Root must be
            // exactly the same OER-encoded ETSI certificate.
            if (!SameCertificateEncoding(trustedRoot, chainRoot))
            {
                throw std::runtime_error(
                    "DENM vehicle PKI trust Root does not match "
                    "issuer-chain Root");
            }

            const auto rootHash = trustedRoot.calculate_digest();
            if (!rootHash)
            {
                throw std::runtime_error(
                    "DENM vehicle trust Root digest is unavailable");
            }
            expectedRoot = *rootHash;
            hasExpectedRoot = true;

            // The issuer lookup must contain the AA and Root so that
            // the AT -> AA -> Root chain can be resolved.
            if (!issuerLookup.insert(aa) ||
                !issuerLookup.insert(chainRoot))
            {
                throw std::runtime_error(
                    "DENM vehicle PKI issuer chain is invalid");
            }

            // Only the configured trust anchor is trusted directly.
            trustStore.insert(trustedRoot);

            certificateValidator.use_issuer_lookup(
                &issuerLookup);

            certificateValidator.use_trust_store(
                &trustStore);
        }

        // Validate the PKI chain first so malformed or incomplete
        // trust configuration is not masked by a missing CRL directory.
        if (!vehiclePkiRunDirectory.empty() && revocationDirectory.empty())
        {
            throw std::runtime_error(
                "DENM vehicle CRL directory is required with Vehicle PKI");
        }

        backend =
            vanetza::security::create_backend("default");

        if (!backend)
        {
            throw std::runtime_error(
                "Unable to create Vanetza default security backend");
        }

        // Validate certificate validity against the receiver's
        // ITS runtime and geographic position. Neither temporal nor
        // geographic checks may be silently disabled.
        certificateValidator.use_runtime(&runtime);
        certificateValidator.use_position_provider(&position);
        certificateValidator.use_location_checker(&locationChecker);
        certificateValidator.disable_time_checks(false);
        certificateValidator.disable_location_checks(false);

        realVerifier =
            std::make_unique<
                vanetza::security::StraightVerifyService>(
                    runtime,
                    *backend,
                    position);

        realVerifier->use_certificate_cache(
            &certificateCache);

        realVerifier->use_certificate_validator(
            &certificateValidator);

        // CRL authentication uses a dedicated validator without revocation,
        // so loading a CRL cannot recursively invoke the application manager.
        if (!vehiclePkiRunDirectory.empty())
        {
            if (!hasExpectedRoot)
            {
                throw std::runtime_error(
                    "DENM vehicle trust Root digest was not initialized");
            }

            crlVerifier = std::make_unique<V2xV3CrlVerifier>(
                runtime,
                position,
                *backend,
                configuredRoot,
                configuredAa);
            crlManager = std::make_unique<V2xV3CrlManager>(
                std::filesystem::path(revocationDirectory),
                "DENM vehicle",
                expectedRoot,
                crlVerifier->verifier(),
                runtime);

            certificateValidator.use_revocation_lookup(
                crlManager.get());

            // CRL validity is checked lazily before each application message.
            vehiclePkiConfigured = true;
        }
    }

    std::optional<vanetza::security::VerifyConfirm> EnsureCrlValid(
        vanetza::ItsAid aid)
    {
        std::string error;
        if (crlManager->EnsureValid(runtime.now(), error))
        {
            return std::nullopt;
        }

        vanetza::security::VerifyConfirm failure{
            vanetza::security::VerificationReport::Configuration_Problem,
            aid,
            {},
            vanetza::security::CertificateValidity::valid(),
            {}};

        PacketContext* context = RxBridgeContext::Current();
        if (context)
        {
            context->verificationPerformed = true;
            context->verificationSucceeded = false;
            context->verificationReport =
                static_cast<std::uint32_t>(failure.report);
            context->verifiedItsAid = static_cast<std::uint32_t>(aid);
            context->reason = "crl_unavailable";
        }

        NS_LOG_UNCOND(
            "[DENM_V3_VERIFY] rejected AID="
            << aid
            << " reason=crl_unavailable"
            << " error="
            << error);
        return failure;
    }
};

DenmV3VerifyService::DenmV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& vehiclePkiRunDirectory,
    const std::string& revocationDirectory) :
    m_impl(std::make_unique<Impl>(
        runtime,
        position,
        vehiclePkiRunDirectory,
        revocationDirectory))
{
}

DenmV3VerifyService::~DenmV3VerifyService() = default;

vanetza::security::VerifyConfirm
DenmV3VerifyService::verify(
    const vanetza::security::VerifyRequest& request)
{
    const vanetza::ItsAid aid =
        vanetza::security::get_its_aid(
            request.secured_message);

    NS_LOG_UNCOND(
        "[DENM_V3_VERIFY_ENTRY] aid="
        << aid);

    //----------------------------------------------------------------------
    // Vehicle applications: DENM / AID 37 and VAM / AID 638
    //
    // Real ETSI Security V3 verification using the vehicle trust domain.
    // VAM reuses the vehicle PKI until a dedicated VRU/VAM PKI profile is
    // provisioned; the certificate must still carry an explicit AID 638
    // application permission.
    //----------------------------------------------------------------------
    if ((aid == 37 || aid == 638) && m_impl->vehiclePkiConfigured)
    {
        if (auto failure = m_impl->EnsureCrlValid(aid))
        {
            return *failure;
        }

    struct SignerDiagnosticVisitor
    {
        using result_type = void;

        void operator()(
            const vanetza::security::v2::SecuredMessage&) const
        {
            NS_LOG_UNCOND(
                "[DENM_V3_SIGNER] ERROR unexpected_v2_message");
        }

        void operator()(
            const vanetza::security::v3::SecuredMessage& message) const
        {
            const auto signer_identifier =
                message.signer_identifier();

            const bool hasCertificate =
                vanetza::security::v3::contains_certificate(
                    signer_identifier);

            const auto certificateId =
                vanetza::security::v3::get_certificate_id(
                    signer_identifier);

            NS_LOG_UNCOND(
                "[DENM_V3_SIGNER] "
                "contains_certificate="
                << (hasCertificate ? 1 : 0)
                << " "
                "certificate_id="
                << (certificateId ? 1 : 0));
        }
    };

    SignerDiagnosticVisitor signerVisitor;
    request.secured_message.apply_visitor(signerVisitor);

    auto confirm =
        m_impl->realVerifier->verify(request);

    // resto do código permanece igual

        PacketContext* ctx =
            RxBridgeContext::Current();

        if (ctx)
        {
            if (confirm.certificate_id)
            {
                ctx->verifiedCertificateIdHex =
                    V2xV3CertificateId::ToHex(*confirm.certificate_id);
            }
            ctx->verificationPerformed = true;
            ctx->verificationSucceeded =
                confirm.report ==
                vanetza::security::VerificationReport::Success;

            ctx->verificationReport =
                static_cast<uint32_t>(confirm.report);

            ctx->verifiedItsAid =
                static_cast<uint32_t>(aid);
        }
        else
        {
            NS_LOG_UNCOND(
                "[DENM_V3_VERIFY] ERROR "
                "RxBridgeContext is null");
        }

        NS_LOG_UNCOND(
            "[DENM_V3_VERIFY] "
            "protocol_version=3 "
            "aid="
            << aid
            << " "
            "report="
            << VerificationReportToString(confirm.report)
            << " "
            "cryptographic="
            << (confirm.report ==
                    vanetza::security::VerificationReport::Success
                    ? "PASS"
                    : "FAIL")
            << " "
            "context="
            << (ctx ? "BOUND" : "NULL"));

        return confirm;
    }

    //----------------------------------------------------------------------
    // CAM / AID 36
    //
    // Strict vehicle PKI: perform real ETSI Security V3 verification.
    if (aid == 36 && m_impl->vehiclePkiConfigured)
    {
        if (auto failure = m_impl->EnsureCrlValid(aid))
        {
            return *failure;
        }

        NS_LOG_UNCOND("[CAM_V3_VERIFY_ENTRY] aid=36");

        auto confirm =
            m_impl->realVerifier->verify(request);

        PacketContext* ctx =
            RxBridgeContext::Current();

        if (ctx)
        {
            if (confirm.certificate_id)
            {
                ctx->verifiedCertificateIdHex =
                    V2xV3CertificateId::ToHex(*confirm.certificate_id);
            }
            ctx->verificationPerformed = true;
            ctx->verificationSucceeded =
                confirm.report ==
                vanetza::security::VerificationReport::Success;
            ctx->verificationReport =
                static_cast<uint32_t>(confirm.report);
            ctx->verifiedItsAid =
                static_cast<uint32_t>(aid);
        }
        else
        {
            NS_LOG_UNCOND(
                "[CAM_V3_VERIFY] ERROR "
                "RxBridgeContext is null");
        }

        NS_LOG_UNCOND(
            "[CAM_V3_VERIFY] "
            "protocol_version=3 "
            "aid=36 "
            "report="
            << VerificationReportToString(confirm.report)
            << " "
            "cryptographic="
            << (confirm.report ==
                    vanetza::security::VerificationReport::Success
                    ? "PASS"
                    : "FAIL")
            << " "
            "context="
            << (ctx ? "BOUND" : "NULL"));

        return confirm;
    }

    // No CAM/DENM profile may be verified without its configured PKI.
    // Unknown AIDs also fail closed.
    auto confirm = vanetza::security::VerifyConfirm{
        vanetza::security::VerificationReport::Configuration_Problem,
        aid,
        {},
        vanetza::security::CertificateValidity::valid(),
        {}
    };

    PacketContext* ctx = RxBridgeContext::Current();
    if (ctx)
    {
        ctx->verificationPerformed = true;
        ctx->verificationSucceeded = false;
        ctx->verificationReport = static_cast<uint32_t>(confirm.report);
        ctx->verifiedItsAid = static_cast<uint32_t>(aid);
    }
    else
    {
        NS_LOG_UNCOND("[DENM_V3_VERIFY] configuration failure without RxBridgeContext");
    }

    const char* rejectionReason =
        (aid == 36 || aid == 37 || aid == 638)
            ? "vehicle_pki_not_configured"
            : "unsupported_aid";

    NS_LOG_UNCOND(
        "[DENM_V3_VERIFY] rejected AID="
        << aid
        << " reason="
        << rejectionReason);
    return confirm;
}

} // namespace ns3
