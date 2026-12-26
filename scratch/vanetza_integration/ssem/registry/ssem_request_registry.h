#pragma once

#include <chrono>
#include <cstdint>
#include <vector>

#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace ns3
{

class ISsemRequestRegistry
{
public:
    virtual ~ISsemRequestRegistry() = default;

    virtual SsemRegistryVerdict Upsert(
        const SsemRequestCommand& command,
        const SsemReceiveMetadata& metadata) = 0;

    virtual std::vector<SsemRequestRecord> Snapshot() const = 0;

    virtual void Tick(const std::chrono::microseconds& now) = 0;
};

// Per-controller request correlation store. The key is
// (region, intersectionId, requesterStationId, requestId); content changes
// require a newer request sequence under serial arithmetic modulo 128.
class SsemRequestRegistry final : public ISsemRequestRegistry
{
public:
    explicit SsemRequestRegistry(SsemTimingPolicy policy = {});

    SsemRegistryVerdict Upsert(
        const SsemRequestCommand& command,
        const SsemReceiveMetadata& metadata) override;

    std::vector<SsemRequestRecord> Snapshot() const override;

    // Updates the local lifecycle status without changing SREM arrival
    // timestamps or request-sequence correlation fields.
    bool ApplyStatus(
        const SsemRequestKey& key,
        SsemResponseStatus status);

    void Tick(const std::chrono::microseconds& now) override;

private:
    void ExpireAt(std::uint64_t nowUs);

    SsemTimingPolicy m_policy;
    std::vector<SsemRequestRecord> m_records;
};

} // namespace ns3
