#include "vanetza_integration/sumo_adapter/sumo_srem_request_source.h"

#include <algorithm>
#include <utility>

namespace ns3
{

SumoSremRequestSource::SumoSremRequestSource(
    std::uint32_t stationId,
    SumoSremProfile profile)
    : m_stationId(stationId),
      m_profile(std::move(profile))
{
}

bool
SumoSremRequestSource::AddDatagram(
    const SumoSremRequestDatagram& datagram,
    std::string& reason)
{
    const auto tls = m_profile.trafficLights.find(datagram.tlsId);
    if (tls == m_profile.trafficLights.end())
    {
        reason = "unknown_tls";
        ++m_rejected;
        return false;
    }

    const auto link = tls->second.links.find(datagram.linkIndex);
    if (link == tls->second.links.end())
    {
        reason = "unmapped_link";
        ++m_rejected;
        return false;
    }

    if (m_profile.roles.find(datagram.role) == m_profile.roles.end())
    {
        reason = "invalid_role";
        ++m_rejected;
        return false;
    }

    if (datagram.requestType < 1 || datagram.requestType > 3)
    {
        reason = "invalid_request_type";
        ++m_rejected;
        return false;
    }

    if (m_lastAcceptedTimestamp &&
        datagram.timestampUs <= *m_lastAcceptedTimestamp)
    {
        reason = "non_monotonic_timestamp";
        ++m_rejected;
        return false;
    }

    SremRequestCommand command{};
    command.requestorStationId = m_stationId;
    command.role = datagram.role;
    command.intent.intersection.region = tls->second.region;
    command.intent.intersection.id = tls->second.intersectionId;
    command.intent.requestType = static_cast<SremRequestType>(
        datagram.requestType);
    command.intent.inbound = {link->second.inboundLane};
    if (link->second.outboundLane)
    {
        command.intent.outbound =
            SremLaneAccess{*link->second.outboundLane};
    }
    if (datagram.etaMinute && datagram.etaSecond)
    {
        command.intent.estimatedArrival = SremUtcTime{
            *datagram.etaMinute,
            *datagram.etaSecond};
    }
    command.intent.durationMs = datagram.durationMs;
    // ETSI UTC time: minuteOfYear counts whole minutes, dSecond is the
    // millisecond remainder inside that minute (0..59999).
    const std::uint64_t totalMs = datagram.timestampUs / 1000ULL;
    command.timestamp = SremUtcTime{
        static_cast<std::uint32_t>(totalMs / 60000ULL),
        static_cast<std::uint16_t>(totalMs % 60000ULL)};

    Pending pending{
        SremTimestamp{std::chrono::microseconds(datagram.timestampUs)},
        std::move(command)};

    m_pending.push_back(std::move(pending));
    std::stable_sort(
        m_pending.begin(),
        m_pending.end(),
        [](const Pending& left, const Pending& right)
        {
            return left.at < right.at;
        });

    m_lastAcceptedTimestamp = datagram.timestampUs;
    ++m_accepted;
    reason.clear();
    return true;
}

std::vector<SremRequestCommand>
SumoSremRequestSource::Poll(const SremTimestamp& now)
{
    std::vector<SremRequestCommand> commands;

    while (!m_pending.empty() && m_pending.front().at <= now)
    {
        commands.push_back(m_pending.front().command);
        m_pending.erase(m_pending.begin());
    }

    return commands;
}

std::size_t
SumoSremRequestSource::AcceptedCount() const
{
    return m_accepted;
}

std::size_t
SumoSremRequestSource::RejectedCount() const
{
    return m_rejected;
}

} // namespace ns3
