#include "vanetza_integration/srem/source/srem_synthetic_source.h"

#include <algorithm>
#include <utility>

namespace ns3
{

SremSyntheticSource::SremSyntheticSource(std::vector<Event> events)
    : m_events(std::move(events))
{
    // Stable ordering preserves input order for equal timestamps.
    std::stable_sort(
        m_events.begin(),
        m_events.end(),
        [](const Event& lhs, const Event& rhs)
        {
            return lhs.at < rhs.at;
        });
}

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
