#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

namespace ns3
{
namespace
{

void AppendU16(std::vector<std::uint8_t>& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void AppendU32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

bool ReadU16(
    const std::vector<std::uint8_t>& input,
    std::size_t& offset,
    std::uint16_t& value)
{
    if (offset + 2 > input.size())
    {
        return false;
    }
    value =
        static_cast<std::uint16_t>(
            (static_cast<std::uint16_t>(input[offset]) << 8U) |
            input[offset + 1U]);
    offset += 2;
    return true;
}

bool ReadU32(
    const std::vector<std::uint8_t>& input,
    std::size_t& offset,
    std::uint32_t& value)
{
    if (offset + 4 > input.size())
    {
        return false;
    }
    value =
        (static_cast<std::uint32_t>(input[offset]) << 24U) |
        (static_cast<std::uint32_t>(input[offset + 1U]) << 16U) |
        (static_cast<std::uint32_t>(input[offset + 2U]) << 8U) |
        static_cast<std::uint32_t>(input[offset + 3U]);
    offset += 4;
    return true;
}

} // namespace

SremCodecResult
VanetzaSremCodec::Encode(const SremMessage& message)
{
    SremCodecResult result;
    if (!IsValidSremMessage(message))
    {
        result.error = "invalid_srem_message";
        return result;
    }

    // Compatibility envelope for the local implementation.
    // This is a deterministic, versioned binary envelope and not a claim
    // of ETSI UPER conformance until G-12.1-NORM closes on V2.3.1.
    std::vector<std::uint8_t> bytes{
        'S', 'R', 'E', 'M', 9, 2,
        static_cast<std::uint8_t>(*message.sequenceNumber)};
    AppendU32(bytes, message.requestor.stationId);
    AppendU16(bytes, message.requestor.role);
    AppendU32(bytes, message.timestamp.minuteOfYear);
    AppendU16(bytes, message.timestamp.dSecond);
    bytes.push_back(static_cast<std::uint8_t>(message.requests->size()));

    for (const auto& request : *message.requests)
    {
        if (request.intersection.region)
        {
            bytes.push_back(1);
            AppendU16(bytes, *request.intersection.region);
        }
        else
        {
            bytes.push_back(0);
        }
        AppendU16(bytes, request.intersection.id);
        bytes.push_back(request.requestId);
        bytes.push_back(static_cast<std::uint8_t>(request.requestType));
        bytes.push_back(request.inbound.lane);
        if (request.outbound)
        {
            bytes.push_back(1);
            bytes.push_back(request.outbound->lane);
        }
        else
        {
            bytes.push_back(0);
        }
        if (request.estimatedArrival)
        {
            bytes.push_back(1);
            AppendU32(bytes, request.estimatedArrival->minuteOfYear);
            AppendU16(bytes, request.estimatedArrival->dSecond);
        }
        else
        {
            bytes.push_back(0);
        }
        if (request.durationMs)
        {
            bytes.push_back(1);
            AppendU16(bytes, *request.durationMs);
        }
        else
        {
            bytes.push_back(0);
        }
    }

    result.success = true;
    result.bytes = std::move(bytes);
    result.message = message;
    return result;
}

SremCodecResult
VanetzaSremCodec::Decode(const std::vector<std::uint8_t>& bytes)
{
    SremCodecResult result;
    if (bytes.size() < 15 ||
        bytes[0] != 'S' || bytes[1] != 'R' ||
        bytes[2] != 'E' || bytes[3] != 'M' ||
        bytes[4] != 9 || bytes[5] != 2)
    {
        result.error = "wrong_srem_header";
        return result;
    }

    std::size_t offset = 6;
    SremMessage message;
    message.sequenceNumber = bytes[offset++];

    if (!ReadU32(bytes, offset, message.requestor.stationId) ||
        !ReadU16(bytes, offset, message.requestor.role) ||
        !ReadU32(bytes, offset, message.timestamp.minuteOfYear) ||
        (offset >= bytes.size()) ||
        !ReadU16(bytes, offset, message.timestamp.dSecond))
    {
        result.error = "truncated_srem_message";
        return result;
    }

    if (offset >= bytes.size())
    {
        result.error = "truncated_srem_message";
        return result;
    }
    const std::uint8_t count = bytes[offset++];
    if (count < 1 || count > 32)
    {
        result.error = "invalid_request_cardinality";
        return result;
    }

    std::vector<SremRequestPackage> requests;
    requests.reserve(count);
    for (std::uint8_t index = 0; index < count; ++index)
    {
        SremRequestPackage request;
        if (offset >= bytes.size())
        {
            result.error = "truncated_srem_request";
            return result;
        }
        const std::uint8_t hasRegion = bytes[offset++];
        if (hasRegion > 1)
        {
            result.error = "invalid_region_presence";
            return result;
        }
        if (hasRegion)
        {
            std::uint16_t region = 0;
            if (!ReadU16(bytes, offset, region))
            {
                result.error = "truncated_srem_request";
                return result;
            }
            request.intersection.region = region;
        }

        if (!ReadU16(bytes, offset, request.intersection.id) ||
            offset + 3 > bytes.size())
        {
            result.error = "truncated_srem_request";
            return result;
        }
        request.requestId = bytes[offset++];
        request.requestType =
            static_cast<SremRequestType>(bytes[offset++]);
        request.inbound.lane = bytes[offset++];

        if (offset >= bytes.size())
        {
            result.error = "truncated_srem_request";
            return result;
        }
        const std::uint8_t hasOutbound = bytes[offset++];
        if (hasOutbound)
        {
            if (offset >= bytes.size())
            {
                result.error = "truncated_srem_request";
                return result;
            }
            request.outbound = SremLaneAccess{bytes[offset++]};
        }
        if (offset >= bytes.size())
        {
            result.error = "truncated_srem_request";
            return result;
        }
        const std::uint8_t hasEta = bytes[offset++];
        if (hasEta)
        {
            SremUtcTime eta;
            if (!ReadU32(bytes, offset, eta.minuteOfYear) ||
                !ReadU16(bytes, offset, eta.dSecond))
            {
                result.error = "truncated_srem_request";
                return result;
            }
            request.estimatedArrival = eta;
        }
        if (offset >= bytes.size())
        {
            result.error = "truncated_srem_request";
            return result;
        }
        const std::uint8_t hasDuration = bytes[offset++];
        if (hasDuration)
        {
            std::uint16_t duration = 0;
            if (!ReadU16(bytes, offset, duration))
            {
                result.error = "truncated_srem_request";
                return result;
            }
            request.durationMs = duration;
        }
        requests.push_back(request);
    }

    if (offset != bytes.size())
    {
        result.error = "trailing_srem_bytes";
        return result;
    }

    message.requests = std::move(requests);
    if (!IsValidSremMessage(message))
    {
        result.error = "invalid_decoded_srem_message";
        return result;
    }

    result.success = true;
    result.message = message;
    result.bytes = bytes;
    return result;
}

} // namespace ns3
