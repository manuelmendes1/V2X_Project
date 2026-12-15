#include "denm_v3_sign_service.h"
#include "v2x_pki_path_validator.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/core/v2x_log.h"


#include <boost/variant/get.hpp>

#include <vanetza/common/its_aid.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/secured_message.hpp>

#include <ns3/log.h>

#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <algorithm>
#include <filesystem>

namespace ns3 {

namespace
{

constexpr vanetza::ItsAid kCamItsAid = 36;
constexpr vanetza::ItsAid kDenmItsAid = 37;
constexpr vanetza::ItsAid kVamItsAid = 638;
constexpr vanetza::ItsAid kSremItsAid = 140;
constexpr vanetza::ItsAid kSsemItsAid = 637;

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

} // namespace





    DenmV3SignService::DenmV3SignService(
        vanetza::ManualRuntime& runtime,
        vanetza::PositionProvider& position,
        std::uint32_t stationId,
        const ActiveCredentialProvider& credentialProvider,
        CredentialMaterialResolver& materialResolver,
        const std::string& vehiclePkiRunDirectory)
    :
        m_backend(
            vanetza::security::create_backend("default")),

        m_certificateValidator(),
        m_certificateProvider(nullptr),
        m_signHeaderPolicy(nullptr),
        m_denmSigner(nullptr),

        m_credentialProvider(credentialProvider),
        m_materialResolver(materialResolver),

        m_runtime(runtime),
        m_position(position),
        m_stationId(stationId)
    {
        if (!m_backend)
        {
            throw std::runtime_error(
                "Unable to create Vanetza crypto backend");
        }

        const auto directory =
            V2xPkiPathValidator::RequireDirectory(std::filesystem::path(vehiclePkiRunDirectory), "Vehicle V3");

        const auto trustedRootFile =
            V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "trust-store/trusted-root.cert",
                    "Vehicle V3", "certificate");

