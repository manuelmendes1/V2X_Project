#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"

#include <algorithm>
#include <string>

#include "vanetza_integration/context/its_time/its_freshness_policy.h"

namespace ns3
{
namespace
{

bool SameIntersection(
    const SremIntersectionReference& left,
    const SremIntersectionReference& right)
{
    return left.region == right.region && left.id == right.id;
}

bool SameIntersection(
    const SremIntersectionReference& left,
    const SsemIntersectionReference& right)
{
    return left.region == right.region && left.id == right.id;
}

bool SameIntersection(
    const SremIntersectionReference& left,
    const ::SpatemIntersection& right)
{
    return left.region == right.region && left.id == right.intersectionId;
}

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

void AppendFreshnessWarning(
    std::vector<std::string>& warnings,
    const std::string& error,
    const char* prefix)
{
    if (error.find("stale") != std::string::npos)
    {
        warnings.push_back(std::string(prefix) + "_timing_stale");
    }
    else if (error.find("future") != std::string::npos)
    {
        warnings.push_back(std::string(prefix) + "_timing_future");
    }
    else
    {
        warnings.push_back(std::string(prefix) + "_timing_invalid");
    }
}

} // namespace

SsemCorrelationResult
SsemCorrelation::Evaluate(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    const SsemMessage& response)
{
    if (!IsValidSremMessage(request) || !request.sequenceNumber)
    {
        return {false, false, "invalid_srem_request"};
    }

    const SsemStatusPackage* matchedPackage = nullptr;
    std::size_t matchCount = 0;

    for (const auto& status : response.statuses)
    {
        if (!SameIntersection(
                requestPackage.intersection, status.intersection))
        {
            continue;
        }

        for (const auto& package : status.packages)
        {
            if (!package.requester)
            {
                continue;
            }

            if (package.requester->stationId ==
                    request.requestor.stationId &&
                package.requester->requestId ==
                    requestPackage.requestId &&
                package.requester->sequenceNumber ==
                    *request.sequenceNumber)
            {
                matchedPackage = &package;
                ++matchCount;
            }
        }
    }

    if (matchCount == 0)
    {
        return {false, false, "unknown_request"};
    }

    if (matchCount > 1)
    {
        return {false, false, "ambiguous_response"};
    }

    if (!matchedPackage->requester->role.has_value())
    {
        return {false, false, "role_missing"};
    }

    if (*matchedPackage->requester->role != request.requestor.role)
    {
        return {false, false, "role_mismatch"};
    }

    if (matchedPackage->inbound.lane != requestPackage.inbound.lane)
    {
        return {false, false, "inbound_lane_mismatch"};
    }

    const bool outboundPresenceMatches =
        matchedPackage->outbound.has_value() ==
        requestPackage.outbound.has_value();

    const bool outboundValueMatches =
        !matchedPackage->outbound.has_value() ||
        matchedPackage->outbound->lane ==
            requestPackage.outbound->lane;

    if (!outboundPresenceMatches || !outboundValueMatches)
    {
        return {false, false, "outbound_lane_mismatch"};
    }

    if (matchedPackage->durationMs.has_value() &&
        requestPackage.durationMs.has_value() &&
        *matchedPackage->durationMs > *requestPackage.durationMs)
    {
        return {false, false, "response_duration_exceeds_requested"};
    }

    const std::uint8_t status =
        static_cast<std::uint8_t>(matchedPackage->status);

    switch (status)
    {
        case 1: // requested
            return {true, false, "requested"};

        case 2: // processing
            return {true, false, "processing"};

        case 3: // watchOtherTraffic
            return {true, false, "watch_other_traffic"};

        case 4: // granted
            return {true, false, "granted"};

        case 5: // rejected
            return {true, true, "rejected"};

        case 6: // maxPresence
            return {true, true, "max_presence"};

        case 7: // reserviceLocked
            return {true, true, "reservice_locked"};

        case 0:
            return {false, false, "unknown_status"};

        default:
            return {false, false, "unsupported_ssem_status"};
    }
}

bool
SsemCorrelation::ApplyCancellation(
    const SremMessage& cancellation,
    const SremRequestPackage& cancellationPackage,
    SsemMessage& response,
    bool& suppressed)
{
    suppressed = response.statuses.empty();

    if (!IsValidSremMessage(cancellation) ||
        !cancellation.sequenceNumber ||
        cancellationPackage.requestType !=
            SremRequestType::PriorityCancellation)
    {
        return false;
    }

    bool packagePresent = false;

    for (const auto& package : *cancellation.requests)
    {
        if (SameIntersection(
                package.intersection,
                cancellationPackage.intersection) &&
            package.requestId == cancellationPackage.requestId &&
            package.requestType ==
                SremRequestType::PriorityCancellation)
        {
            packagePresent = true;
            break;
        }
    }

    if (!packagePresent)
    {
        return false;
    }

    // SREM cancellation increments the request sequence modulo 128; the
    // response being cancelled still echoes the previous request sequence.
    const std::uint8_t previousSequence =
        static_cast<std::uint8_t>(
            (*cancellation.sequenceNumber + 127U) & 0x7FU);

    bool removedAny = false;

    auto statusIt = response.statuses.begin();
    while (statusIt != response.statuses.end())
    {
        if (!SameIntersection(
                cancellationPackage.intersection,
                statusIt->intersection))
        {
            ++statusIt;
            continue;
        }

        auto& packages = statusIt->packages;
        const std::size_t previousSize = packages.size();

        packages.erase(
            std::remove_if(
                packages.begin(),
                packages.end(),
                [&](const SsemStatusPackage& package) {
                    if (!package.requester)
                    {
                        return false;
                    }

                    return package.requester->stationId ==
                               cancellation.requestor.stationId &&
                           package.requester->requestId ==
                               cancellationPackage.requestId &&
                           package.requester->sequenceNumber ==
                               previousSequence;
                }),
            packages.end());

        if (packages.size() != previousSize)
        {
            removedAny = true;
        }

        if (packages.empty())
        {
            statusIt = response.statuses.erase(statusIt);
        }
        else
        {
            ++statusIt;
        }
    }

    suppressed = response.statuses.empty();
    return removedAny;
}

SsemConsistencyReport
SsemSpatemConsistency::Evaluate(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    const SsemMessage& response,
    const ::SpatemMessage& spatem,
    const SsemMapProfile& map,
    std::int64_t receptionTimestampItsMs)
{
    SsemConsistencyReport report{};

    if (!IsValidSremMessage(request) || !request.sequenceNumber)
    {
        report.warnings.push_back("invalid_srem_request");
        return report;
    }

    bool ssemTimingFresh = false;

    if (!IsValidSsemUtc(response.timestamp))
    {
        report.warnings.push_back("ssem_timing_invalid");
    }
    else
    {
        const ItsUtcTimeReference timestamp{
            response.timestamp.minuteOfYear,
            response.timestamp.dSecond,
            0};

        std::string freshnessError;

        ssemTimingFresh = ItsTimeConverter::ValidateUtcFreshness(
            timestamp,
            receptionTimestampItsMs,
            kSsemFreshnessPolicy,
            freshnessError);

        if (!ssemTimingFresh)
        {
            AppendFreshnessWarning(
                report.warnings, freshnessError, "ssem");
        }
    }

    const ::SpatemIntersection* matchedIntersection = nullptr;
    std::size_t matchingIntersections = 0;

    for (const auto& intersection : spatem.intersections)
    {
        if (SameIntersection(requestPackage.intersection, intersection))
        {
            matchedIntersection = &intersection;
            ++matchingIntersections;
        }
    }

    if (matchingIntersections == 0)
    {
        matchedIntersection = nullptr;
        report.warnings.push_back("spatem_intersection_not_found");
    }
    else if (matchingIntersections != 1)
    {
        matchedIntersection = nullptr;
        report.warnings.push_back("spatem_intersection_ambiguous");
    }

    bool spatemTimingFresh = false;

    if (matchedIntersection != nullptr)
    {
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

            spatemTimingFresh = ItsTimeConverter::ValidateUtcFreshness(
                timestamp,
                receptionTimestampItsMs,
                kSpatemFreshnessPolicy,
                freshnessError);

            if (!spatemTimingFresh)
            {
                AppendFreshnessWarning(
                    report.warnings, freshnessError, "spatem");
            }
        }
    }

