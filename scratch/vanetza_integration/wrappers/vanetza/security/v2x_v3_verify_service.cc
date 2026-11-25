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
#include "vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.h"

namespace ns3
{

namespace
{

vanetza::security::VerifyConfirm
MakeConfigurationFailure(vanetza::ItsAid aid)
{
    return {
        vanetza::security::VerificationReport::Configuration_Problem,
        aid,
        {},
        vanetza::security::CertificateValidity::valid(),
        {}
    };
}

void
RecordConfigurationFailure(vanetza::ItsAid aid)
{
    PacketContext* context = RxBridgeContext::Current();

    if (context == nullptr)
    {
        NS_LOG_UNCOND(
            "[V2X_V3_VERIFY] configuration failure: "
            "RxBridgeContext is null; aid=" << aid);
        return;
    }

    context->verificationPerformed = true;
    context->verificationSucceeded = false;
    context->verificationReport = static_cast<std::uint32_t>(
        vanetza::security::VerificationReport::Configuration_Problem);
    context->verifiedItsAid = static_cast<std::uint32_t>(aid);
}

} // namespace

V2xV3VerifyService::V2xV3VerifyService(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    const std::string& vehiclePkiRunDirectory,
    const std::string& spatemPkiDirectory,
    const std::string& cpmPkiDirectory)
{
    // Empty means this profile is unavailable. A non-empty invalid path
    // throws and aborts initialization; no downgrade is permitted.
    if (!vehiclePkiRunDirectory.empty())
    {
        m_vehicleVerifier =
            std::make_unique<DenmV3VerifyService>(
                runtime,
                position,
                vehiclePkiRunDirectory);
    }

    if (!spatemPkiDirectory.empty())
    {
        m_spatemVerifier =
            std::make_unique<SpatemV3VerifyService>(
                runtime,
                position,
                spatemPkiDirectory);
    }

    if (!cpmPkiDirectory.empty())
    {
        m_cpmVerifier =
            std::make_unique<CpmV3VerifyService>(
                runtime,
                position,
                cpmPkiDirectory);
    }
}

V2xV3VerifyService::~V2xV3VerifyService() = default;

vanetza::security::VerifyConfirm
V2xV3VerifyService::verify(
    const vanetza::security::VerifyRequest& request)
{
    const auto aid =
        vanetza::security::get_its_aid(request.secured_message);

    switch (ClassifyV2xV3SecurityProfile(aid))
    {
    case V2xV3SecurityProfile::VehicleCamDenm:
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
