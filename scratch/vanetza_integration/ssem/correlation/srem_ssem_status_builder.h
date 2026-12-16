#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

struct SremSsemStatusRequest
{
    std::uint32_t responderStationId{0};
    std::uint16_t statusSequence{0};
    SsemResponseStatus status{SsemResponseStatus::Processing};
    std::optional<SsemUtcTime> timestamp;
    std::optional<std::uint16_t> durationMs;
};

// Builds the SSEM status that answers a validated SREM request. The
// correlation key is copied from the request; the builder never invents
// identities, intersections or lanes.
class SremSsemStatusBuilder
{
public:
    static bool Build(
        const SremMessage& request,
        const SremSsemStatusRequest& spec,
        SsemMessage& output,
        std::string& error);

    // Convenience for the MVP responder: a granted status reusing the
    // responder identity and sequence supplied by the caller.
    static bool BuildGranted(
        const SremMessage& request,
        std::uint32_t responderStationId,
        std::uint16_t statusSequence,
        SsemMessage& output,
        std::string& error);
};

} // namespace ns3