    report.timingFresh = ssemTimingFresh && spatemTimingFresh;

    const SsemStatus* responseStatus = nullptr;
    const SsemStatusPackage* responsePackage = nullptr;
    std::size_t responseMatches = 0;

    for (const auto& status : response.statuses)
    {
        for (const auto& package : status.packages)
        {
            if (!package.requester)
            {
                continue;
            }

            if (package.requester->stationId ==
                    request.requestor.stationId &&
                package.requester->requestId ==
                    requestPackage.requestId &&
                package.requester->sequenceNumber ==
                    *request.sequenceNumber)
            {
                responseStatus = &status;
                responsePackage = &package;
                ++responseMatches;
            }
        }
    }

    if (responseMatches == 0)
    {
        responseStatus = nullptr;
        responsePackage = nullptr;
        report.warnings.push_back("ssem_response_not_found");
    }
    else if (responseMatches != 1)
    {
        responseStatus = nullptr;
        responsePackage = nullptr;
        report.warnings.push_back("ssem_response_ambiguous");
    }

    const bool ssemIntersectionMatches =
        responseStatus != nullptr &&
        SameIntersection(
            requestPackage.intersection,
            responseStatus->intersection);

    if (responseStatus != nullptr && !ssemIntersectionMatches)
    {
        report.warnings.push_back("ssem_intersection_mismatch");
    }

