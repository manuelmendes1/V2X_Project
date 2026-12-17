#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/sumo_adapter/sumo_srem_request_parser.h"

namespace ns3
{

struct SumoSremLinkMapping
{
    std::uint8_t inboundLane{0};
    std::optional<std::uint8_t> outboundLane;
};

struct SumoSremTrafficLightProfile
{
    std::uint16_t intersectionId{0};
    std::optional<std::uint16_t> region;
    std::map<std::uint32_t, SumoSremLinkMapping> links;
};

struct SumoSremProfile
{
    std::map<std::string, SumoSremTrafficLightProfile> trafficLights;
    std::set<std::uint16_t> roles;
};

// Emits SREM commands from validated SUMO datagrams. The requestor station
// identity is supplied by the ITS authority; no TraCI identifier is used.
class SumoSremRequestSource
{
public:
    SumoSremRequestSource(
        std::uint32_t stationId,
        SumoSremProfile profile);

    bool AddDatagram(
        const SumoSremRequestDatagram& datagram,
        std::string& reason);

    std::vector<SremRequestCommand> Poll(const SremTimestamp& now);

    std::size_t AcceptedCount() const;
    std::size_t RejectedCount() const;

private:
    struct Pending
    {
        SremTimestamp at;
        SremRequestCommand command;
    };

    std::uint32_t m_stationId;
    SumoSremProfile m_profile;
    std::vector<Pending> m_pending;
    std::optional<std::uint64_t> m_lastAcceptedTimestamp;
    std::size_t m_accepted{0};
    std::size_t m_rejected{0};
};

} // namespace ns3
