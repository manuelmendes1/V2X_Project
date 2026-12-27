#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <vector>

namespace
{

int failures = 0;

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';
    if (!condition)
    {
        ++failures;
    }
    return condition;
}

ns3::SremMessage MakeMessage()
{
    ns3::SremMessage message;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = static_cast<std::uint8_t>(7);

    message.requestor.stationId = 0x70000001U;
    message.requestor.role = 2; // requestor role, not a SUMO class
    message.requestor.vehicleType = 5;
    message.requestor.name = "pedestrian-1";
    message.requestor.routeName = "crossing-route";

    ns3::SremRequestPackage request;
    request.intersection.id = 321;
    request.requestId = 42;
    request.requestType = ns3::SremRequestType::PriorityRequest;
    request.inbound.lane = 3;
    ns3::SremLaneAccess outbound;
    outbound.lane = 7;
    request.outbound = outbound;
    ns3::SremUtcTime arrival;
    arrival.minuteOfYear = 12346;
    arrival.dSecond = 12;
    request.estimatedArrival = arrival;
    request.durationMs = 1500;

    message.requests = std::vector<ns3::SremRequestPackage>{request};
    return message;
}

} // namespace

int main()
{
    using ns3::VanetzaSremCodec;

    const auto source = MakeMessage();
    const auto encoded = VanetzaSremCodec::Encode(source);
    Check(encoded.success, "SREM_UPER_ENCODE");
    Check(!encoded.bytes.empty(), "SREM_UPER_BYTES_PRESENT");

    if (!encoded.success)
    {
        std::cout << "encode error=" << encoded.error << '\n';
        return 1;
    }

    const auto decoded = VanetzaSremCodec::Decode(encoded.bytes);
    Check(decoded.success, "SREM_UPER_DECODE");
    if (!decoded.success)
    {
        std::cout << "decode error=" << decoded.error << '\n';
        return 1;
    }

    const auto& value = *decoded.message;
    Check(value.timestamp.minuteOfYear == source.timestamp.minuteOfYear,
          "SEMANTIC_MINUTE_OF_YEAR");
    Check(value.timestamp.dSecond == source.timestamp.dSecond,
          "SEMANTIC_DSECOND");
    Check(value.sequenceNumber == source.sequenceNumber,
          "SEMANTIC_SEQUENCE");
    Check(value.requestor.stationId == source.requestor.stationId,
          "SEMANTIC_STATION_ID");
    Check(value.requestor.role == source.requestor.role,
          "SEMANTIC_REQUESTOR_ROLE");
    Check(value.requestor.vehicleType == source.requestor.vehicleType,
          "SEMANTIC_VEHICLE_TYPE");
    Check(value.requestor.name == source.requestor.name,
          "SEMANTIC_NAME");
    Check(value.requestor.routeName == source.requestor.routeName,
          "SEMANTIC_ROUTE_NAME");
    Check(value.requests.has_value() && value.requests->size() == 1,
          "SEMANTIC_REQUEST_COUNT");

    const auto& request = value.requests->front();
    Check(request.intersection.id == 321, "SEMANTIC_INTERSECTION");
    Check(request.requestId == 42, "SEMANTIC_REQUEST_ID");
    Check(request.requestType == ns3::SremRequestType::PriorityRequest,
          "SEMANTIC_REQUEST_TYPE");
    Check(request.inbound.lane == 3, "SEMANTIC_INBOUND_LANE");
    Check(request.outbound.has_value() && request.outbound->lane == 7,
          "SEMANTIC_OUTBOUND_LANE");
    Check(request.estimatedArrival.has_value()
              && request.estimatedArrival->minuteOfYear == 12346,
          "SEMANTIC_ESTIMATED_ARRIVAL");
    Check(request.durationMs == 1500, "SEMANTIC_DURATION");

    std::vector<std::uint8_t> truncated(encoded.bytes.begin(),
                                       encoded.bytes.begin() + 1);
    Check(!VanetzaSremCodec::Decode(truncated).success,
          "SREM_UPER_TRUNCATED_REJECTED");

    std::vector<std::uint8_t> garbage = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    Check(!VanetzaSremCodec::Decode(garbage).success,
          "SREM_UPER_MALFORMED_REJECTED");

    std::cout << "SREM_UPER_MALFORMED_REJECTED=" << (failures == 0 ? "PASS" : "FAIL")
              << '\n';
    return failures == 0 ? 0 : 1;
}