    const bool mapIntersectionMatches =
        map.region == requestPackage.intersection.region &&
        map.intersectionId == requestPackage.intersection.id;

    if (!mapIntersectionMatches)
    {
        report.warnings.push_back("map_intersection_mismatch");
    }

    report.intersectionKnown =
        responseStatus != nullptr &&
        ssemIntersectionMatches &&
        matchedIntersection != nullptr &&
        mapIntersectionMatches;

    if (matchedIntersection != nullptr && mapIntersectionMatches)
    {
        if (!map.revision.has_value())
        {
            report.warnings.push_back("map_revision_missing");
        }
        else if (*map.revision != matchedIntersection->revision)
        {
            report.warnings.push_back("map_revision_mismatch");
        }
        else
        {
            report.mapRevisionConsistent = true;
        }
    }

    if (matchedIntersection != nullptr &&
        mapIntersectionMatches &&
        responsePackage != nullptr)
    {
        bool mappingKnown = true;

        const auto resolveLane =
            [&](const SsemLaneAccess& lane,
                const char* unknownWarning,
                const char* missingMovementWarning) {
                const auto mapping =
                    map.laneToSignalGroup.find(lane.lane);

                if (mapping == map.laneToSignalGroup.end())
                {
                    report.warnings.push_back(unknownWarning);
                    return false;
                }

                if (mapping->first == mapping->second)
                {
                    report.warnings.push_back(
                        "lane_id_equals_signal_group");
                    return false;
                }

                if (!HasMovement(
                        *matchedIntersection, mapping->second))
                {
                    report.warnings.push_back(
                        missingMovementWarning);
                    return false;
                }

                return true;
            };

        if (!resolveLane(
                responsePackage->inbound,
                "inbound_lane_mapping_unknown",
                "inbound_signal_group_not_in_spatem"))
        {
            mappingKnown = false;
        }

        if (responsePackage->outbound.has_value())
        {
            if (!resolveLane(
                    *responsePackage->outbound,
                    "outbound_lane_mapping_unknown",
                    "outbound_signal_group_not_in_spatem"))
            {
                mappingKnown = false;
            }

            if (responsePackage->outbound->lane ==
                responsePackage->inbound.lane)
            {
                report.warnings.push_back(
                    "inbound_outbound_lane_same");
            }
        }

        report.laneMappingKnown = mappingKnown;
    }

    return report;
}

} // namespace ns3
