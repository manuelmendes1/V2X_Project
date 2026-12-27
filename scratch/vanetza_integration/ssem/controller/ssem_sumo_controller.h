#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"
#include "vanetza_integration/ssem/controller/ssem_decision_policy.h"
#include "vanetza_integration/ssem/source/ssem_sumo_profile.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace ns3
{

struct SsemSumoLinkResolution
{
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::optional<std::uint8_t> revision;
    std::uint8_t linkIndex{0};
    std::uint8_t inboundLane{0};
    std::optional<std::uint8_t> outboundLane;
    // The current SUMO→SPATEM adapter defines signalGroup = linkIndex.
    std::uint8_t inboundSignalGroup{0};
};

// Read-only policy adapter over neutral TLS/SPATEM snapshots. The explicit
// profile maps SUMO TLS/link/lane identifiers to neutral ITS intersection
// and movement values. In this repository's SPATEM adapter the SUMO
// linkIndex is the signalGroup; lane identifiers are never signal groups.
// SUMO identifiers remain internal lookup keys;
// they are never copied into an SSEM message. No traffic-light control or
// state-changing API is used.
class SsemSumoController final : public ISsemDecisionPolicy
{
public:
    explicit SsemSumoController(SsemSumoProfile profile);

    const SsemSumoProfile& Profile() const noexcept;

    bool ResolveLink(
        const std::string& tlsId,
        std::uint8_t linkIndex,
        SsemSumoLinkResolution& output,
        std::string& error) const;

    bool BuildMapProfile(
        const std::string& tlsId,
        SsemMapProfile& output,
        std::string& error) const;

    SsemConsistencyReport EvaluateConsistency(
        const SremMessage& request,
        const SremRequestPackage& requestPackage,
        const SsemMessage& response,
        const ::SpatemMessage& spatem,
        const std::string& tlsId,
        std::int64_t receptionTimestampItsMs) const;

    // Observation clock used for snapshot freshness and service-window
    // checks. Without an explicit clock the policy fails closed.
    void SetObservationClock(
        std::int64_t receptionTimestampItsMs,
        std::uint64_t simulationTimeMs);

    void ClearObservationClock();

    SsemPolicyDecision Decide(
        const SsemTrafficSnapshot& snapshot,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy& timing) override;

private:
    struct DecisionContext
    {
        const SsemSumoTrafficLightProfile* trafficLight{nullptr};
        const SsemSumoLinkProfile* link{nullptr};
        std::uint8_t inboundSignalGroup{0};
        std::string reason;
    };

    bool FindTrafficLightByIntersection(
        const SsemIntersectionReference& intersection,
        const SsemSumoTrafficLightProfile*& output,
        std::string& error) const;

    bool ResolveRequest(
        const SsemRequestRecord& record,
        DecisionContext& output) const;

    bool SnapshotFresh(
        const SsemTrafficSnapshot& snapshot,
        const SsemTimingPolicy& timing,
        std::string& error) const;

    bool MovementPermits(
        const SsemTrafficSnapshot& snapshot,
        std::uint8_t signalGroup,
        std::string& error) const;

    std::optional<std::uint16_t> GrantedDuration(
        const SsemRequestRecord& record,
        const SsemTimingPolicy& timing) const;

    SsemSumoProfile m_profile;
    bool m_hasObservationClock{false};
    std::int64_t m_receptionTimestampItsMs{0};
    std::uint64_t m_simulationTimeMs{0};
};

} // namespace ns3
