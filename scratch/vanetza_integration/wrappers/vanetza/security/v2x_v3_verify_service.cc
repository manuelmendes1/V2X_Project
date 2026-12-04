#include "v2x_v3_verify_service.h"

#include <cstdint>
#include <memory>

#include <ns3/log.h>

#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/position_provider.hpp>
#include <vanetza/common/runtime.hpp>
#include <vanetza/security/certificate_validity.hpp>
#include <vanetza/security/verify_service.hpp>

#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_security_version.h"
#include "vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.h"

namespace ns3
{

namespace
{

vanetza::security::VerifyConfirm
MakeVerificationFailure(
    vanetza::ItsAid aid,
    vanetza::security::VerificationReport report)
{
    return {
        report,
        aid,
        {},
        vanetza::security::CertificateValidity::valid(),
        {}
    };
}

vanetza::security::VerifyConfirm
MakeConfigurationFailure(vanetza::ItsAid aid)
{
    return MakeVerificationFailure(
        aid,
        vanetza::security::VerificationReport::Configuration_Problem);
}

void
RecordVerificationFailure(
    vanetza::ItsAid aid,
    vanetza::security::VerificationReport report)
{
    PacketContext* context = RxBridgeContext::Current();

    if (context == nullptr)
    {
        NS_LOG_UNCOND(
            "[V2X_V3_VERIFY] verification failure: "
            "report=" << static_cast<std::uint32_t>(report)
            << " aid=" << aid);
        return;
    }

    context->verificationPerformed = true;
    context->verificationSucceeded = false;
    context->verificationReport = static_cast<std::uint32_t>(report);
    context->verifiedItsAid = static_cast<std::uint32_t>(aid);
}

void
RecordConfigurationFailure(vanetza::ItsAid aid)
{
    RecordVerificationFailure(
        aid,
        vanetza::security::VerificationReport::Configuration_Problem);
}

} // namespace

V2xV3VerifyService::V2xV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& vehiclePkiRunDirectory,
    const std::string& spatemPkiDirectory,
    const std::string& cpmPkiDirectory,
    const std::string& vehicleRevocationDirectory,
    const std::string& spatemRevocationDirectory,
    const std::string& cpmRevocationDirectory)
    : m_vehicleRevocationDirectory(vehicleRevocationDirectory),
      m_spatemRevocationDirectory(spatemRevocationDirectory),
      m_cpmRevocationDirectory(cpmRevocationDirectory)
{
    // Empty means this profile is unavailable. A non-empty invalid path
    // throws and aborts initialization; no downgrade is permitted.
    if (!vehiclePkiRunDirectory.empty())
    {
        m_vehicleVerifier =
            std::make_unique<DenmV3VerifyService>(
                runtime,
                position,
                vehiclePkiRunDirectory,
                vehicleRevocationDirectory);
    }

    if (!spatemPkiDirectory.empty())
    {
        m_spatemVerifier =
            std::make_unique<SpatemV3VerifyService>(
                runtime,
                position,
                spatemPkiDirectory,
                spatemRevocationDirectory);
    }

    if (!cpmPkiDirectory.empty())
    {
        m_cpmVerifier =
            std::make_unique<CpmV3VerifyService>(
                runtime,
                position,
                cpmPkiDirectory,
                cpmRevocationDirectory);
    }
}

V2xV3VerifyService::~V2xV3VerifyService() = default;

vanetza::security::VerifyConfirm
V2xV3VerifyService::verify(
    const vanetza::security::VerifyRequest& request)
{
    const auto versionGate =
        EvaluateV2xV3SecurityVersionGate(request.secured_message);

    const auto aid =
        vanetza::security::get_its_aid(request.secured_message);

    // Every configured V2X profile requires an ETSI ITS Security V3 envelope.
    // Reject V2 before AID classification or profile-specific verification.
    if (versionGate != V2xV3SecurityVersionGateResult::AcceptV3)
    {
        const auto report =
            vanetza::security::VerificationReport::Incompatible_Protocol;

        RecordVerificationFailure(aid, report);

        NS_LOG_UNCOND(
            "[V2X_V3_VERIFY] rejected"
            << " aid=" << aid
            << " reason=legacy_v2_envelope"
            << " report=" << static_cast<std::uint32_t>(report));

        return MakeVerificationFailure(aid, report);
    }

    switch (ClassifyV2xV3SecurityProfile(aid))
    {
    case V2xV3SecurityProfile::VehicleCamDenm:
        if (m_vehicleVerifier)
        {
            return m_vehicleVerifier->verify(request);
        }
        break;

    case V2xV3SecurityProfile::VamVru:
        // VAM (ITS-AID 638) uses the vehicle trust domain until a
        // dedicated VRU/VAM PKI profile is provisioned. The certificate
        // must still carry an explicit AID 638 application permission;
        // routing to the vehicle verifier does not bypass that check.
        if (m_vehicleVerifier)
        {
            return m_vehicleVerifier->verify(request);
        }
        break;

    case V2xV3SecurityProfile::SpatemRsu:
        if (m_spatemVerifier)
        {
            return m_spatemVerifier->verify(request);
        }
        break;

    case V2xV3SecurityProfile::CpmRsu:
        if (m_cpmVerifier)
        {
            return m_cpmVerifier->verify(request);
        }
        break;

    case V2xV3SecurityProfile::Unsupported:
        break;
    }

    // Never route an unknown or unconfigured AID through another profile.
    // This prevents the legacy DENM dummy verifier from accepting it.
    RecordConfigurationFailure(aid);

    NS_LOG_UNCOND(
        "[V2X_V3_VERIFY] rejected"
        << " aid=" << aid
        << " reason=unsupported_or_unconfigured_profile");

    return MakeConfigurationFailure(aid);
}

} // namespace ns3
