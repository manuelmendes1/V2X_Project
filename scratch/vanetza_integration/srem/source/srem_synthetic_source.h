#pragma once

#include <vector>

#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

namespace ns3
{

class SremSyntheticSource
{
public:
    struct Event
    {
        SremTimestamp at;
        SremRequestCommand command;
    };

    explicit SremSyntheticSource(std::vector<Event> events);
    std::vector<SremRequestCommand> Poll(const SremTimestamp& now);

private:
    std::vector<Event> m_events;
    std::size_t m_next{0};
};

} // namespace ns3
