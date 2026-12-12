#pragma once

#include <functional>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"

namespace ns3
{

class SremTransportGateway
{
public:
    using SendFunction = std::function<bool(
        PacketContext&, const BtpTxRequest&, const std::vector<std::uint8_t>&)>;

    explicit SremTransportGateway(SendFunction sendFunction)
        : m_sendFunction(std::move(sendFunction))
    {}

    bool Send(PacketContext& context,
              const std::vector<std::uint8_t>& payload) const
    {
        if (!m_sendFunction)
        {
            return false;
        }
        return m_sendFunction(context, MakeSremBtpRequest(), payload);
    }

private:
    SendFunction m_sendFunction;
};

} // namespace ns3
