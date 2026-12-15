#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"

namespace ns3
{

class SremTransportGateway
{
public:
    using SendFunction = std::function<bool(
        PacketContext&,
        const BtpTxRequest&,
        const std::vector<std::uint8_t>&)>;

    using AsyncSendFunction = std::function<bool(
        PacketContext&,
        const BtpTxRequest&,
        const std::vector<std::uint8_t>&,
        std::shared_ptr<TxCompletion>)>;

    // Preserve the original synchronous gateway API.
    explicit SremTransportGateway(SendFunction sendFunction)
        : m_sendFunction(std::move(sendFunction))
    {
    }

    // Select the asynchronous constructor only for a four-argument callback.
    // The constraint also keeps SremTransportGateway({}) unambiguous.
    template <typename Function>
        requires std::is_invocable_r_v<
            bool,
            Function&,
            PacketContext&,
            const BtpTxRequest&,
            const std::vector<std::uint8_t>&,
            std::shared_ptr<TxCompletion>>
    explicit SremTransportGateway(Function&& sendFunction)
        : m_asyncSendFunction(std::forward<Function>(sendFunction))
    {
    }

    bool Send(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload) const
    {
        if (!m_sendFunction)
        {
            return false;
        }

        return m_sendFunction(
            context,
            MakeSremBtpRequest(),
            payload);
    }

    // true transfers terminal completion responsibility to the transport.
    // The transport may complete inline or retain the handle for DCC/Access.
    // false leaves failure resolution with the caller.
    bool Submit(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload,
        std::shared_ptr<TxCompletion> completion) const
    {
        if (!m_asyncSendFunction || payload.empty() || !completion)
        {
            return false;
        }

        return m_asyncSendFunction(
            context,
            MakeSremBtpRequest(),
            payload,
            std::move(completion));
    }

private:
    SendFunction m_sendFunction;
    AsyncSendFunction m_asyncSendFunction;
};

} // namespace ns3
