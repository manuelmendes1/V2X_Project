#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ns3
{

struct SsemSumoServiceWindow
{
    std::uint64_t startMs{0};
    std::uint64_t endMs{0};

    bool Contains(std::uint64_t timeMs) const noexcept
    {
        return timeMs >= startMs && timeMs <= endMs;
    }
};

struct SsemSumoLinkProfile
{
    std::uint8_t linkIndex{0};
    std::uint8_t inboundLane{0};
    std::optional<std::uint8_t> outboundLane;
};

struct SsemSumoLaneProfile
{
    std::uint8_t lane{0};
    std::uint8_t signalGroup{0};
    std::string movement;
};

struct SsemSumoTrafficLightProfile
{
    std::string tlsId;
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::optional<std::uint8_t> revision;
    std::map<std::uint8_t, SsemSumoLinkProfile> links;
    std::map<std::uint8_t, SsemSumoLaneProfile> lanes;
};

// Explicit read-only TLS/lane mapping profile loaded from a versioned JSON
// fixture or validated map. TraCI identifiers are used only as lookup keys
// and are never copied into SSEM fields.
class SsemSumoProfile
{
public:
    static bool LoadFromJson(
        const std::string& json,
        SsemSumoProfile& output,
        std::string& error);

    static bool LoadFromFile(
        const std::string& path,
        SsemSumoProfile& output,
        std::string& error);

    bool HasRole(std::uint16_t role) const noexcept;
    std::uint8_t RolePriorityRank(std::uint16_t role) const noexcept;

    const SsemSumoTrafficLightProfile* FindTrafficLight(
        const std::string& tlsId) const noexcept;

    const SsemSumoLaneProfile* FindLane(
        const SsemSumoTrafficLightProfile& trafficLight,
        std::uint8_t lane) const noexcept;

    const SsemSumoLinkProfile* FindLink(
        const SsemSumoTrafficLightProfile& trafficLight,
        std::uint8_t linkIndex) const noexcept;

    std::string profileKind;
    std::vector<std::uint16_t> roles;
    SsemSumoServiceWindow serviceWindow;
    std::map<std::string, SsemSumoTrafficLightProfile> trafficLights;
};

} // namespace ns3
