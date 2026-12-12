#include "vanetza_integration/srem/source/srem_synthetic_source.h"

namespace ns3
{

SremSyntheticSource::SremSyntheticSource(std::vector<Event> events)
    : m_events(std::move(events))
{}

std::vector<SremRequestCommand>
SremSyntheticSource::Poll(const SremTimestamp& now)
{
    std::vector<SremRequestCommand> commands;
    while (m_next < m_events.size() &&
           m_events[m_next].at <= now)
    {
        commands.push_back(m_events[m_next].command);
        ++m_next;
    }
    return commands;
}

} // namespace ns3
