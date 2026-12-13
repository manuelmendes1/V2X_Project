#include "spatem_v3_verify_service.h"
#include "v2x_pki_path_validator.h"
#include "v2x_v3_crl_manager.h"
#include "v2x_v3_crl_verifier.h"
#include "v2x_v3_certificate_id.h"

#include <filesystem>
#include <optional>
#include <stdexcept>

#include <ns3/log.h>

#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/position_provider.hpp>
#include <vanetza/common/runtime.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/certificate_cache.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/trust_store.hpp>

#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"

namespace ns3
{

namespace
{
} // namespace

struct SpatemV3VerifyService::Impl
{
    const vanetza::Runtime& runtime;
    std::unique_ptr<vanetza::security::Backend> backend;
    vanetza::security::v3::CertificateCache certificateCache;

    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;
    vanetza::security::v3::DefaultLocationChecker locationChecker;
    // The CRL verifier and manager must outlive the application validator.
    std::unique_ptr<V2xV3CrlVerifier> crlVerifier;
    std::unique_ptr<V2xV3CrlManager> crlManager;
    vanetza::security::v3::DefaultCertificateValidator certificateValidator;

    std::unique_ptr<vanetza::security::StraightVerifyService> verifier;

    Impl(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        const std::string& pkiDirectory,
        const std::string& revocationDirectory) :
        runtime(runtime)
    {
        if (pkiDirectory.empty())
        {
            throw std::runtime_error(
                "SPATEM PKI directory is required");
        }
        if (revocationDirectory.empty())
        {
            throw std::runtime_error(
                "SPATEM CRL directory is required with SPATEM PKI");
        }

        const auto directory = V2xPkiPathValidator::RequireDirectory(
            std::filesystem::path(pkiDirectory), "SPATEM");
        const auto rootFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-root.cert",
                "SPATEM", "certificate");
        const auto aaFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-aa.cert",
                "SPATEM", "certificate");

        const auto root =
            vanetza::security::v3::load_certificate_from_file(
                rootFile.path());
        const auto aa =
            vanetza::security::v3::load_certificate_from_file(
                aaFile.path());

        if (!issuerLookup.insert(aa) ||
            !issuerLookup.insert(root))
        {
            throw std::runtime_error(
                "SPATEM PKI issuer configuration is invalid");
        }

        const auto rootHash = root.calculate_digest();
        if (!rootHash)
        {
            throw std::runtime_error("SPATEM trust Root digest is unavailable");
        }

        // Trust is anchored only at the configured root certificate.
        trustStore.insert(root);

        backend =
            vanetza::security::create_backend("default");

        if (!backend)
        {
            throw std::runtime_error(
                "Unable to create SPATEM security backend");
        }

        // Do not disable temporal or geographic validation. If required
        // validation inputs are missing, initialization/verification must
        // fail rather than silently downgrade the policy.
        certificateValidator.use_runtime(&runtime);
        certificateValidator.use_position_provider(&position);
        certificateValidator.use_location_checker(&locationChecker);
        certificateValidator.use_issuer_lookup(&issuerLookup);
        certificateValidator.use_trust_store(&trustStore);

        verifier =
            std::make_unique<
                vanetza::security::StraightVerifyService>(
                    runtime,
                    *backend,
                    position);

        verifier->use_certificate_cache(&certificateCache);
        verifier->use_certificate_validator(&certificateValidator);

        // CRL authentication uses a dedicated validator without revocation,
        // so loading a CRL cannot recursively invoke the application manager.
        crlVerifier = std::make_unique<V2xV3CrlVerifier>(
            runtime,
            position,
            *backend,
            root,
            aa);
        crlManager = std::make_unique<V2xV3CrlManager>(
            std::filesystem::path(revocationDirectory),
            "SPATEM",
            *rootHash,
            crlVerifier->verifier(),
            runtime);

        certificateValidator.use_revocation_lookup(
            crlManager.get());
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
            "[SPATEM_V3_VERIFY] rejected aid="
            << aid
            << " reason=crl_unavailable"
            << " error="
            << error);
        return failure;
    }
};

SpatemV3VerifyService::SpatemV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& pkiDirectory,
    const std::string& revocationDirectory)
    : m_impl(std::make_unique<Impl>(
          runtime, position, pkiDirectory, revocationDirectory))
{
}

SpatemV3VerifyService::~SpatemV3VerifyService() = default;

vanetza::security::VerifyConfirm
SpatemV3VerifyService::verify(
    const vanetza::security::VerifyRequest& request)
{
    const auto requestedAid =
        vanetza::security::get_its_aid(request.secured_message);

    if (requestedAid != static_cast<vanetza::ItsAid>(137))
    {
        auto confirm = vanetza::security::VerifyConfirm{
            vanetza::security::VerificationReport::Configuration_Problem,
            requestedAid,
            {},
            vanetza::security::CertificateValidity(
                vanetza::security::CertificateInvalidReason::Off_Time_Period),
            {}
        };

        PacketContext* context = RxBridgeContext::Current();
        if (context != nullptr)
        {
            context->verificationPerformed = true;
            context->verificationSucceeded = false;
            context->verificationReport =
                static_cast<std::uint32_t>(confirm.report);
            context->verifiedItsAid =
                static_cast<std::uint32_t>(requestedAid);
        }
        return confirm;
    }

    if (auto failure = m_impl->EnsureCrlValid(requestedAid))
    {
        return *failure;
    }

    // Obtain the real cryptographic verdict from StraightVerifyService.
    auto confirm = m_impl->verifier->verify(request);

    const auto aid =
        vanetza::security::get_its_aid(
            request.secured_message);

    PacketContext* context = RxBridgeContext::Current();

    if (context != nullptr)
    {
        if (confirm.certificate_id)
        {
            context->verifiedCertificateIdHex =
                V2xV3CertificateId::ToHex(*confirm.certificate_id);
        }
        context->verificationPerformed = true;
        context->verificationSucceeded =
            confirm.report ==
            vanetza::security::VerificationReport::Success;
        context->verificationReport =
            static_cast<std::uint32_t>(confirm.report);
        context->verifiedItsAid =
            static_cast<std::uint32_t>(aid);
    }
    else
    {
        NS_LOG_UNCOND(
            "[SPATEM_V3_VERIFY] ERROR RxBridgeContext is null");
    }

    NS_LOG_UNCOND(
        "[SPATEM_V3_VERIFY]"
        << " aid=" << aid
        << " report=" << static_cast<unsigned>(confirm.report)
        << " cryptographic="
        << (confirm.report ==
                    vanetza::security::VerificationReport::Success
                ? "PASS"
                : "FAIL")
        << " context="
        << (context != nullptr ? "BOUND" : "NULL"));

    return confirm;
}

} // namespace ns3
