#include "vanetza_integration/ssem/controller/ssem_sumo_controller.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "vanetza_integration/context/its_time/its_time_converter.h"

namespace ns3
{
namespace
{

bool
RecordLess(
    const SsemRequestRecord& left,
    const SsemRequestRecord& right)
{
    const auto& leftKey = left.command.key;
    const auto& rightKey = right.command.key;
    if (leftKey.region.has_value() != rightKey.region.has_value())
    {
        return !leftKey.region.has_value();
    }
    if (leftKey.region && *leftKey.region != *rightKey.region)
    {
        return *leftKey.region < *rightKey.region;
    }
    if (leftKey.intersectionId != rightKey.intersectionId)
    {
        return leftKey.intersectionId < rightKey.intersectionId;
    }
    if (leftKey.requestId != rightKey.requestId)
    {
        return leftKey.requestId < rightKey.requestId;
    }
    return leftKey.requesterStationId < rightKey.requesterStationId;
}

bool
IsPermittingMovementState(std::uint16_t state) noexcept
{
    // Neutral SpatemMovementPhaseState values: permissive (5) or protected
    // movement allowed (6).
    return state == 5U || state == 6U;
}

} // namespace

SsemSumoController::SsemSumoController(SsemSumoProfile profile)
    : m_profile(std::move(profile))
{
}

const SsemSumoProfile&
SsemSumoController::Profile() const noexcept
{
    return m_profile;
}

void
SsemSumoController::SetObservationClock(
    std::int64_t receptionTimestampItsMs,
    std::uint64_t simulationTimeMs)
{
    m_hasObservationClock = true;
    m_receptionTimestampItsMs = receptionTimestampItsMs;
    m_simulationTimeMs = simulationTimeMs;
}

void
SsemSumoController::ClearObservationClock()
{
    m_hasObservationClock = false;
    m_receptionTimestampItsMs = 0;
    m_simulationTimeMs = 0;
}

bool
SsemSumoController::ResolveLink(
    const std::string& tlsId,
    std::uint8_t linkIndex,
    SsemSumoLinkResolution& output,
    std::string& error) const
{
    output = SsemSumoLinkResolution{};
    error.clear();

    const auto* trafficLight = m_profile.FindTrafficLight(tlsId);
    if (trafficLight == nullptr)
    {
        error = "sumo_tls_unknown";
        return false;
    }

    const auto* link = m_profile.FindLink(*trafficLight, linkIndex);
    if (link == nullptr)
    {
        error = "sumo_link_unmapped";
        return false;
    }

    const auto* inbound =
        m_profile.FindLane(*trafficLight, link->inboundLane);
    if (inbound == nullptr)
    {
        error = "sumo_lane_unmapped";
        return false;
    }
    if (inbound->lane == inbound->signalGroup)
    {
        error = "lane_id_equals_signal_group";
        return false;
    }

    std::optional<std::uint8_t> outboundSignalGroup;
    if (link->outboundLane.has_value())
    {
        const auto* outbound =
            m_profile.FindLane(*trafficLight, *link->outboundLane);
        if (outbound == nullptr)
        {
            error = "sumo_lane_unmapped";
            return false;
        }
        if (outbound->lane == outbound->signalGroup)
        {
            error = "lane_id_equals_signal_group";
            return false;
        }
        outboundSignalGroup = outbound->signalGroup;
    }

    output.region = trafficLight->region;
    output.intersectionId = trafficLight->intersectionId;
    output.revision = trafficLight->revision;
    output.linkIndex = link->linkIndex;
    output.inboundLane = link->inboundLane;
    output.outboundLane = link->outboundLane;
    output.inboundSignalGroup = inbound->signalGroup;
    output.outboundSignalGroup = outboundSignalGroup;
    return true;
}

bool
SsemSumoController::BuildMapProfile(
    const std::string& tlsId,
    SsemMapProfile& output,
    std::string& error) const
{
    output = SsemMapProfile{};
    error.clear();

    const auto* trafficLight = m_profile.FindTrafficLight(tlsId);
    if (trafficLight == nullptr)
    {
        error = "sumo_tls_unknown";
        return false;
    }

    for (const auto& [linkIndex, link] : trafficLight->links)
    {
        (void)linkIndex;
        if (m_profile.FindLane(*trafficLight, link.inboundLane) == nullptr)
        {
            error = "sumo_lane_unmapped";
            return false;
        }
        if (link.outboundLane.has_value() &&
            m_profile.FindLane(*trafficLight, *link.outboundLane) == nullptr)
        {
            error = "sumo_lane_unmapped";
            return false;
        }
    }

    output.region = trafficLight->region;
    output.intersectionId = trafficLight->intersectionId;
    output.revision = trafficLight->revision;
    for (const auto& [laneId, lane] : trafficLight->lanes)
    {
        if (laneId == lane.signalGroup)
        {
            error = "lane_id_equals_signal_group";
            return false;
        }
        output.laneToSignalGroup.emplace(laneId, lane.signalGroup);
    }
    return true;
}

SsemConsistencyReport
SsemSumoController::EvaluateConsistency(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    const SsemMessage& response,
    const ::SpatemMessage& spatem,
    const std::string& tlsId,
    std::int64_t receptionTimestampItsMs) const
{
    SsemMapProfile map;
    std::string error;
    if (!BuildMapProfile(tlsId, map, error))
    {
        SsemConsistencyReport report{};
        report.warnings.push_back(error);
        return report;
    }

    return SsemSpatemConsistency::Evaluate(
        request,
        requestPackage,
        response,
        spatem,
        map,
        receptionTimestampItsMs);
}

bool
SsemSumoController::FindTrafficLightByIntersection(
    const SsemIntersectionReference& intersection,
    const SsemSumoTrafficLightProfile*& output,
    std::string& error) const
{
    output = nullptr;
    error.clear();

    const SsemSumoTrafficLightProfile* match = nullptr;
    for (const auto& [tlsId, trafficLight] : m_profile.trafficLights)
    {
        (void)tlsId;
        if (trafficLight.intersectionId == intersection.id &&
            trafficLight.region == intersection.region)
        {
            if (match != nullptr)
            {
                error = "sumo_intersection_ambiguous";
                return false;
            }
            match = &trafficLight;
        }
    }

    if (match == nullptr)
    {
        error = "sumo_intersection_unknown";
        return false;
    }

    output = match;
    return true;
}

bool
SsemSumoController::ResolveRequest(
    const SsemRequestRecord& record,
    DecisionContext& output) const
{
    output = DecisionContext{};
    const auto& command = record.command;

    if (!m_profile.HasRole(command.role))
    {
        output.reason = "sumo_role_not_allowed";
        return false;
    }

    if (!FindTrafficLightByIntersection(
            SsemIntersectionReference{
                command.key.region,
                command.key.intersectionId},
            output.trafficLight,
            output.reason))
    {
        return false;
    }

    const auto* inbound = m_profile.FindLane(
        *output.trafficLight,
        command.inbound.lane);
    if (inbound == nullptr)
    {
        output.reason = "sumo_lane_unmapped";
        return false;
    }
    if (inbound->lane == inbound->signalGroup)
    {
        output.reason = "lane_id_equals_signal_group";
        return false;
    }

    for (const auto& [linkIndex, link] : output.trafficLight->links)
    {
        (void)linkIndex;
        if (link.inboundLane != command.inbound.lane)
        {
            continue;
        }

        if (command.outbound.has_value())
        {
            if (!link.outboundLane.has_value() ||
                *link.outboundLane != command.outbound->lane)
            {
                continue;
            }
        }

        output.link = &link;
        break;
    }

    if (output.link == nullptr)
    {
        output.reason = command.outbound.has_value()
            ? "sumo_outbound_lane_unmapped"
            : "sumo_lane_unmapped";
        return false;
    }

    output.inboundSignalGroup = inbound->signalGroup;

    if (command.outbound.has_value())
    {
        const auto* outbound = m_profile.FindLane(
            *output.trafficLight,
            command.outbound->lane);
        if (outbound == nullptr)
        {
            output.reason = "sumo_lane_unmapped";
            return false;
        }
        if (outbound->lane == outbound->signalGroup)
        {
            output.reason = "lane_id_equals_signal_group";
            return false;
        }
        output.outboundSignalGroup = outbound->signalGroup;
    }

    return true;
}

bool
SsemSumoController::SnapshotFresh(
    const SsemTrafficSnapshot& snapshot,
    const SsemTimingPolicy& timing,
    std::string& error) const
{
    error.clear();

    if (!m_hasObservationClock)
    {
        error = "sumo_snapshot_clock_missing";
        return false;
    }

    if (!m_profile.serviceWindow.Contains(m_simulationTimeMs))
    {
        error = "sumo_outside_service_window";
        return false;
    }

    if (!IsValidSsemUtc(snapshot.observedAt))
    {
        error = "sumo_snapshot_timestamp_invalid";
        return false;
    }

    const ItsFreshnessPolicy freshnessPolicy{
        timing.maximumAgeMs,
        timing.maximumFutureSkewMs};
    if (!freshnessPolicy.Valid())
    {
        error = "sumo_timing_policy_invalid";
        return false;
    }

    const ItsUtcTimeReference timestamp{
        snapshot.observedAt.minuteOfYear,
        snapshot.observedAt.dSecond,
        0};

    std::string freshnessError;
    if (!ItsTimeConverter::ValidateUtcFreshness(
            timestamp,
            m_receptionTimestampItsMs,
            freshnessPolicy,
            freshnessError))
    {
        if (freshnessError.find("stale") != std::string::npos)
        {
            error = "sumo_snapshot_stale";
        }
        else if (freshnessError.find("future") != std::string::npos)
        {
            error = "sumo_snapshot_future";
        }
        else
        {
            error = "sumo_snapshot_timing_invalid";
        }
        return false;
    }

    return true;
}

bool
SsemSumoController::MovementPermits(
    const SsemTrafficSnapshot& snapshot,
    std::uint8_t signalGroup,
    std::string& error) const
{
    error.clear();
    const SsemMovementSnapshot* match = nullptr;
    for (const auto& movement : snapshot.movements)
    {
        if (movement.signalGroup != signalGroup)
        {
            continue;
        }
        if (match != nullptr)
        {
            error = "sumo_movement_ambiguous";
            return false;
        }
        match = &movement;
    }

    if (match == nullptr)
    {
        error = "sumo_movement_missing";
        return false;
    }

    if (!IsPermittingMovementState(match->movementState))
    {
        error = "sumo_signal_not_permitting";
        return false;
    }

    return true;
}

std::optional<std::uint16_t>
SsemSumoController::GrantedDuration(
    const SsemRequestRecord& record,
    const SsemTimingPolicy& timing) const
{
    std::uint32_t duration = std::numeric_limits<std::uint32_t>::max();
    bool configured = false;

    if (record.command.requestedDurationMs.has_value())
    {
        duration = std::min<std::uint32_t>(
            duration,
            *record.command.requestedDurationMs);
        configured = true;
    }

    if (timing.grantDuration.count() > 0)
    {
        const auto configuredGrant =
            static_cast<std::uint64_t>(timing.grantDuration.count());
        duration = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(duration, configuredGrant));
        configured = true;
    }

