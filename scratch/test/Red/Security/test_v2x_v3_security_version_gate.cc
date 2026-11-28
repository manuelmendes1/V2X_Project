#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_security_version.h"

#include <cstdint>
#include <iostream>
#include <utility>

#include <vanetza/security/v2/int_x.hpp>
#include <vanetza/security/verify_service.hpp>

namespace
{

bool
CheckSameAid(vanetza::ItsAid aid)
{
    using namespace vanetza::security;

    // V2: ITS-AID is carried by the Its_Aid header field.
    v2::SecuredMessage legacy;
    legacy.header_fields.emplace_back(
        v2::IntX{static_cast<std::uintmax_t>(aid)});

    SecuredMessage legacyEnvelope{std::move(legacy)};
    SecuredMessageView legacyView{legacyEnvelope};
    VerifyRequest legacyRequest{legacyView};

    // V3: create a valid signed-data ASN.1 alternative, then move it.
    auto modern = v3::SecuredMessage::with_signed_data();
    modern.set_its_aid(aid);

    SecuredMessage modernEnvelope{std::move(modern)};
    SecuredMessageView modernView{modernEnvelope};
    VerifyRequest modernRequest{modernView};

    const auto legacyVersion =
        ns3::GetV2xV3SecuredMessageVersion(
            legacyRequest.secured_message);

    const auto modernVersion =
        ns3::GetV2xV3SecuredMessageVersion(
            modernRequest.secured_message);

    const auto legacyGate =
        ns3::EvaluateV2xV3SecurityVersionGate(
            legacyRequest.secured_message);

    const auto modernGate =
        ns3::EvaluateV2xV3SecurityVersionGate(
            modernRequest.secured_message);

    const auto legacyAid = get_its_aid(legacyRequest.secured_message);
    const auto modernAid = get_its_aid(modernRequest.secured_message);

    const bool legacyRejected =
        legacyGate == ns3::V2xV3SecurityVersionGateResult::RejectV2;

    const bool modernPassesVersionGate =
        modernGate == ns3::V2xV3SecurityVersionGateResult::AcceptV3;

    std::cout
        << "AID=" << aid
        << " V2_VERSION=" << static_cast<unsigned>(legacyVersion)
        << " V2_DECODED_AID=" << legacyAid
        << " V2_GATE=" << (legacyRejected ? "REJECT" : "ACCEPT")
        << " V3_VERSION=" << static_cast<unsigned>(modernVersion)
        << " V3_DECODED_AID=" << modernAid
        << " V3_GATE="
        << (modernPassesVersionGate ? "PASS" : "REJECT")
        << '\n';

    return legacyVersion == ns3::V2xV3SecuredMessageVersion::V2 &&
           modernVersion == ns3::V2xV3SecuredMessageVersion::V3 &&
           legacyAid == aid &&
           modernAid == aid &&
           legacyRejected &&
           modernPassesVersionGate;
}

} // namespace

int
main()
{
    const vanetza::ItsAid supportedAids[] = {36, 37, 137, 639};

    bool success = true;

    for (const auto aid : supportedAids)
    {
        if (!CheckSameAid(aid))
        {
            success = false;
        }
    }

    if (!success)
    {
        std::cerr << "V2X_V3_SECURITY_VERSION_GATE=FAIL\n";
        return 1;
    }

    std::cout << "V2X_V3_SECURITY_VERSION_GATE=PASS\n";
    return 0;
}
