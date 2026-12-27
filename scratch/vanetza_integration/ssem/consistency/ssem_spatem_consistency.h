#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/spatem/types/spatem_message.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

struct SsemCorrelationResult
{
    bool matched{false};
    bool terminal{false};
    std::string reason;
};

struct SsemConsistencyReport
{
    bool intersectionKnown{false};
    bool timingFresh{false};
    bool laneMappingKnown{false};
    bool mapRevisionConsistent{false};
    std::vector<std::string> warnings;
};

// Explicit topology profile, either a validated MAPEM profile or a declared
// synthetic fixture. A lane pair resolves to a movement/signal group only
// through this mapping; a lane identifier is never treated as a signal group.
struct SsemMovementMap
{
    std::uint8_t inboundLane{0};
    std::optional<std::uint8_t> outboundLane;
    std::uint8_t signalGroup{0};
};

struct SsemMapProfile
{
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::optional<std::uint8_t> revision;
    std::vector<SsemMovementMap> movements;
};

class SsemCorrelation
{
public:
    // Correlates one SSEM package with an SREM request package by the exact
    // key (region, intersection, requester station, request ID and request
    // sequence) and then verifies role, lanes and duration coherence.
    static SsemCorrelationResult Evaluate(
        const SremMessage& request,
        const SremRequestPackage& requestPackage,
        const SsemMessage& response);

    // Applies an SREM cancellation to an SSEM response candidate. Matching
    // packages are removed, empty intersections are omitted and an empty
    // SSEM is reported as suppressed. No synthetic cancelled status exists;
    // remaining packages keep their original SSEM response status.
    static bool ApplyCancellation(
        const SremMessage& cancellation,
        const SremRequestPackage& cancellationPackage,
        SsemMessage& response,
        bool& suppressed);
};

class SsemSpatemConsistency
{
public:
    // Diagnoses SREM/SSEM/SPATEM/map intersection identity, SSEM and SPATEM
    // freshness, map revision and lane -> signal group mapping. A granted
    // SSEM status is never interpreted as a green signal.
    static SsemConsistencyReport Evaluate(
        const SremMessage& request,
        const SremRequestPackage& requestPackage,
        const SsemMessage& response,
        const ::SpatemMessage& spatem,
        const SsemMapProfile& map,
        std::int64_t receptionTimestampItsMs);
};

} // namespace ns3
