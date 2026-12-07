#pragma once

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

namespace ns3
{

class TxPacketBindingRegistry final
{
public:
    static constexpr std::uint64_t kNoExpiry =
        std::numeric_limits<std::uint64_t>::max();

    // Stores a binding without replacing an existing packet association.
    bool Store(
        const void* packetKey,
        TxBridgeBinding binding);

    // Stores a binding with an explicit simulation deadline and access
    // category. The category is local DCC metadata, not an identity.
    bool Store(
        const void* packetKey,
        TxBridgeBinding binding,
        std::uint64_t expiresAtSimUs,
        std::uint32_t accessCategory);

    // Returns a copy of the binding without removing it.
    TxBridgeBinding Find(const void* packetKey) const;

    // True when the stored binding has a deadline at or before nowUs.
    bool ExpiredAt(
        const void* packetKey,
        std::uint64_t nowUs) const;

    // Transfers the binding and removes the packet association.
    TxBridgeBinding Take(const void* packetKey);

    // Transfers the oldest binding of one access category.
    TxBridgeBinding TakeOldest(std::uint32_t accessCategory);

    // Number of bindings currently associated with an access category.
    std::size_t Count(std::uint32_t accessCategory) const;

    // Removes and returns all bindings whose deadline has elapsed.
    std::vector<TxBridgeBinding> PruneExpired(std::uint64_t nowUs);

    // Removes and returns the oldest bindings until at most maximumEntries
    // remain. This is the adapter-level cardinality backstop.
    std::vector<TxBridgeBinding> EvictOldest(std::size_t maximumEntries);

    // Transfers all pending bindings and clears the registry.
    std::vector<TxBridgeBinding> Drain();

    std::size_t Size() const noexcept;

private:
    struct Entry
    {
        TxBridgeBinding binding;
        std::uint64_t expiresAtSimUs = kNoExpiry;
        std::uint64_t sequence = 0;
        std::uint32_t accessCategory = 0;
    };

    // Used by the ns-3 event loop; this registry is not thread-safe.
    static const Entry* FindOldest(
        const std::unordered_map<const void*, Entry>& bindings,
        const std::uint32_t* accessCategory);

    std::unordered_map<const void*, Entry> m_bindings;
    std::uint64_t m_nextSequence = 0;
};

} // namespace ns3
