#pragma once

#include <cstddef>
#include <deque>
#include <utility>

#include "vanetza_integration/vam/types/vam_message.h"

namespace ns3
{

// Bounded application-facing queue for validated, neutral VAM messages.
// The application consumes messages through VanetzaRuntime::TryReceiveVam().
class VamReceptionQueue
{
public:
    static constexpr std::size_t kCapacity = 256;

    bool CanAccept() const noexcept
    {
        return m_messages.size() < kCapacity;
    }

    bool TryPush(const vanetza_integration::vam::VamMessage& message)
    {
        if (!CanAccept())
        {
            return false;
        }

        m_messages.push_back(message);
        return true;
    }

    bool TryPop(vanetza_integration::vam::VamMessage& message)
    {
        if (m_messages.empty())
        {
            return false;
        }

        message = std::move(m_messages.front());
        m_messages.pop_front();
        return true;
    }

    std::size_t Size() const noexcept
    {
        return m_messages.size();
    }

    bool Empty() const noexcept
    {
        return m_messages.empty();
    }

private:
    std::deque<vanetza_integration::vam::VamMessage> m_messages;
};

} // namespace ns3
