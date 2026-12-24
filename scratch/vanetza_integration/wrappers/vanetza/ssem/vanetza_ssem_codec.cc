#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <vanetza/asn1/ssem.hpp>

namespace ns3
{

namespace
{

using vanetza::asn1::allocate;

void SetIntersection(
    IntersectionReferenceID_t& target,
    const SsemIntersectionReference& source)
{
    target.id = static_cast<IntersectionID_t>(source.id);
    if (source.region.has_value())
    {
        target.region = allocate<RoadRegulatorID_t>();
        *target.region =
            static_cast<RoadRegulatorID_t>(*source.region);
    }
}

void SetLane(IntersectionAccessPoint_t& target, const SsemLaneAccess& source)
{
    target.present = IntersectionAccessPoint_PR_lane;
    target.choice.lane = static_cast<LaneID_t>(source.lane);
}

bool
ReadLane(const IntersectionAccessPoint_t& source, SsemLaneAccess& target)
{
    if (source.present != IntersectionAccessPoint_PR_lane)
    {
        return false;
    }
    target.lane = static_cast<std::uint8_t>(source.choice.lane);
    return true;
}

bool
ToAsn1(const SsemMessage& source, vanetza::asn1::Ssem& target, std::string& error)
{
    if (!IsValidSsemWireMessage(source))
    {
        error = "invalid_ssem_message";
        return false;
    }

    auto& message = *target;
    message.header.protocolVersion = 2;
    message.header.messageID = ItsPduHeader__messageID_ssem;
    message.header.stationID =
        static_cast<StationID_t>(source.stationId);

    message.ssm.timeStamp = allocate<MinuteOfTheYear_t>();
    *message.ssm.timeStamp =
        static_cast<MinuteOfTheYear_t>(source.timestamp.minuteOfYear);
    message.ssm.second =
        static_cast<DSecond_t>(source.timestamp.dSecond);
    message.ssm.sequenceNumber = allocate<MsgCount_t>();
    *message.ssm.sequenceNumber =
        static_cast<MsgCount_t>(*source.sequenceNumber);

    for (const auto& item : source.statuses)
    {
        auto* status = allocate<SignalStatus_t>();
        status->sequenceNumber = static_cast<MsgCount_t>(item.sequenceNumber);
        SetIntersection(status->id, item.intersection);

        for (const auto& itemPackage : item.packages)
        {
            auto* package = allocate<SignalStatusPackage_t>();

            if (itemPackage.requester.has_value())
            {
                package->requester = allocate<SignalRequesterInfo_t>();
                package->requester->id.present = VehicleID_PR_stationID;
                package->requester->id.choice.stationID = static_cast<StationID_t>(
                    itemPackage.requester->stationId);
                package->requester->request =
                    static_cast<RequestID_t>(itemPackage.requester->requestId);
                package->requester->sequenceNumber = static_cast<MsgCount_t>(
                    itemPackage.requester->sequenceNumber);
                if (itemPackage.requester->role.has_value())
                {
                    package->requester->role = allocate<BasicVehicleRole_t>();
                    *package->requester->role = static_cast<BasicVehicleRole_t>(
                        *itemPackage.requester->role);
                }
            }

            SetLane(package->inboundOn, itemPackage.inbound);
            if (itemPackage.outbound.has_value())
            {
                package->outboundOn = allocate<IntersectionAccessPoint_t>();
                SetLane(*package->outboundOn, *itemPackage.outbound);
            }

            if (itemPackage.estimatedArrival.has_value())
            {
                package->minute = allocate<MinuteOfTheYear_t>();
                *package->minute = static_cast<MinuteOfTheYear_t>(
                    itemPackage.estimatedArrival->minuteOfYear);
                package->second = allocate<DSecond_t>();
                *package->second = static_cast<DSecond_t>(
                    itemPackage.estimatedArrival->dSecond);
            }

            if (itemPackage.durationMs.has_value())
            {
                package->duration = allocate<DSecond_t>();
                *package->duration =
                    static_cast<DSecond_t>(*itemPackage.durationMs);
            }

            package->status = static_cast<PrioritizationResponseStatus_t>(
                itemPackage.status);

            ASN_SEQUENCE_ADD(&status->sigStatus.list, package);
        }

        ASN_SEQUENCE_ADD(&message.ssm.status.list, status);
    }

    return true;
}

bool
FromAsn1(const vanetza::asn1::Ssem& source, SsemMessage& target, std::string& error)
{
    const auto& message = *source;

    if (message.header.protocolVersion != 2 ||
        message.header.messageID != ItsPduHeader__messageID_ssem)
    {
        error = "unsupported_ssem_header";
        return false;
    }

    if (!message.ssm.timeStamp || !message.ssm.sequenceNumber)
    {
        error = "missing_ssem_container";
        return false;
    }

    target.stationId =
        static_cast<std::uint32_t>(message.header.stationID);
    target.timestamp.minuteOfYear =
        static_cast<std::uint32_t>(*message.ssm.timeStamp);
    target.timestamp.dSecond =
        static_cast<std::uint16_t>(message.ssm.second);
    target.sequenceNumber =
        static_cast<std::uint8_t>(*message.ssm.sequenceNumber);

    for (int i = 0; i < message.ssm.status.list.count; ++i)
    {
        const auto& asnStatus = *message.ssm.status.list.array[i];
        SsemStatus status;
        status.sequenceNumber =
            static_cast<std::uint8_t>(asnStatus.sequenceNumber);
        status.intersection.id =
            static_cast<std::uint16_t>(asnStatus.id.id);
        if (asnStatus.id.region)
        {
            status.intersection.region = static_cast<std::uint16_t>(
                *asnStatus.id.region);
        }

        for (int j = 0; j < asnStatus.sigStatus.list.count; ++j)
        {
            const auto& asnPackage = *asnStatus.sigStatus.list.array[j];
            SsemStatusPackage package;

            if (asnPackage.requester)
            {
                SsemRequester requester;
                if (asnPackage.requester->id.present != VehicleID_PR_stationID)
                {
                    error = "unsupported_ssem_requester_identity";
                    return false;
                }
                requester.stationId = static_cast<std::uint32_t>(
                    asnPackage.requester->id.choice.stationID);
                requester.requestId = static_cast<std::uint8_t>(
                    asnPackage.requester->request);
                requester.sequenceNumber = static_cast<std::uint8_t>(
                    asnPackage.requester->sequenceNumber);
                if (asnPackage.requester->role)
                {
                    requester.role = static_cast<std::uint16_t>(
                        *asnPackage.requester->role);
                }
                package.requester = requester;
            }

            if (!ReadLane(asnPackage.inboundOn, package.inbound))
            {
                error = "unsupported_ssem_inbound_lane";
                return false;
            }
            if (asnPackage.outboundOn)
            {
                SsemLaneAccess outbound;
                if (!ReadLane(*asnPackage.outboundOn, outbound))
                {
                    error = "unsupported_ssem_outbound_lane";
                    return false;
                }
                package.outbound = outbound;
            }

            if (asnPackage.minute && asnPackage.second)
            {
                SsemUtcTime arrival;
                arrival.minuteOfYear =
                    static_cast<std::uint32_t>(*asnPackage.minute);
                arrival.dSecond =
                    static_cast<std::uint16_t>(*asnPackage.second);
                package.estimatedArrival = arrival;
            }
            if (asnPackage.duration)
            {
                package.durationMs =
                    static_cast<std::uint16_t>(*asnPackage.duration);
            }

            package.status = static_cast<SsemResponseStatus>(
                asnPackage.status);
            status.packages.push_back(package);
        }

        target.statuses.push_back(status);
    }

    if (!IsValidSsemWireMessage(target))
    {
        error = "decoded_ssem_failed_validation";
        return false;
    }

    return true;
}

} // namespace

SsemCodecResult
VanetzaSsemCodec::Encode(const SsemMessage& message)
{
    SsemCodecResult result;
    vanetza::asn1::Ssem ssem;

    if (!ToAsn1(message, ssem, result.error) ||
        !ssem.validate(result.error))
    {
        return result;
    }

    const auto buffer = ssem.encode();
    result.bytes.assign(buffer.begin(), buffer.end());
    result.success = !result.bytes.empty();
    if (!result.success)
    {
        result.error = "ssem_uper_encode_failed";
    }
    return result;
}

SsemCodecResult
VanetzaSsemCodec::Decode(const std::vector<std::uint8_t>& bytes)
{
    SsemCodecResult result;
    vanetza::asn1::Ssem ssem;

    if (bytes.empty() || !ssem.decode(bytes.data(), bytes.size()))
    {
        result.error = "ssem_uper_decode_failed";
        return result;
    }

    if (!ssem.validate(result.error))
    {
        return result;
    }

    SsemMessage message;
    if (!FromAsn1(ssem, message, result.error))
    {
        return result;
    }

    result.message = message;
    result.success = true;
    return result;
}

} // namespace ns3
