#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "vanetza_integration/sumo_adapter/sumo_srem_request_parser.h"
#include "vanetza_integration/sumo_adapter/sumo_srem_request_source.h"

namespace
{
unsigned passed = 0;
unsigned failed = 0;

void Check(const char* name, bool result)
{
    std::cout << (result ? "[PASS] " : "[FAIL] ") << name << '\n';
    result ? ++passed : ++failed;
}

ns3::SumoSremProfile MakeProfile()
{
    ns3::SumoSremTrafficLightProfile tls;
    tls.intersectionId = 42;
    tls.region = 1;
    tls.links[2] = ns3::SumoSremLinkMapping{2, 10};

    ns3::SumoSremProfile profile;
    profile.trafficLights["tls_1"] = tls;
    profile.roles = {2, 5, 10};
    return profile;
}

bool CheckParseValid()
{
    const auto datagram = ns3::SumoSremRequestParser::Parse(
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,1,10000,30000,5000");

    return datagram &&
           datagram->timestampUs == 1500000 &&
           datagram->tlsId == "tls_1" &&
           datagram->linkIndex == 2 &&
           datagram->role == 10 &&
           datagram->requestType == 1 &&
           datagram->etaMinute && *datagram->etaMinute == 10000 &&
           datagram->etaSecond && *datagram->etaSecond == 30000 &&
           datagram->durationMs && *datagram->durationMs == 5000;
}

bool CheckParseAllowsZeroBasedLinkIndex()
{
    const auto datagram = ns3::SumoSremRequestParser::Parse(
        "SUMO_SREM_REQUEST,1500000,tls_1,0,10,1,,,5000");

    return datagram && datagram->linkIndex == 0;
}

bool CheckParseRejectsMalformed()
{
    const char* invalid[] = {
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,1,10000,30000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,1,10000,30000,5000,extra",
        "SUMO_SREM_REQUEST,-1,tls_1,2,10,1,,,5000",
        "SUMO_SREM_REQUEST,1500000,,2,10,1,,,5000",
        "SUMO_SREM_REQUEST,1500000,tls,256,10,1,,,5000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,99999,1,,,5000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,0,,,5000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,4,,,5000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,1,10000,,5000",
        "SUMO_SREM_REQUEST,1500000,tls_1,2,10,1,10000,30000,65536",
        "SREM_REQUEST,1500000,tls_1,2,10,1,,,5000",
    };

    for (const char* message : invalid)
    {
        if (ns3::SumoSremRequestParser::Parse(message))
        {
            return false;
        }
    }
    return true;
}

ns3::SumoSremRequestDatagram MakeDatagram(
    std::uint64_t timestampUs,
    std::uint32_t linkIndex = 2,
    std::uint16_t role = 10)
{
    ns3::SumoSremRequestDatagram datagram;
    datagram.timestampUs = timestampUs;
    datagram.tlsId = "tls_1";
    datagram.linkIndex = linkIndex;
    datagram.role = role;
    datagram.requestType = 1;
    datagram.etaMinute = 10000;
    datagram.etaSecond = 30000;
    datagram.durationMs = 5000;
    return datagram;
}

bool CheckSourceEmitsAuthorityIdentity()
{
    ns3::SumoSremRequestSource source(4711, MakeProfile());
    std::string reason;

    if (!source.AddDatagram(MakeDatagram(1500000), reason) ||
        !reason.empty() ||
        source.AcceptedCount() != 1 ||
        source.RejectedCount() != 0)
    {
        return false;
    }

    const auto early = source.Poll(std::chrono::microseconds(1499999));
    if (!early.empty())
    {
        return false;
    }

    const auto commands =
        source.Poll(std::chrono::microseconds(1500000));
    if (commands.size() != 1)
    {
        return false;
    }

    const auto& command = commands[0];
    return command.requestorStationId == 4711 &&
           command.role == 10 &&
           command.intent.intersection.id == 42 &&
           command.intent.intersection.region &&
           *command.intent.intersection.region == 1 &&
           command.intent.inbound.lane == 2 &&
           command.intent.outbound && command.intent.outbound->lane == 10 &&
           command.intent.requestType ==
               ns3::SremRequestType::PriorityRequest &&
           command.intent.estimatedArrival &&
           command.intent.estimatedArrival->minuteOfYear == 10000 &&
           command.intent.durationMs && *command.intent.durationMs == 5000;
}

bool CheckSourceTimestampConversion()
{
    ns3::SumoSremRequestSource source(4711, MakeProfile());
    std::string reason;

    if (!source.AddDatagram(MakeDatagram(1500000), reason))
    {
        return false;
    }

    const auto commands =
        source.Poll(std::chrono::microseconds(1500000));

    if (commands.size() != 1)
    {
        return false;
    }

    const auto& timestamp = commands[0].timestamp;

    // 1,500,000 microseconds = 1,500 milliseconds.
    // That is minute 0, dSecond 1,500.
    return timestamp.minuteOfYear == 0 &&
           timestamp.dSecond == 1500;
}

bool CheckSourceRejectsUnmappedInputs()
{
    struct Case
    {
        ns3::SumoSremRequestDatagram datagram;
        const char* reason;
    };

    auto unknownTls = MakeDatagram(100000);
    unknownTls.tlsId = "unknown";
    auto unmappedLink = MakeDatagram(100000, 9);
    auto invalidRole = MakeDatagram(100000, 2, 999);

    const std::vector<Case> cases{
        {unknownTls, "unknown_tls"},
        {unmappedLink, "unmapped_link"},
        {invalidRole, "invalid_role"},
    };

    for (const auto& item : cases)
    {
        ns3::SumoSremRequestSource source(4711, MakeProfile());
        std::string reason;
        if (source.AddDatagram(item.datagram, reason) ||
            reason != item.reason ||
            !source.Poll(std::chrono::microseconds(200000)).empty())
        {
            return false;
        }
    }
    return true;
}

bool CheckSourceRejectsNonMonotonicTimestamp()
{
    ns3::SumoSremRequestSource source(4711, MakeProfile());
    std::string reason;

    if (!source.AddDatagram(MakeDatagram(200000), reason))
    {
        return false;
    }
    if (source.AddDatagram(MakeDatagram(200000), reason) ||
        reason != "non_monotonic_timestamp")
    {
        return false;
    }
    if (source.AddDatagram(MakeDatagram(100000), reason) ||
        source.AcceptedCount() != 1)
    {
        return false;
    }
    return true;
}

bool CheckSourceRejectsInvalidRequestType()
{
    auto datagram = MakeDatagram(100000);
    datagram.requestType = 9;

    ns3::SumoSremRequestSource source(4711, MakeProfile());
    std::string reason;

    if (source.AddDatagram(datagram, reason))
    {
        return false;
    }

    if (reason != "invalid_request_type" ||
        source.AcceptedCount() != 0 ||
        source.RejectedCount() != 1)
    {
        return false;
    }

    const auto commands =
        source.Poll(std::chrono::microseconds(200000));

    return commands.empty();
}

} // namespace

int main()
{
    Check("valid_datagram_parsed", CheckParseValid());
    Check("zero_based_link_index_accepted",
          CheckParseAllowsZeroBasedLinkIndex());
    Check("malformed_datagrams_rejected", CheckParseRejectsMalformed());
    Check("source_uses_authority_station_identity",
          CheckSourceEmitsAuthorityIdentity());
    Check("source_timestamp_conversion",
          CheckSourceTimestampConversion());
    Check("source_rejects_unmapped_inputs",
          CheckSourceRejectsUnmappedInputs());
    Check("source_rejects_non_monotonic_timestamp",
          CheckSourceRejectsNonMonotonicTimestamp());
    Check("invalid_request_type_never_emitted",
          CheckSourceRejectsInvalidRequestType());

    std::cout << "SREM_SUMO_SOURCE_CASES=" << passed + failed << '\n';
    std::cout << "SREM_SUMO_SOURCE_PASSED=" << passed << '\n';
    std::cout << "SREM_SUMO_SOURCE_FAILED=" << failed << '\n';
    std::cout << "SREM_SUMO_SOURCE_TESTS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';
    return failed == 0 ? 0 : 1;
}
