#include "rx_verify.h"

#include "vanetza_integration/security/cam_security.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"

bool RxVerify::Process(ns3::PacketContext& ctx, const std::vector<uint8_t>& payload, const std::vector<uint8_t>& signature, const ns3::VehicleState& sender, const ns3::VehicleState& receiver) {
    if (!ctx.verificationPerformed ||
        !ctx.verificationSucceeded ||
        ctx.verifiedItsAid != 36)
    {
        ctx.MarkFailure();
        ctx.reason = "cam_v3_cryptographic_verification_failed";
        return false;
    }

    const bool verified = CamSecurity::Verify(ctx, payload, signature, sender.security.certificate);

    if (!verified) {
        ctx.MarkFailure();
        ctx.reason = "signature_verification_failed";
        return false;
    }

    std::string identityError;
    if (!V2xV3IdentityRegistry::Instance().Validate(
            ctx, sender.identity.stationId, identityError))
    {
        ctx.MarkDrop();
        ctx.reason = identityError.find("missing") != std::string::npos
            ? "v3_certificate_identity_missing"
            : identityError.find("unregistered") != std::string::npos
                ? "v3_certificate_identity_unregistered"
                : "v3_certificate_identity_mismatch";
        return false;
    }

    return true;
}
