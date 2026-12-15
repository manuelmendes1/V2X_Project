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
    DenmV3VerifyProfile profile;
    std::string profileName;
    std::string pkiOwner;
    std::string diagnosticPrefix;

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
    bool pkiConfigured{false};

    explicit Impl(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        const std::string& pkiRunDirectory,
        const std::string& revocationDirectory,
        DenmV3VerifyProfile profile) :
        runtime(runtime),
        profile(profile),
        profileName(
            profile == DenmV3VerifyProfile::Vam ? "VAM"
            : profile == DenmV3VerifyProfile::Srem ? "SREM"
            : profile == DenmV3VerifyProfile::Ssem ? "SSEM"
                                                   : "Vehicle"),
        pkiOwner(
            profile == DenmV3VerifyProfile::Vam ? "VAM VRU"
            : profile == DenmV3VerifyProfile::Srem ? "SREM vehicle"
            : profile == DenmV3VerifyProfile::Ssem ? "SSEM vehicle"
                                                   : "DENM vehicle"),
        diagnosticPrefix(
            profile == DenmV3VerifyProfile::Vam ? "VAM_V3"
            : profile == DenmV3VerifyProfile::Srem ? "SREM_V3"
            : profile == DenmV3VerifyProfile::Ssem ? "SSEM_V3"
                                                   : "DENM_V3")
    {
        if (pkiRunDirectory.empty() && !revocationDirectory.empty())
        {
            throw std::runtime_error(
                pkiOwner + " CRL directory requires explicit " +
                profileName + " PKI");
        }

        vanetza::security::HashedId8 expectedRoot{};
        bool hasExpectedRoot = false;

        if (!pkiRunDirectory.empty())
        {
            const auto directory =
                V2xPkiPathValidator::RequireDirectory(
                    std::filesystem::path(pkiRunDirectory),
                    pkiOwner);

            const auto trustedRootFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "trust-store/trusted-root.cert",
                    pkiOwner,
                    "certificate");

            const auto aaFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/aa.cert",
                    pkiOwner,
                    "certificate");

            const auto chainRootFile =
                V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/root.cert",
                    pkiOwner,
                    "certificate");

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

            // The trust-store anchor and issuer-chain Root must be
            // exactly the same OER-encoded ETSI certificate.
            if (!SameCertificateEncoding(trustedRoot, chainRoot))
            {
                throw std::runtime_error(
                    profileName +
                    " PKI trust Root does not match issuer-chain Root");
            }

            const auto rootHash = trustedRoot.calculate_digest();
            if (!rootHash)
            {
                throw std::runtime_error(
                    profileName + " trust Root digest is unavailable");
            }

            expectedRoot = *rootHash;
            hasExpectedRoot = true;

            // The issuer lookup is scoped to this profile's AA and Root.
            if (!issuerLookup.insert(aa) ||
                !issuerLookup.insert(chainRoot))
            {
                throw std::runtime_error(
                    profileName + " PKI issuer chain is invalid");
            }

            // Only this profile's configured trust anchor is trusted.
            trustStore.insert(trustedRoot);

            certificateValidator.use_issuer_lookup(&issuerLookup);
            certificateValidator.use_trust_store(&trustStore);
        }

        // A configured PKI and its CRL directory are an indivisible pair.
        if (!pkiRunDirectory.empty() && revocationDirectory.empty())
        {
            throw std::runtime_error(
                profileName + " CRL directory is required with " +
                profileName + " PKI");
        }

        backend =
            vanetza::security::create_backend("default");

        if (!backend)
        {
            throw std::runtime_error(
                "Unable to create Vanetza default security backend");
        }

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

        realVerifier->use_certificate_cache(&certificateCache);
        realVerifier->use_certificate_validator(&certificateValidator);

        // Authenticate CRLs with a dedicated verifier without recursive
        // revocation lookup. Each instance owns its own manager and root.
        if (!pkiRunDirectory.empty())
        {
            if (!hasExpectedRoot)
            {
                throw std::runtime_error(
                    profileName + " trust Root digest was not initialized");
            }

            crlVerifier = std::make_unique<V2xV3CrlVerifier>(
                runtime,
                position,
                *backend,
                configuredRoot,
                configuredAa);

            crlManager = std::make_unique<V2xV3CrlManager>(
                std::filesystem::path(revocationDirectory),
                pkiOwner,
                expectedRoot,
                crlVerifier->verifier(),
                runtime);

            certificateValidator.use_revocation_lookup(crlManager.get());

            // CRL validity is checked lazily before each application message.
            pkiConfigured = true;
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
            vanetza::security::CertificateValidity(
                vanetza::security::CertificateInvalidReason::Off_Time_Period),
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
            "[" << diagnosticPrefix << "_VERIFY]"
            << " profile=" << profileName
            << " rejected AID=" << aid
            << " reason=crl_unavailable"
            << " error=" << error);

        return failure;
    }
};
DenmV3VerifyService::DenmV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& pkiRunDirectory,
    const std::string& revocationDirectory,
    DenmV3VerifyProfile profile) :
    m_impl(std::make_unique<Impl>(
        runtime,
        position,
        pkiRunDirectory,
        revocationDirectory,
        profile))
{
}

