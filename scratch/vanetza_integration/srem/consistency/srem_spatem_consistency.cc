#include "vanetza_integration/srem/consistency/srem_spatem_consistency.h"

#include <algorithm>
#include <string>

#include "vanetza_integration/context/its_time/its_freshness_policy.h"

namespace ns3
{
namespace
{

bool HasMovement(
    const ::SpatemIntersection& intersection,
    std::uint8_t signalGroup)
{
    return std::any_of(
        intersection.movements.begin(),
        intersection.movements.end(),
        [signalGroup](const ::SpatemMovement& movement) {
            return movement.signalGroup == signalGroup;
        });
}

} // namespace

SremSpatemConsistencyReport
SremSpatemConsistency::Evaluate(
    const SremStatusView& status,
    const ::SpatemMessage& spatem,
    const SremSpatemLaneMapping& mapping,
    std::int64_t receptionTimestampItsMs)
{
    SremSpatemConsistencyReport report{};

    // Resolve exactly one SPATEM intersection by region and intersection ID.
    const ::SpatemIntersection* matchedIntersection = nullptr;
    std::size_t matchingIntersections = 0;

    for (const auto& intersection : spatem.intersections)
    {
        if (intersection.region == status.region &&
            intersection.intersectionId == status.intersectionId)
        {
            matchedIntersection = &intersection;
            ++matchingIntersections;
        }
    }

    if (matchingIntersections == 0)
    {
        report.warnings.push_back("spatem_intersection_not_found");
        return report;
    }

    if (matchingIntersections != 1)
    {
        report.warnings.push_back("spatem_intersection_ambiguous");
        return report;
    }

    report.intersectionKnown = true;

    // Reuse the project's ITS UTC freshness implementation and policy.
    if (!matchedIntersection->minuteOfYear.has_value() ||
        !matchedIntersection->dSecond.has_value())
    {
        report.warnings.push_back("spatem_timestamp_missing");
    }
    else
    {
        const ItsUtcTimeReference timestamp{
            *matchedIntersection->minuteOfYear,
            *matchedIntersection->dSecond,
            0};

        std::string freshnessError;
        report.timingFresh = ItsTimeConverter::ValidateUtcFreshness(
            timestamp,
            receptionTimestampItsMs,
            kSpatemFreshnessPolicy,
            freshnessError);

        if (!report.timingFresh)
        {
            if (freshnessError.find("stale") != std::string::npos)
            {
                report.warnings.push_back("spatem_timing_stale");
            }
            else if (freshnessError.find("future") != std::string::npos)
            {
                report.warnings.push_back("spatem_timing_future");
            }
            else
            {
                report.warnings.push_back("spatem_timing_invalid");
            }
        }
    }

    // A topology map is valid only for the exact requested intersection.
    if (mapping.region != status.region ||
        mapping.intersectionId != status.intersectionId)
    {
        report.warnings.push_back("lane_mapping_intersection_mismatch");
        return report;
    }

    bool mappingKnown = true;

    const auto inbound = mapping.laneToSignalGroup.find(
        status.inbound.lane);

    if (inbound == mapping.laneToSignalGroup.end())
    {
        mappingKnown = false;
        report.warnings.push_back("inbound_lane_mapping_unknown");
    }
    else if (!HasMovement(*matchedIntersection, inbound->second))
    {
        mappingKnown = false;
        report.warnings.push_back("inbound_signal_group_not_in_spatem");
    }

    if (status.outbound.has_value())
    {
        const auto outbound = mapping.laneToSignalGroup.find(
            status.outbound->lane);

        if (outbound == mapping.laneToSignalGroup.end())
        {
            mappingKnown = false;
            report.warnings.push_back("outbound_lane_mapping_unknown");
        }
        else if (!HasMovement(*matchedIntersection, outbound->second))
        {
            mappingKnown = false;
            report.warnings.push_back("outbound_signal_group_not_in_spatem");
        }

        if (status.outbound->lane == status.inbound.lane)
        {
            report.warnings.push_back("inbound_outbound_lane_same");
        }
    }

    report.laneMappingKnown = mappingKnown;
    return report;
}

} // namespace ns3
