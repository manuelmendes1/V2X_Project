#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

#include <vanetza/asn1/srem.hpp>

#include <cstdlib>
#include <cstring>
#include <string>

namespace ns3
{

namespace
{

using vanetza::asn1::allocate;

void SetDescriptiveName(DescriptiveName_t& target, const std::string& value)
{
    target.buf = static_cast<std::uint8_t*>(std::malloc(value.size()));
    if (target.buf != nullptr)
    {
        std::memcpy(target.buf, value.data(), value.size());
        target.size = value.size();
    }
}

bool
ToAsn1(const SremMessage& source, vanetza::asn1::Srem& target, std::string& error)
{
    if (!IsValidSremMessage(source))
    {
        error = "invalid_srem_message";
        return false;
    }

    auto& message = *target;
    message.header.protocolVersion = 2;
    message.header.messageID = ItsPduHeader__messageID_srem;
    message.header.stationID =
        static_cast<StationID_t>(source.requestor.stationId);

    message.srm.timeStamp = allocate<MinuteOfTheYear_t>();
    *message.srm.timeStamp =
        static_cast<MinuteOfTheYear_t>(source.timestamp.minuteOfYear);
    message.srm.second =
        static_cast<DSecond_t>(source.timestamp.dSecond);
    message.srm.sequenceNumber = allocate<MsgCount_t>();
    *message.srm.sequenceNumber =
        static_cast<MsgCount_t>(*source.sequenceNumber);

    message.srm.requestor.id.present = VehicleID_PR_stationID;
    message.srm.requestor.id.choice.stationID =
        static_cast<StationID_t>(source.requestor.stationId);
    message.srm.requestor.type = allocate<RequestorType_t>();
    message.srm.requestor.type->role =
        static_cast<BasicVehicleRole_t>(source.requestor.role);
    if (source.requestor.vehicleType.has_value())
    {
        message.srm.requestor.type->hpmsType = allocate<VehicleType_t>();
        *message.srm.requestor.type->hpmsType =
            static_cast<VehicleType_t>(*source.requestor.vehicleType);
    }
    if (source.requestor.name.has_value())
    {
        message.srm.requestor.name = allocate<DescriptiveName_t>();
        SetDescriptiveName(*message.srm.requestor.name, *source.requestor.name);
    }
    if (source.requestor.routeName.has_value())
    {
        message.srm.requestor.routeName = allocate<DescriptiveName_t>();
        SetDescriptiveName(
            *message.srm.requestor.routeName, *source.requestor.routeName);
    }

    message.srm.requests = allocate<SignalRequestList_t>();

    for (const auto& item : *source.requests)
    {
        auto* package = allocate<SignalRequestPackage_t>();
        package->request.id.id =
            static_cast<IntersectionID_t>(item.intersection.id);
        if (item.intersection.region.has_value())
        {
            package->request.id.region = allocate<RoadRegulatorID_t>();
            *package->request.id.region =
                static_cast<RoadRegulatorID_t>(*item.intersection.region);
        }
        package->request.requestID =
            static_cast<RequestID_t>(item.requestId);
        package->request.requestType =
            static_cast<PriorityRequestType_t>(item.requestType);

        package->request.inBoundLane.present =
            IntersectionAccessPoint_PR_lane;
        package->request.inBoundLane.choice.lane =
            static_cast<LaneID_t>(item.inbound.lane);

        if (item.outbound.has_value())
        {
            package->request.outBoundLane =
                allocate<IntersectionAccessPoint_t>();
            package->request.outBoundLane->present =
                IntersectionAccessPoint_PR_lane;
            package->request.outBoundLane->choice.lane =
                static_cast<LaneID_t>(item.outbound->lane);
        }

        if (item.estimatedArrival.has_value())
        {
            package->minute = allocate<MinuteOfTheYear_t>();
            *package->minute = static_cast<MinuteOfTheYear_t>(
                item.estimatedArrival->minuteOfYear);
            package->second = allocate<DSecond_t>();
            *package->second =
                static_cast<DSecond_t>(item.estimatedArrival->dSecond);
        }

        if (item.durationMs.has_value())
        {
            package->duration = allocate<DSecond_t>();
            *package->duration =
                static_cast<DSecond_t>(*item.durationMs);
        }

        ASN_SEQUENCE_ADD(&message.srm.requests->list, package);
    }

    return true;
}

bool
FromAsn1(const vanetza::asn1::Srem& source, SremMessage& target, std::string& error)
{
    const auto& message = *source;

    if (message.header.protocolVersion != 2 ||
        message.header.messageID != ItsPduHeader__messageID_srem)
    {
        error = "unsupported_srem_header";
        return false;
    }

    if (!message.srm.timeStamp || !message.srm.sequenceNumber ||
        !message.srm.requests)
    {
        error = "missing_srem_container";
        return false;
    }
    if (message.srm.requests->list.count < 1)
    {
        error = "invalid_srem_request_count";
        return false;
    }

    target.timestamp.minuteOfYear =
        static_cast<std::uint32_t>(*message.srm.timeStamp);
    target.timestamp.dSecond =
        static_cast<std::uint16_t>(message.srm.second);
    target.sequenceNumber =
        static_cast<std::uint8_t>(*message.srm.sequenceNumber);

    target.requestor.stationId =
        static_cast<std::uint32_t>(message.header.stationID);
    if (message.srm.requestor.type)
    {
        target.requestor.role = static_cast<std::uint16_t>(
            message.srm.requestor.type->role);
        if (message.srm.requestor.type->hpmsType)
        {
            target.requestor.vehicleType = static_cast<std::uint16_t>(
                *message.srm.requestor.type->hpmsType);
        }
    }
    if (message.srm.requestor.name)
    {
        target.requestor.name =
            std::string(
                reinterpret_cast<const char*>(
                    message.srm.requestor.name->buf),
                message.srm.requestor.name->size);
    }
    if (message.srm.requestor.routeName)
    {
        target.requestor.routeName =
            std::string(
                reinterpret_cast<const char*>(
                    message.srm.requestor.routeName->buf),
                message.srm.requestor.routeName->size);
    }

    target.requests = std::vector<SremRequestPackage>{};

    for (int i = 0; i < message.srm.requests->list.count; ++i)
    {
        const auto& asnRequest = *message.srm.requests->list.array[i];
        SremRequestPackage request;
        request.intersection.id =
            static_cast<std::uint16_t>(asnRequest.request.id.id);
        if (asnRequest.request.id.region)
        {
            request.intersection.region = static_cast<std::uint16_t>(
                *asnRequest.request.id.region);
        }
        request.requestId =
            static_cast<std::uint8_t>(asnRequest.request.requestID);
        request.requestType = static_cast<SremRequestType>(
            asnRequest.request.requestType);

        if (asnRequest.request.inBoundLane.present !=
            IntersectionAccessPoint_PR_lane)
        {
            error = "unsupported_inbound_lane_representation";
            return false;
        }
        request.inbound.lane = static_cast<std::uint8_t>(
            asnRequest.request.inBoundLane.choice.lane);

        if (asnRequest.request.outBoundLane)
        {
            if (asnRequest.request.outBoundLane->present !=
                IntersectionAccessPoint_PR_lane)
            {
                error = "unsupported_outbound_lane_representation";
                return false;
            }
            SremLaneAccess outbound;
            outbound.lane = static_cast<std::uint8_t>(
                asnRequest.request.outBoundLane->choice.lane);
            request.outbound = outbound;
        }

        if (asnRequest.minute && asnRequest.second)
        {
            SremUtcTime arrival;
            arrival.minuteOfYear =
                static_cast<std::uint32_t>(*asnRequest.minute);
            arrival.dSecond =
                static_cast<std::uint16_t>(*asnRequest.second);
            request.estimatedArrival = arrival;
        }

        if (asnRequest.duration)
        {
            request.durationMs =
                static_cast<std::uint16_t>(*asnRequest.duration);
        }

        target.requests->push_back(request);
    }

    if (!IsValidSremMessage(target))
    {
        error = "decoded_srem_failed_validation";
        return false;
    }

    return true;
}

} // namespace

SremCodecResult
VanetzaSremCodec::Encode(const SremMessage& message)
{
    SremCodecResult result;
    vanetza::asn1::Srem srem;

    if (!ToAsn1(message, srem, result.error))
    {
        return result;
    }

    if (!srem.validate(result.error))
    {
        return result;
    }

    const auto buffer = srem.encode();
    result.bytes.assign(buffer.begin(), buffer.end());
    result.success = !result.bytes.empty();
    if (!result.success)
    {
        result.error = "srem_uper_encode_failed";
    }
    return result;
}

SremCodecResult
VanetzaSremCodec::Decode(const std::vector<std::uint8_t>& bytes)
{
    SremCodecResult result;
    vanetza::asn1::Srem srem;

    if (bytes.empty() || !srem.decode(bytes.data(), bytes.size()))
    {
        result.error = "srem_uper_decode_failed";
        return result;
    }

    if (!srem.validate(result.error))
    {
        return result;
    }

    SremMessage message;
    if (!FromAsn1(srem, message, result.error))
    {
        return result;
    }

    result.message = message;
    result.success = true;
    return result;
}

} // namespace ns3