        const auto aaFile =
            V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/aa.cert",
                    "Vehicle V3", "certificate");

        const auto chainRootFile =
            V2xPkiPathValidator::RequireSecureFile(
                    directory,
                    "certificate-chain/root.cert",
                    "Vehicle V3", "certificate");

        const auto trustedRoot =
            vanetza::security::v3::load_certificate_from_file(
                trustedRootFile.path());

        const auto aa =
            vanetza::security::v3::load_certificate_from_file(
                aaFile.path());

        const auto chainRoot =
            vanetza::security::v3::load_certificate_from_file(
                chainRootFile.path());

        // Only the configured Root is a trust anchor. The Root in the
        // issuer chain must be exactly the same OER certificate.
        if (!SameCertificateEncoding(trustedRoot, chainRoot))
        {
            throw std::runtime_error(
                "Vehicle V3 PKI trust Root does not match issuer-chain Root");
        }

        if (!m_issuerLookup.insert(aa) ||
            !m_issuerLookup.insert(chainRoot))
        {
            throw std::runtime_error(
                "Vehicle V3 PKI issuer chain is invalid");
        }

        m_trustStore.insert(trustedRoot);

        // The validator retains non-owning references to these objects.
        m_certificateValidator.use_runtime(&m_runtime);
        m_certificateValidator.use_position_provider(&m_position);
        m_certificateValidator.use_location_checker(&m_locationChecker);
        m_certificateValidator.use_issuer_lookup(&m_issuerLookup);
        m_certificateValidator.use_trust_store(&m_trustStore);

        if (!ReloadActiveCredential())
        {
            throw std::runtime_error(
                "Unable to initialize vehicle CAM/DENM V3 signer credential");
        }
    }


    bool
    DenmV3SignService::ReloadActiveCredential()
    {
        const VehicleCredential* credential =
            m_credentialProvider.GetActiveCredential();

        if (credential == nullptr)
        {
            return false;
        }

        std::unique_ptr<DenmV3CredentialMaterial> material;

        try
        {
            material =
                m_materialResolver.Resolve(*credential);
        }
        catch (...)
        {
            return false;
        }

        if (!material)
        {
            return false;
        }

        // The active ticket must explicitly authorize at least one of the
        // applications this signer can emit. Authorization is recorded per
        // AID and enforced again in sign(), so a VAM-only ticket cannot be
        // used for CAM/DENM and a CAM/DENM ticket cannot be used for VAM.
        const auto validFor =
            [this, &material](vanetza::ItsAid aid)
            {
                return m_certificateValidator.valid_for_signing(
                           material->certificate,
                           aid) ==
                       vanetza::security::v3::CertificateValidator::
                           Verdict::Valid;
            };

        const bool camAuthorized = validFor(kCamItsAid);
        const bool denmAuthorized = validFor(kDenmItsAid);
        const bool vamAuthorized = validFor(kVamItsAid);
        const bool sremAuthorized = validFor(kSremItsAid);
        const bool ssemAuthorized = validFor(kSsemItsAid);

        if (!camAuthorized &&
            !denmAuthorized &&
            !vamAuthorized &&
            !sremAuthorized &&
            !ssemAuthorized)
        {
            return false;
        }

        const auto certificateId = material->certificate.calculate_digest();
        if (!certificateId)
        {
            return false;
        }

        std::string registrationError;
        if (!V2xV3IdentityRegistry::Instance().Register(
                *certificateId, m_stationId, registrationError))
        {
            return false;
        }

        try
        {
            auto newCertificateProvider =
                std::make_unique<
                    vanetza::security::v3::
                        StaticCertificateProvider>(
                    material->certificate,
                    material->privateKey);

            auto newSignHeaderPolicy =
                std::make_unique<
                    vanetza::security::v3::
                        DefaultSignHeaderPolicy>(
                    m_runtime,
                    m_position,
                    *newCertificateProvider);

            // The first message signed with this active ticket must carry
            // its full certificate so receivers can establish the signer.
            newSignHeaderPolicy->request_certificate();

            auto newDenmSigner =
                std::make_unique<
                    vanetza::security::v3::
                        StraightSignService>(
                    *newCertificateProvider,
                    *m_backend,
                    *newSignHeaderPolicy,
                    m_certificateValidator);

            // Destroy the old signer before replacing the objects it
            // references. The new objects remain alive after unique_ptr moves.
            m_denmSigner =
                std::move(newDenmSigner);

            m_signHeaderPolicy =
                std::move(newSignHeaderPolicy);

            m_certificateProvider =
                std::move(newCertificateProvider);

            m_camAuthorized = camAuthorized;
            m_denmAuthorized = denmAuthorized;
            m_vamAuthorized = vamAuthorized;
            m_sremAuthorized = sremAuthorized;
            m_ssemAuthorized = ssemAuthorized;

            return true;
        }
        catch (...)
        {
            return false;
        }
    }


    vanetza::security::SignConfirm
    DenmV3SignService::sign(
        vanetza::security::SignRequest&& request)
    {
        if (request.its_aid != kCamItsAid &&
            request.its_aid != kDenmItsAid &&
            request.its_aid != kVamItsAid &&
            request.its_aid != kSremItsAid &&
            request.its_aid != kSsemItsAid)
        {
            return vanetza::security::SignConfirm::failure(
                vanetza::security::SignConfirmError::No_Certificate);
        }

        const bool authorized =
            request.its_aid == kCamItsAid
                ? m_camAuthorized
                : request.its_aid == kDenmItsAid
                    ? m_denmAuthorized
                    : request.its_aid == kVamItsAid
                        ? m_vamAuthorized
                        : request.its_aid == kSremItsAid
                            ? m_sremAuthorized
                            : m_ssemAuthorized;

        if (!authorized || !m_denmSigner)
        {
            return vanetza::security::SignConfirm::failure(
                vanetza::security::SignConfirmError::No_Certificate);
        }

        const std::string application =
            request.its_aid == kCamItsAid
                ? "CAM"
                : request.its_aid == kDenmItsAid
                    ? "DENM"
                    : request.its_aid == kVamItsAid
                        ? "VAM"
                        : request.its_aid == kSremItsAid
                            ? "SREM"
                            : "SSEM";

        auto txContext = TxBridgeContext::Current();

        if (txContext)
        {
            PacketContext logCtx = *txContext;
            logCtx.pipelineStage = PipelineStage::SIGN;
            logCtx.pipelineStep = 3;
            logCtx.pipelineTotal = 8;
            logCtx.pipelineResult = PipelineResult::BEGIN;

            V2XWriteLog(
                logCtx,
                V2XLogLevel::DEBUG,
                "SECURITY",
                "SIGN_BEGIN",
                application + "_V3 signing");
        }

        auto confirm = m_denmSigner->sign(std::move(request));

        if (confirm.secured_message)
        {
            const auto* v3Message =
                boost::get<vanetza::security::v3::SecuredMessage>(
                    &*confirm.secured_message);

            if (v3Message != nullptr)
            {
                const auto signerIdentifier =
                    v3Message->signer_identifier();

                const bool hasCertificate =
                    vanetza::security::v3::contains_certificate(
                        signerIdentifier);

                const auto certificateId =
                    vanetza::security::v3::get_certificate_id(
                        signerIdentifier);

                std::string certificateIdHex;

                if (certificateId)
                {
                    std::ostringstream certificateIdStream;

                    for (const auto byte : *certificateId)
                    {
                        certificateIdStream
                            << std::hex
                            << std::setw(2)
                            << std::setfill('0')
                            << static_cast<unsigned int>(
                                   static_cast<unsigned char>(byte));
                    }

                    certificateIdHex = certificateIdStream.str();
                }

                if (txContext && !certificateIdHex.empty())
                {
                    txContext->signerCertificateIdHex =
                        certificateIdHex;
                }

                NS_LOG_UNCOND(
                    "[" << application << "_V3_SIGNER_TX] "
                    "contains_certificate="
                    << (hasCertificate ? 1 : 0)
                    << " "
                    "certificate_id="
                    << (certificateId ? 1 : 0));

                if (txContext)
                {
                    PacketContext logCtx = *txContext;
                    logCtx.pipelineStage = PipelineStage::SIGN;
                    logCtx.pipelineStep = 3;
                    logCtx.pipelineTotal = 8;
                    logCtx.pipelineResult = PipelineResult::OK;

                    V2XWriteLog(
                        logCtx,
                        V2XLogLevel::DEBUG,
                        "SECURITY",
                        "SIGN_OK",
                        application + "_V3 signed "
                        "protocol_version=" +
                        std::to_string(
                            static_cast<unsigned>(
                                v3Message->protocol_version())) +
                        " aid=" +
                        std::to_string(v3Message->its_aid()) +
                        " signed=" +
                        std::to_string(
                            v3Message->is_signed() ? 1 : 0) +
                        " contains_certificate=" +
                        std::to_string(hasCertificate ? 1 : 0));
                }

                NS_LOG_UNCOND(
                    "[" << application << "_V3_SIGN] "
                    "protocol_version="
                    << static_cast<unsigned>(
                        v3Message->protocol_version())
                    << " aid=" << v3Message->its_aid()
                    << " signed=" << (v3Message->is_signed() ? 1 : 0));
            }
            else
            {
                if (txContext)
                {
                    PacketContext logCtx = *txContext;
                    logCtx.pipelineStage = PipelineStage::SIGN;
                    logCtx.pipelineStep = 3;
                    logCtx.pipelineTotal = 8;
                    logCtx.pipelineResult = PipelineResult::FAIL;

                    V2XWriteLog(
                        logCtx,
                        V2XLogLevel::ERROR,
                        "SECURITY",
                        "SIGN_FAIL",
                        application + "_V3 unexpected_non_v3_secured_message");
                }

                NS_LOG_UNCOND(
                    "[" << application
                    << "_V3_SIGN] ERROR unexpected_non_v3_secured_message");
            }
        }
        else
        {
            if (txContext)
            {
                PacketContext logCtx = *txContext;
                logCtx.pipelineStage = PipelineStage::SIGN;
                logCtx.pipelineStep = 3;
                logCtx.pipelineTotal = 8;
                logCtx.pipelineResult = PipelineResult::FAIL;

                V2XWriteLog(
                    logCtx,
                    V2XLogLevel::ERROR,
                    "SECURITY",
                    "SIGN_FAIL",
                    application + "_V3 sign_failed error=" +
                    std::to_string(
                        static_cast<int>(confirm.error)));
            }

            NS_LOG_UNCOND(
                "[" << application << "_V3_SIGN] ERROR sign_failed error="
                << static_cast<int>(confirm.error));
        }

        return confirm;
    }


} // namespace ns3

