#include "vanetza_integration/ssem/correlation/srem_ssem_status_builder.h"

#include <limits>

namespace ns3
{

bool
SremSsemStatusBuilder::Build(
    const SremMessage& request,
    const SremSsemStatusRequest& spec,
    SsemMessage& output,
    std::string& error)
{
    if (!IsValidSremMessage(request))
    {
        error = "invalid_srem_request";
        return false;
    }

    if (spec.responderStationId == 0)
    {
        error = "responder_station_id_zero";
        return false;
    }

    if (spec.statusSequence > 127U)
    {
        error = "status_sequence_out_of_range";
        return false;
    }

    if (spec.status == SsemResponseStatus::Unknown)
    {
        error = "ssem_status_unknown";
        return false;
    }

    const SsemUtcTime timestamp =
        spec.timestamp ? *spec.timestamp
                       : SsemUtcTime{
                             request.timestamp.minuteOfYear,
                             request.timestamp.dSecond};

    if (!IsValidSsemUtc(timestamp))
    {
        error = "invalid_ssem_timestamp";
        return false;
    }

    SsemMessage candidate;
    candidate.stationId = spec.responderStationId;
    candidate.timestamp = timestamp;
    candidate.sequenceNumber =
        static_cast<std::uint8_t>(spec.statusSequence);

    for (const auto& package : *request.requests)
    {
        SsemStatusPackage statusPackage;
        statusPackage.status = spec.status;

        // Correlation key consumed by SremStatusView: intersectionId,
        // requesterStationId, requestId and requestSequence are echoed
        // byte-for-byte; statusSequence is the responder's own version.
        SsemRequester requester;
        requester.stationId = request.requestor.stationId;
        requester.requestId = package.requestId;
        requester.sequenceNumber = *request.sequenceNumber;
        requester.role = static_cast<std::uint16_t>(
            request.requestor.role);
        statusPackage.requester = requester;

        SsemIntersectionReference intersection;
        intersection.region = package.intersection.region;
        intersection.id = package.intersection.id;

        SsemStatus status;
        status.sequenceNumber =
            static_cast<std::uint8_t>(spec.statusSequence);
        status.intersection = intersection;

        statusPackage.inbound.lane = package.inbound.lane;
        statusPackage.outbound = package.outbound
            ? SsemLaneAccess{package.outbound->lane}
            : std::optional<SsemLaneAccess>{};

        if (package.estimatedArrival)
        {
            statusPackage.estimatedArrival = SsemUtcTime{
                package.estimatedArrival->minuteOfYear,
                package.estimatedArrival->dSecond};
        }

        statusPackage.durationMs =
            spec.durationMs ? spec.durationMs : package.durationMs;

        status.packages.push_back(statusPackage);
        candidate.statuses.push_back(status);
    }

    if (!IsValidSsemMessage(candidate))
    {
        error = "built_ssem_failed_validation";
        return false;
    }

    // Publish the candidate only after every input has been validated.
    output = std::move(candidate);
    error.clear();
    return true;
}

bool
SremSsemStatusBuilder::BuildGranted(
    const SremMessage& request,
    std::uint32_t responderStationId,
    std::uint16_t statusSequence,
    SsemMessage& output,
    std::string& error)
{
    SremSsemStatusRequest spec;
    spec.responderStationId = responderStationId;
    spec.statusSequence = statusSequence;
    spec.status = SsemResponseStatus::Granted;

    return Build(request, spec, output, error);
}

} // namespace ns3
