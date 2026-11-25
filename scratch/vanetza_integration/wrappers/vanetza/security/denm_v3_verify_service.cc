#include "denm_v3_verify_service.h"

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
#include <stdexcept>

namespace ns3
{

namespace
{

std::filesystem::path
RequireVehiclePkiRunDirectory(
    const std::string& directory)
{
    namespace fs = std::filesystem;

    std::error_code ec;

    const fs::path absoluteDirectory =
        fs::absolute(fs::path(directory), ec).lexically_normal();

    if (ec)
    {
        throw std::runtime_error(
            "DENM vehicle PKI run directory cannot be resolved");
    }

    const fs::path canonicalDirectory =
        fs::canonical(absoluteDirectory, ec);

    if (ec || canonicalDirectory != absoluteDirectory)
    {
        throw std::runtime_error(
            "DENM vehicle PKI run directory must be canonical "
            "and contain no symlink path components");
    }

    const auto status =
        fs::symlink_status(canonicalDirectory, ec);

    if (ec ||
        fs::is_symlink(status) ||
        !fs::is_directory(status))
    {
        throw std::runtime_error(
            "DENM vehicle PKI run path is not a regular directory");
    }

    return canonicalDirectory;
}

std::filesystem::path
RequireVehiclePkiFile(
    const std::filesystem::path& directory,
    const char* relativeName)
{
    namespace fs = std::filesystem;

    const fs::path relativePath(relativeName);
    const fs::path parentPath =
        directory / relativePath.parent_path();

    std::error_code ec;

    const auto parentStatus =
        fs::symlink_status(parentPath, ec);

    if (ec ||
        fs::is_symlink(parentStatus) ||
        !fs::is_directory(parentStatus))
    {
        throw std::runtime_error(
            "DENM vehicle PKI certificate directory is missing "
            "or is a symlink");
    }

    const fs::path filePath =
        directory / relativePath;

    ec.clear();

    const auto fileStatus =
        fs::symlink_status(filePath, ec);

    if (ec ||
        fs::is_symlink(fileStatus) ||
        !fs::is_regular_file(fileStatus))
    {
        throw std::runtime_error(
            "DENM vehicle PKI certificate must be a regular "
            "non-symlink file: " + filePath.string());
    }

    ec.clear();

    const auto size =
        fs::file_size(filePath, ec);

    if (ec || size == 0)
    {
        throw std::runtime_error(
            "DENM vehicle PKI certificate is empty or unreadable: " +
            filePath.string());
    }

    return filePath;
}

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
    std::unique_ptr<vanetza::security::Backend> backend;

    vanetza::security::v3::CertificateCache certificateCache;

    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;

    vanetza::security::v3::DefaultLocationChecker locationChecker;
    vanetza::security::v3::DefaultCertificateValidator certificateValidator;

    std::unique_ptr<vanetza::security::StraightVerifyService> realVerifier;
    bool vehiclePkiConfigured{false};

    std::unique_ptr<vanetza::security::DummyVerifyService> fallbackVerifier;

    explicit Impl(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        const std::string& vehiclePkiRunDirectory)
    {
        if (!vehiclePkiRunDirectory.empty())
        {
            const auto directory =
                RequireVehiclePkiRunDirectory(
                    vehiclePkiRunDirectory);

            const auto trustedRootPath =
                RequireVehiclePkiFile(
                    directory,
                    "trust-store/trusted-root.cert");

            const auto aaPath =
                RequireVehiclePkiFile(
                    directory,
                    "certificate-chain/aa.cert");

            const auto chainRootPath =
                RequireVehiclePkiFile(
                    directory,
                    "certificate-chain/root.cert");

            const auto trustedRoot =
                vanetza::security::v3::load_certificate_from_file(
                    trustedRootPath.string());

            const auto aa =
                vanetza::security::v3::load_certificate_from_file(
                    aaPath.string());

            const auto chainRoot =
                vanetza::security::v3::load_certificate_from_file(
                    chainRootPath.string());

            // The trust-store anchor and the issuer-chain Root must be
            // exactly the same OER-encoded ETSI certificate.
            if (!SameCertificateEncoding(trustedRoot, chainRoot))
            {
                throw std::runtime_error(
                    "DENM vehicle PKI trust Root does not match "
                    "issuer-chain Root");
            }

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

        // Preserve existing CAM / non-DENM behavior.
        fallbackVerifier =
            std::make_unique<
                vanetza::security::DummyVerifyService>(
                    vanetza::security::VerificationReport::Success,
                    vanetza::security::CertificateValidity::valid());

        // Strict vehicle PKI is active only after successful initialization.
        vehiclePkiConfigured = !vehiclePkiRunDirectory.empty();
    }
};

DenmV3VerifyService::DenmV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& vehiclePkiRunDirectory) :
    m_impl(std::make_unique<Impl>(
        runtime,
        position,
        vehiclePkiRunDirectory))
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
    // DENM / AID 37
    //
    // Real ETSI Security V3 verification.
    //----------------------------------------------------------------------
    if (aid == 37)
{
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
            "aid=37 "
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
        NS_LOG_UNCOND("[CAM_V3_VERIFY_ENTRY] aid=36");

        auto confirm =
            m_impl->realVerifier->verify(request);

        PacketContext* ctx =
            RxBridgeContext::Current();

        if (ctx)
        {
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

    // Compatibility mode: fallback is explicit and only applies
    // when no vehicle PKI directory was configured.
    if (aid == 36 && !m_impl->vehiclePkiConfigured)
    {
        NS_LOG_UNCOND(
            "[CAM_V3_VERIFY] aid=36 mode=LEGACY_FALLBACK "
            "cryptographic=NOT_PERFORMED");

        return m_impl->fallbackVerifier->verify(request);
    }

    // Every AID outside the explicit CAM/DENM profiles fails closed.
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

    NS_LOG_UNCOND(
        "[DENM_V3_VERIFY] rejected unsupported AID=" << aid);
    return confirm;
}

} // namespace ns3
