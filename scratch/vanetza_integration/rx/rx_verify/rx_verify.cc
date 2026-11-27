#include "rx_verify.h"

#include "vanetza_integration/security/cam_security.h"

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

    return true;
}