    if (!configured || duration == 0)
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(
        std::min<std::uint32_t>(duration, 65535U));
}

SsemPolicyDecision
SsemSumoController::Decide(
    const SsemTrafficSnapshot& snapshot,
    const std::vector<SsemRequestRecord>& requests,
    const SsemTimingPolicy& timing)
{
    SsemPolicyDecision decision;
    decision.reason = "sumo_policy_ok";

    std::vector<const SsemRequestRecord*> ordered;
    ordered.reserve(requests.size());
    for (const auto& record : requests)
    {
        ordered.push_back(&record);
    }
    std::sort(
        ordered.begin(),
        ordered.end(),
        [](const SsemRequestRecord* left, const SsemRequestRecord* right) {
            return RecordLess(*left, *right);
        });

    for (const auto* record : ordered)
    {
        SsemResponseDecision response;
        response.key = record->command.key;
        response.priorityRank =
            m_profile.RolePriorityRank(record->command.role);
        response.status = SsemResponseStatus::Processing;

        std::string reason;
        DecisionContext context;
        if (!ResolveRequest(*record, context))
        {
            reason = context.reason;
            if (context.reason == "sumo_role_not_allowed")
            {
                response.status = SsemResponseStatus::Rejected;
            }
        }
        else
        {
            const auto intersectionMismatch =
                snapshot.intersection.id !=
                    context.trafficLight->intersectionId ||
                snapshot.intersection.region !=
                    context.trafficLight->region;
            if (intersectionMismatch)
            {
                reason = "sumo_intersection_mismatch";
            }
            else if (!context.trafficLight->revision.has_value() ||
                     !snapshot.mapRevision.has_value())
            {
                reason = "sumo_map_revision_missing";
            }
            else if (*snapshot.mapRevision !=
                     *context.trafficLight->revision)
            {
                reason = "sumo_map_revision_mismatch";
            }
            else if (!SnapshotFresh(snapshot, timing, reason))
            {
                // reason populated by SnapshotFresh
            }
            else if (!MovementPermits(
                         snapshot,
                         context.inboundSignalGroup,
                         reason))
            {
                // reason populated by MovementPermits
            }
            else if (context.outboundSignalGroup.has_value() &&
                     !MovementPermits(
                         snapshot,
                         *context.outboundSignalGroup,
                         reason))
            {
                // reason populated by MovementPermits
            }
            else
            {
                response.status = SsemResponseStatus::Granted;
                response.durationMs = GrantedDuration(*record, timing);
            }
        }

        if (response.status != SsemResponseStatus::Granted &&
            decision.reason == "sumo_policy_ok")
        {
            decision.reason = reason.empty()
                ? "sumo_decision_blocked"
                : reason;
        }

        decision.responses.push_back(response);
    }

    return decision;
}

} // namespace ns3
