#include "vanetza_integration/rx/rx_context/geonet_rx_permissions.h"
#include "vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.h"
#include "vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace
{

int failures = 0;

void Check(bool condition, const std::string& label)
{
    std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';
    if (!condition)
    {
        ++failures;
    }
}

struct Scenario
{
    std::string name;
    std::optional<std::vector<uint8_t>> indicationPermissions;
    bool expectedPresent;
    std::vector<uint8_t> expectedBytes;
};

void CheckMetadata(
    const std::string& stage,
    bool hasPermissions,
    std::size_t permissionsSize,
    const std::vector<uint8_t>& receivedPermissions,
    bool expectedPresent,
    const std::vector<uint8_t>& expectedBytes)
{
    const bool valid =
        hasPermissions == expectedPresent &&
        permissionsSize == expectedBytes.size() &&
        receivedPermissions == expectedBytes &&
        permissionsSize == receivedPermissions.size();

    Check(valid, stage);
}

} // namespace

int main()
{
    // Reuse the same neutral objects across indications. This also proves
    // that an absent optional clears metadata left by a previous packet.
    const std::vector<Scenario> scenarios{
        {
            "PRESENT_BYTES",
            std::optional<std::vector<uint8_t>>{
                std::vector<uint8_t>{0x01, 0x80, 0x7f}},
            true,
            {0x01, 0x80, 0x7f}
        },
        {
            "PRESENT_EMPTY",
            std::optional<std::vector<uint8_t>>{std::vector<uint8_t>{}},
            true,
            {}
        },
        {
            "ABSENT",
            std::nullopt,
            false,
            {}
        }
    };

    ns3::VanetzaBtpAdapter::RxData btp;
    ns3::VanetzaGeoNetAdapter::BtpRxData geonet;
    ns3::PacketContext context;

    for (const auto& scenario : scenarios)
    {
        ns3::detail::CaptureRawGeoNetPermissions(
            scenario.indicationPermissions,
            btp);

        ns3::detail::CopyRawGeoNetPermissions(btp, geonet);
        ns3::detail::CopyRawGeoNetPermissions(geonet, context.geonet);

        CheckMetadata(
            scenario.name + "_BTP",
            btp.hasPermissions,
            btp.permissionsSize,
            btp.receivedPermissions,
            scenario.expectedPresent,
            scenario.expectedBytes);

        CheckMetadata(
            scenario.name + "_GEONET",
            geonet.hasPermissions,
            geonet.permissionsSize,
            geonet.receivedPermissions,
            scenario.expectedPresent,
            scenario.expectedBytes);

        CheckMetadata(
            scenario.name + "_PACKET_CONTEXT",
            context.geonet.hasPermissions,
            context.geonet.permissionsSize,
            context.geonet.receivedPermissions,
            scenario.expectedPresent,
            scenario.expectedBytes);
    }

    if (failures != 0)
    {
        std::cerr << "VAM_RX_PERMISSIONS_FAILURES=" << failures << '\n';
        return 1;
    }

    std::cout << "VAM_RX_PERMISSIONS_INTEGRATION=PASS\n";
    return 0;
}