DenmV3VerifyService::~DenmV3VerifyService() = default;

vanetza::security::VerifyConfirm
DenmV3VerifyService::verify(
    const vanetza::security::VerifyRequest& request)
{
    // A PacketContext may be reused. Never retain security evidence
    // from a previous packet or verification attempt.
    if (PacketContext* ctx = RxBridgeContext::Current())
    {
        ctx->verificationPerformed = false;
        ctx->verificationSucceeded = false;
        ctx->verificationReport = 0;
        ctx->verifiedItsAid = 0;
        ctx->verifiedCertificateIdHex.clear();
        ctx->verifiedSsp.clear();
    }

    const vanetza::ItsAid aid =
        vanetza::security::get_its_aid(
            request.secured_message);

    NS_LOG_UNCOND(
        "[" << m_impl->diagnosticPrefix << "_VERIFY_ENTRY] "
        "profile=" << m_impl->profileName
        << " aid=" << aid);

    const bool isVehicleDenm =
        m_impl->profile == DenmV3VerifyProfile::Vehicle && aid == 37;

    const bool isVam =
        m_impl->profile == DenmV3VerifyProfile::Vam && aid == 638;
    const bool isSrem =
        m_impl->profile == DenmV3VerifyProfile::Srem && aid == 140;
    const bool isSsem =
        m_impl->profile == DenmV3VerifyProfile::Ssem && aid == 637;

    // DENM, VAM and SREM share verification mechanics, never trust
    // configuration. The profile gate is evaluated before CRL or
    // cryptographic verification.
    if ((isVehicleDenm || isVam || isSrem || isSsem) && m_impl->pkiConfigured)
    {
        if (auto failure = m_impl->EnsureCrlValid(aid))
        {
            return *failure;
        }

        struct SignerDiagnosticVisitor
        {
            const std::string& diagnosticPrefix;
            using result_type = void;

            void operator()(
                const vanetza::security::v2::SecuredMessage&) const
            {
                NS_LOG_UNCOND(
                    "[" << diagnosticPrefix
                    << "_SIGNER] ERROR unexpected_v2_message");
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
                    "[" << diagnosticPrefix << "_SIGNER] "
                    "contains_certificate="
                    << (hasCertificate ? 1 : 0)
                    << " "
                    "certificate_id="
                    << (certificateId ? 1 : 0));
            }
        };

        SignerDiagnosticVisitor signerVisitor{
            m_impl->diagnosticPrefix};
        request.secured_message.apply_visitor(signerVisitor);

        auto confirm =
            m_impl->realVerifier->verify(request);

        PacketContext* ctx =
            RxBridgeContext::Current();

        if (ctx)
        {
            const bool verified =
                confirm.report ==
                vanetza::security::VerificationReport::Success;

            // Publish certificate identity only after a successful
            // cryptographic verification.
            if (verified && confirm.certificate_id)
            {
                ctx->verifiedCertificateIdHex =
                    V2xV3CertificateId::ToHex(*confirm.certificate_id);
            }

            ctx->verificationPerformed = true;
            ctx->verificationSucceeded = verified;
            ctx->verificationReport =
                static_cast<std::uint32_t>(confirm.report);
            ctx->verifiedItsAid =
                verified
                    ? static_cast<std::uint32_t>(confirm.its_aid)
                    : static_cast<std::uint32_t>(aid);

            // Only the protocol-specific profiles publish their SSP.
            if (verified &&
                ((isSrem && confirm.its_aid == static_cast<vanetza::ItsAid>(140)) ||
                 (isSsem && confirm.its_aid == static_cast<vanetza::ItsAid>(637))))
            {
                ctx->verifiedSsp.assign(
                    confirm.permissions.begin(),
                    confirm.permissions.end());
            }
        }
        else
        {
            NS_LOG_UNCOND(
                "[V3_VERIFY] ERROR profile="
                << m_impl->profileName
                << " RxBridgeContext is null");
        }

        NS_LOG_UNCOND(
            "[" << m_impl->diagnosticPrefix << "_VERIFY] "
            "protocol_version=3 "
            "profile="
            << m_impl->profileName
            << " aid="
            << aid
            << " report="
            << VerificationReportToString(confirm.report)
            << " cryptographic="
            << (confirm.report ==
                    vanetza::security::VerificationReport::Success
                    ? "PASS"
                    : "FAIL")
            << " context="
            << (ctx ? "BOUND" : "NULL"));

        return confirm;
    }

    // CAM is exclusively part of the Vehicle profile.
    if (aid == 36 &&
        m_impl->profile == DenmV3VerifyProfile::Vehicle &&
        m_impl->pkiConfigured)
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
            const bool verified =
                confirm.report ==
                vanetza::security::VerificationReport::Success;

            if (verified && confirm.certificate_id)
            {
                ctx->verifiedCertificateIdHex =
                    V2xV3CertificateId::ToHex(*confirm.certificate_id);
            }

            ctx->verificationPerformed = true;
            ctx->verificationSucceeded = verified;
            ctx->verificationReport =
                static_cast<std::uint32_t>(confirm.report);
            ctx->verifiedItsAid =
                verified
                    ? static_cast<std::uint32_t>(confirm.its_aid)
                    : static_cast<std::uint32_t>(aid);
        }
        else
        {
            NS_LOG_UNCOND(
                "[CAM_V3_VERIFY] ERROR RxBridgeContext is null");
        }

        NS_LOG_UNCOND(
            "[CAM_V3_VERIFY] "
            "protocol_version=3 "
            "aid=36 "
            "report="
            << VerificationReportToString(confirm.report)
            << " cryptographic="
            << (confirm.report ==
                    vanetza::security::VerificationReport::Success
                    ? "PASS"
                    : "FAIL")
            << " context="
            << (ctx ? "BOUND" : "NULL"));

        return confirm;
    }

    // No application may be verified outside its configured trust profile.
    auto confirm = vanetza::security::VerifyConfirm{
        vanetza::security::VerificationReport::Configuration_Problem,
        aid,
        {},
        vanetza::security::CertificateValidity(
            vanetza::security::CertificateInvalidReason::Off_Time_Period),
        {}
    };

    const char* rejectionReason = "aid_not_permitted_for_profile";

    if (m_impl->profile == DenmV3VerifyProfile::Vehicle &&
        (aid == 36 || aid == 37))
    {
        rejectionReason = "vehicle_pki_not_configured";
    }
    else if (m_impl->profile == DenmV3VerifyProfile::Vam && aid == 638)
    {
        rejectionReason = "vam_pki_not_configured";
    }
    else if (m_impl->profile == DenmV3VerifyProfile::Srem && aid == 140)
    {
        rejectionReason = "srem_pki_not_configured";
    }
    else if (m_impl->profile == DenmV3VerifyProfile::Ssem && aid == 637)
    {
        rejectionReason = "ssem_pki_not_configured";
    }

    PacketContext* ctx = RxBridgeContext::Current();
    if (ctx)
    {
        ctx->verificationPerformed = true;
        ctx->verificationSucceeded = false;
        ctx->verificationReport =
            static_cast<std::uint32_t>(confirm.report);
        ctx->verifiedItsAid = static_cast<std::uint32_t>(aid);
        ctx->reason = rejectionReason;
    }
    else
    {
        NS_LOG_UNCOND(
            "[V3_VERIFY] configuration failure without RxBridgeContext"
            << " profile=" << m_impl->profileName);
    }

    NS_LOG_UNCOND(
        "[V3_VERIFY] rejected"
        << " profile=" << m_impl->profileName
        << " AID=" << aid
        << " reason=" << rejectionReason);

    return confirm;
}
} // namespace ns3
