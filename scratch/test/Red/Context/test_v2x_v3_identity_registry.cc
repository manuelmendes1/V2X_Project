#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/packet/packet_context.h"

#include <iostream>
#include <optional>
#include <string>

int main()
{
    auto& registry = ns3::V2xV3IdentityRegistry::Instance();
    registry.Clear();

    vanetza::security::HashedId8 first{};
    first.fill(0x11);
    vanetza::security::HashedId8 second{};
    second.fill(0x22);

    std::string error;
    bool ok = registry.Register(first, 1001, error);
    ok &= registry.Register(first, 1001, error);
    ok &= registry.Register(second, 1001, error);
    ok &= !registry.Register(first, 1002, error);
    ok &= !registry.Register(second, 0, error);
    ok &= registry.FindStationId(first) == std::optional<std::uint32_t>{1001};
    ok &= registry.FindStationId(second) == std::optional<std::uint32_t>{1001};

    ns3::PacketContext context{};
    context.verifiedCertificateIdHex = "1111111111111111";
    ok &= registry.Validate(context, 1001, error);
    ok &= !registry.Validate(context, 1002, error);
    ok &= error.find("mismatch") != std::string::npos;

    context.verifiedCertificateIdHex.clear();
    ok &= !registry.Validate(context, 1001, error);
    ok &= error.find("missing") != std::string::npos;

    context.verifiedCertificateIdHex = "3333333333333333";
    ok &= !registry.Validate(context, 1001, error);
    ok &= error.find("unregistered") != std::string::npos;

    context.verifiedCertificateIdHex = "ABC";
    ok &= !registry.Validate(context, 1001, error);

    registry.Clear();
    ok &= !registry.FindStationId(first).has_value();
    ok &= !registry.FindStationId(second).has_value();

    std::cout << (ok ? "V2X_V3_IDENTITY_REGISTRY=PASS\n"
                      : "V2X_V3_IDENTITY_REGISTRY=FAIL\n");
    return ok ? 0 : 1;
}
