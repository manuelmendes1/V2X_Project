#pragma once

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"

namespace ns3
{

// The gateway and the policy must agree on the fixed protocol constants.
static_assert(kSsemBtpPort == 2008);
static_assert(kSsemItsAid == 637);

// Mirrors the SREM gateway: the protocol policy is the single source of
// BTP 2008 / AID 637 metadata and no ASN.1 field is visible here.
class SsemTransportGateway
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

    explicit SsemTransportGateway(SendFunction sendFunction)
        : m_sendFunction(std::move(sendFunction))
    {
    }

    template <typename Function>
        requires std::is_invocable_r_v<
            bool,
            Function&,
            PacketContext&,
            const BtpTxRequest&,
            const std::vector<std::uint8_t>&,
            std::shared_ptr<TxCompletion>>
    explicit SsemTransportGateway(Function&& sendFunction)
        : m_asyncSendFunction(std::forward<Function>(sendFunction))
    {
    }

    bool Send(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload) const
    {
        if (!m_sendFunction || payload.empty())
        {
            return false;
        }

        return m_sendFunction(
            context,
            MakeSsemBtpRequest(),
            payload);
    }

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
            MakeSsemBtpRequest(),
            payload,
            std::move(completion));
    }

private:
    SendFunction m_sendFunction;
    AsyncSendFunction m_asyncSendFunction;
};

} // namespace ns3
