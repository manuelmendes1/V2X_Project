#include "vanetza_integration/ssem/adapter/ssem_srem_adapter.h"

#include <string>
#include <vector>

#include "vanetza_integration/srem/security/srem_ssp_validator.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"

namespace ns3
{
namespace
{

SsemRequestAction ToSsemAction(SremRequestType type)
{
    switch (type)
    {
        case SremRequestType::PriorityRequest:
            return SsemRequestAction::New;
        case SremRequestType::PriorityRequestUpdate:
            return SsemRequestAction::Update;
        case SremRequestType::PriorityCancellation:
            return SsemRequestAction::Cancellation;
    }
    return SsemRequestAction::New;
}

SsemUtcTime ToSsemUtc(const SremUtcTime& time)
{
    SsemUtcTime converted{};
    converted.minuteOfYear = time.minuteOfYear;
    converted.dSecond = time.dSecond;
    return converted;
}

SsemRequestCommand BuildCommand(
    const SremMessage& request,
    const SremRequestPackage& package,
    const SremReceiveMetadata& metadata)
{
    SsemRequestCommand command{};
    command.key.region = package.intersection.region;
    command.key.intersectionId = package.intersection.id;
    command.key.requesterStationId = request.requestor.stationId;
    command.key.requestId = package.requestId;
    command.action = ToSsemAction(package.requestType);
    command.requestSequence =
        request.sequenceNumber.value_or(0);
    command.role = request.requestor.role;
    command.inbound.lane = package.inbound.lane;
    if (package.outbound)
    {
        command.outbound = SsemLaneAccess{package.outbound->lane};
    }
    if (package.estimatedArrival)
    {
        command.estimatedArrival =
            ToSsemUtc(*package.estimatedArrival);
    }
    command.requestedDurationMs = package.durationMs;
    command.requestTimestamp = ToSsemUtc(request.timestamp);
    command.requesterCertificateIdHex =
        metadata.verifiedCertificateIdHex;
    return command;
}

SsemReceiveMetadata ToRegistryMetadata(
    const SremReceiveMetadata& metadata)
{
    SsemReceiveMetadata converted{};
    converted.receivedAtSimUs = metadata.receivedAtSimUs;
    converted.senderStationId = metadata.senderStationId;
    converted.senderNodeId = metadata.senderNodeId;
    converted.itsAid = metadata.itsAid;
    converted.btpDestinationPort = metadata.btpDestinationPort;
    return converted;
}

} // namespace

SsemSremAdapter::SsemSremAdapter(SsemRequestRegistry& registry)
    : m_registry(registry)
{
}

SsemRegistryVerdict
SsemSremAdapter::Submit(
    const SremMessage& request,
    const SremReceiveMetadata& metadata)
{
    if (!metadata.securityVerified)
    {
        return {false, false, "srem_security_verification_required"};
    }

    if (metadata.itsAid != kSremItsAid)
    {
        return {false, false, "srem_its_aid_mismatch"};
    }

    if (metadata.btpDestinationPort != kSremBtpPort)
    {
        return {false, false, "srem_btp_port_mismatch"};
    }

    if (!IsValidSremMessage(request) || !request.sequenceNumber)
    {
        return {false, false, "invalid_srem_request"};
    }

    if (metadata.senderStationId != request.requestor.stationId)
    {
        return {false, false, "srem_requestor_station_mismatch"};
    }

    if (metadata.verifiedCertificateIdHex.empty())
    {
        return {false, false, "srem_verified_certificate_missing"};
    }

    const SremSspVerdict sspVerdict =
        SremSspValidator::Validate(metadata.verifiedSsp, request);
    if (!sspVerdict.allowed)
    {
        return {false, false, sspVerdict.reason};
    }

    const auto& packages = *request.requests;
    if (packages.empty())
    {
        return {false, false, "invalid_srem_request"};
    }

    bool accepted = true;
    bool changed = false;
    std::string reason = packages.size() == 1
        ? std::string{}
        : std::string{"accepted"};

    SsemReceiveMetadata registryMetadata = ToRegistryMetadata(metadata);

    for (const auto& package : packages)
    {
        const SsemRegistryVerdict verdict =
            m_registry.Upsert(
                BuildCommand(request, package, metadata),
                registryMetadata);

        if (!verdict.accepted)
        {
            accepted = false;
            if (reason.empty() || reason == "accepted")
            {
                reason = verdict.reason;
            }
        }
        else
        {
            changed = changed || verdict.changed;
            if (packages.size() == 1)
            {
                reason = verdict.reason;
            }
        }
    }

    if (reason.empty())
    {
        reason = "accepted";
    }

    return {accepted, changed, reason};
}

bool
SsemSremAdapter::OnSrem(
    const SremMessage& message,
    const SremReceiveMetadata& metadata)
{
    return Submit(message, metadata).accepted;
}

} // namespace ns3
