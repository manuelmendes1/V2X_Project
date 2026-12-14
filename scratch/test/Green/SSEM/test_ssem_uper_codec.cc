#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <cstdint>
#include <iostream>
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

ns3::SsemMessage MakeMessage()
{
    ns3::SsemMessage message;
    message.stationId = 0x70000002U;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 900;
    message.sequenceNumber = static_cast<std::uint8_t>(9);

    ns3::SsemStatus status;
    status.sequenceNumber = 3;
    status.intersection.id = 42;
    status.intersection.region = 1;

    ns3::SsemStatusPackage package;
    ns3::SsemRequester requester;
    requester.stationId = 0x70000001U;
    requester.requestId = 7;
    requester.sequenceNumber = 5;
    requester.role = 3;
    package.requester = requester;
    package.inbound.lane = 4;
    ns3::SsemLaneAccess outbound;
    outbound.lane = 8;
    package.outbound = outbound;
    ns3::SsemUtcTime arrival;
    arrival.minuteOfYear = 12346;
    arrival.dSecond = 100;
    package.estimatedArrival = arrival;
    package.durationMs = 5000;
    package.status = ns3::SsemResponseStatus::Granted;

    status.packages.push_back(package);
    message.statuses.push_back(status);
    return message;
}

} // namespace

int main()
{
    using ns3::VanetzaSsemCodec;

    const auto source = MakeMessage();
    const auto encoded = VanetzaSsemCodec::Encode(source);
    Check(encoded.success, "SSEM_UPER_ENCODE");
    Check(!encoded.bytes.empty(), "SSEM_UPER_BYTES_PRESENT");
    if (!encoded.success)
    {
        std::cout << "encode error=" << encoded.error << '\n';
        return 1;
    }

    const auto decoded = VanetzaSsemCodec::Decode(encoded.bytes);
    Check(decoded.success, "SSEM_UPER_DECODE");
    if (!decoded.success)
    {
        std::cout << "decode error=" << decoded.error << '\n';
        return 1;
    }

    const auto& value = *decoded.message;
    Check(value.stationId == source.stationId, "SEMANTIC_STATION_ID");
    Check(value.timestamp.minuteOfYear == source.timestamp.minuteOfYear,
          "SEMANTIC_MINUTE_OF_YEAR");
    Check(value.timestamp.dSecond == source.timestamp.dSecond,
          "SEMANTIC_DSECOND");
    Check(value.sequenceNumber == source.sequenceNumber,
          "SEMANTIC_SEQUENCE");
    Check(value.statuses.size() == 1, "SEMANTIC_STATUS_COUNT");

    const auto& status = value.statuses.front();
    Check(status.sequenceNumber == 3, "SEMANTIC_STATUS_SEQUENCE");
    Check(status.intersection.id == 42, "SEMANTIC_INTERSECTION_ID");
    Check(status.intersection.region == 1, "SEMANTIC_REGION");
    Check(status.packages.size() == 1, "SEMANTIC_PACKAGE_COUNT");

    const auto& package = status.packages.front();
    Check(package.requester.has_value(), "SEMANTIC_REQUESTER_PRESENT");
    Check(package.requester->stationId == 0x70000001U,
          "SEMANTIC_REQUESTER_STATION");
    Check(package.requester->requestId == 7, "SEMANTIC_REQUEST_ID");
    Check(package.requester->sequenceNumber == 5,
          "SEMANTIC_REQUEST_SEQUENCE");
    Check(package.requester->role == 3, "SEMANTIC_REQUESTER_ROLE");
    Check(package.inbound.lane == 4, "SEMANTIC_INBOUND_LANE");
    Check(package.outbound.has_value() && package.outbound->lane == 8,
          "SEMANTIC_OUTBOUND_LANE");
    Check(package.estimatedArrival.has_value()
              && package.estimatedArrival->minuteOfYear == 12346,
          "SEMANTIC_ESTIMATED_ARRIVAL");
    Check(package.durationMs == 5000, "SEMANTIC_DURATION");
    Check(package.status == ns3::SsemResponseStatus::Granted,
          "SEMANTIC_RESPONSE_STATUS");

    std::vector<std::uint8_t> truncated(encoded.bytes.begin(),
                                       encoded.bytes.begin() + 1);
    Check(!VanetzaSsemCodec::Decode(truncated).success,
          "SSEM_UPER_TRUNCATED_REJECTED");

    std::cout << "SSEM_UPER_CODEC=" << (failures == 0 ? "PASS" : "FAIL")
              << '\n';
    return failures == 0 ? 0 : 1;
}
