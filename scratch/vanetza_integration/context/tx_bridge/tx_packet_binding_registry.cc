#include "tx_packet_binding_registry.h"

#include <utility>

namespace ns3
{

const TxPacketBindingRegistry::Entry*
TxPacketBindingRegistry::FindOldest(
    const std::unordered_map<const void*, Entry>& bindings,
    const std::uint32_t* accessCategory)
{
    const TxPacketBindingRegistry::Entry* oldest = nullptr;

    for (const auto& [key, entry] : bindings)
    {
        (void)key;

        if (accessCategory != nullptr &&
            entry.accessCategory != *accessCategory)
        {
            continue;
        }

        if (oldest == nullptr ||
            entry.sequence < oldest->sequence)
        {
            oldest = &entry;
        }
    }

    return oldest;
}

bool
TxPacketBindingRegistry::Store(
    const void* packetKey,
    TxBridgeBinding binding)
{
    return Store(
        packetKey,
        std::move(binding),
        kNoExpiry,
        0);
}

bool
TxPacketBindingRegistry::Store(
    const void* packetKey,
    TxBridgeBinding binding,
    std::uint64_t expiresAtSimUs,
    std::uint32_t accessCategory)
{
    if (packetKey == nullptr)
    {
        return false;
    }

    Entry entry{};
    entry.binding = std::move(binding);
    entry.expiresAtSimUs = expiresAtSimUs;
    entry.sequence = m_nextSequence++;
    entry.accessCategory = accessCategory;

    return m_bindings.emplace(
        packetKey,
        std::move(entry)).second;
}

TxBridgeBinding
TxPacketBindingRegistry::Find(const void* packetKey) const
{
    if (packetKey == nullptr)
    {
        return {};
    }

    const auto it = m_bindings.find(packetKey);

    if (it == m_bindings.end())
    {
        return {};
    }

    return it->second.binding;
}

bool
TxPacketBindingRegistry::ExpiredAt(
    const void* packetKey,
    std::uint64_t nowUs) const
{
    if (packetKey == nullptr)
    {
        return false;
    }

    const auto it = m_bindings.find(packetKey);

    // Match Vanetza FlowControl: a packet expires only once its deadline is
    // strictly in the past, not at the exact deadline instant.
    return it != m_bindings.end() &&
        it->second.expiresAtSimUs < nowUs;
}

TxBridgeBinding
TxPacketBindingRegistry::Take(const void* packetKey)
{
    if (packetKey == nullptr)
    {
        return {};
    }

    const auto it = m_bindings.find(packetKey);

    if (it == m_bindings.end())
    {
        return {};
    }

    TxBridgeBinding binding = std::move(it->second.binding);
    m_bindings.erase(it);

    return binding;
}

TxBridgeBinding
TxPacketBindingRegistry::TakeOldest(std::uint32_t accessCategory)
{
    const auto* oldest =
        FindOldest(m_bindings, &accessCategory);

    if (oldest == nullptr)
    {
        return {};
    }

    for (auto it = m_bindings.begin();
         it != m_bindings.end();
         ++it)
    {
        if (&it->second != oldest)
        {
            continue;
        }

        TxBridgeBinding binding =
            std::move(it->second.binding);
        m_bindings.erase(it);

        return binding;
    }

    return {};
}

std::size_t
TxPacketBindingRegistry::Count(
    std::uint32_t accessCategory) const
{
    std::size_t count = 0;

    for (const auto& [key, entry] : m_bindings)
    {
        (void)key;

        if (entry.accessCategory == accessCategory)
        {
            ++count;
        }
    }

    return count;
}

std::vector<TxBridgeBinding>
TxPacketBindingRegistry::PruneExpired(std::uint64_t nowUs)
{
    std::vector<TxBridgeBinding> expired;

    for (auto it = m_bindings.begin();
         it != m_bindings.end();)
    {
        if (it->second.expiresAtSimUs < nowUs)
        {
            expired.push_back(
                std::move(it->second.binding));
            it = m_bindings.erase(it);
        }
        else
        {
            ++it;
        }
    }

    return expired;
}

std::vector<TxBridgeBinding>
TxPacketBindingRegistry::EvictOldest(
    std::size_t maximumEntries)
{
    std::vector<TxBridgeBinding> evicted;

    while (m_bindings.size() > maximumEntries)
    {
        const auto* oldest =
            FindOldest(m_bindings, nullptr);

        if (oldest == nullptr)
        {
            break;
        }

        bool removed = false;

        for (auto it = m_bindings.begin();
             it != m_bindings.end();
             ++it)
        {
            if (&it->second != oldest)
            {
                continue;
            }

            evicted.push_back(
                std::move(it->second.binding));
            m_bindings.erase(it);
            removed = true;
            break;
        }

        if (!removed)
        {
            break;
        }
    }

    return evicted;
}

std::vector<TxBridgeBinding>
TxPacketBindingRegistry::Drain()
{
    std::vector<TxBridgeBinding> drained;
    drained.reserve(m_bindings.size());

    for (auto& entry : m_bindings)
    {
        drained.push_back(std::move(entry.second.binding));
    }

    m_bindings.clear();
    return drained;
}

std::size_t
TxPacketBindingRegistry::Size() const noexcept
{
    return m_bindings.size();
}

} // namespace ns3
