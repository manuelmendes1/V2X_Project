#include "vanetza_integration/context/tx_bridge/tx_packet_binding_registry.h"

#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "[PASS] " : "[FAIL] ")
              << name << '\n';

    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }

    return condition;
}

} // namespace

int main()
{
    using namespace ns3;

    bool ok = true;

    TxPacketBindingRegistry registry;

    int keyA = 1;
    int keyB = 2;
    int keyC = 3;
    int keyLegacy = 4;
    int unusedKey = 99;

    auto contextA = std::make_shared<PacketContext>();
    auto contextB = std::make_shared<PacketContext>();
    auto contextC = std::make_shared<PacketContext>();
    auto contextLegacy = std::make_shared<PacketContext>();

    // Explicit deadlines are exclusive: a binding expires only after its
    // deadline, matching Vanetza FlowControl's lifetime comparison.
    ok &= Check(
        "BINDING_A_STORED",
        registry.Store(&keyA, {contextA, nullptr}, 1000, 2));
    ok &= Check(
        "BINDING_B_STORED",
        registry.Store(&keyB, {contextB, nullptr}, 5000, 2));
    ok &= Check(
        "BINDING_C_STORED",
        registry.Store(&keyC, {contextC, nullptr}, 6000, 3));

    ok &= Check(
        "BINDING_NOT_EXPIRED_BEFORE_DEADLINE",
        !registry.ExpiredAt(&keyA, 999));
    ok &= Check(
        "BINDING_NOT_EXPIRED_AT_DEADLINE",
        !registry.ExpiredAt(&keyA, 1000));
    ok &= Check(
        "BINDING_EXPIRED_AFTER_DEADLINE",
        registry.ExpiredAt(&keyA, 1001));
    ok &= Check(
        "UNKNOWN_KEY_NEVER_EXPIRED",
        !registry.ExpiredAt(&unusedKey, 100000));

    ok &= Check(
        "ACCESS_CATEGORY_COUNT_ISOLATED",
        registry.Count(2) == 2 && registry.Count(3) == 1 &&
            registry.Count(1) == 0);

    // The oldest binding of one access category is taken first.
    const TxBridgeBinding oldest =
        registry.TakeOldest(2);
    ok &= Check(
        "TAKE_OLDEST_RETURNS_FIRST_BINDING",
        oldest.context == contextA && registry.Size() == 2);
    ok &= Check(
        "TAKE_OLDEST_RESPECTS_ACCESS_CATEGORY",
        registry.Count(2) == 1 && registry.Count(3) == 1);

    // Pruning removes only bindings whose deadline elapsed.
    const auto expired = registry.PruneExpired(5001);
    ok &= Check(
        "PRUNE_RETURNS_ONLY_EXPIRED_BINDING",
        expired.size() == 1 &&
            expired.front().context == contextB &&
            registry.Size() == 1);
    ok &= Check(
        "PRUNE_KEEPS_LIVE_BINDING",
        registry.Find(&keyC).context == contextC);

    // Legacy two-argument storage has no deadline and is never pruned.
    ok &= Check(
        "LEGACY_BINDING_STORED",
        registry.Store(&keyLegacy, {contextLegacy, nullptr}));
    ok &= Check(
        "LEGACY_BINDING_HAS_NO_DEADLINE",
        !registry.ExpiredAt(&keyLegacy, UINT64_MAX));
    ok &= Check(
        "LEGACY_BINDING_SURVIVES_PRUNE",
        registry.PruneExpired(6000).empty() &&
            registry.Size() == 2);

    // The adapter-level capacity backstop evicts oldest entries first.
    const auto evicted = registry.EvictOldest(1);
    ok &= Check(
        "EVICT_OLDEST_ENFORCES_CAPACITY",
        evicted.size() == 1 &&
            evicted.front().context == contextC &&
            registry.Size() == 1);
    ok &= Check(
        "EVICT_OLDEST_KEEPS_NEWEST",
        registry.Find(&keyLegacy).context == contextLegacy);

    const auto drained = registry.Drain();
    ok &= Check(
        "DRAIN_RETURNS_REMAINING_BINDING",
        drained.size() == 1 &&
            drained.front().context == contextLegacy &&
            registry.Size() == 0);

    std::cout << "TX_BINDING_REGISTRY_LIFETIME_PASSED=" << passed << '\n';
    std::cout << "TX_BINDING_REGISTRY_LIFETIME_FAILED=" << failed << '\n';
    std::cout << "TX_BINDING_REGISTRY_LIFETIME="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
