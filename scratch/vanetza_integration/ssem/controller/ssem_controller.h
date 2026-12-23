#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/controller/ssem_decision_policy.h"
#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace ns3
{

// Composes neutral per-intersection responses into SsemMessage instances and
// owns the three independent sequences:
//   - requester.sequenceNumber echoes the SREM request sequence;
//   - SignalStatus.sequenceNumber increments when an intersection changes;
//   - ssm.sequenceNumber increments when the semantic message changes.
class SsemController
{
public:
    using UtcClock =
        std::function<SsemUtcTime(const std::chrono::microseconds&)>;

    SsemController(
        SsemRequestRegistry& registry,
        ISsemDecisionPolicy& policy,
        SsemTimingPolicy timing,
        std::uint32_t stationId,
        UtcClock utcClock = {});

    void SetTrafficSnapshot(const SsemTrafficSnapshot& snapshot);

    SsemGenerationDecision Poll(const std::chrono::microseconds& now);

    SsemGenerationDecision Poll(
        const std::chrono::microseconds& now,
        const SsemTrafficSnapshot& snapshot);

    void Tick(const std::chrono::microseconds& now);

private:
    struct IntersectionSequenceState
    {
        bool initialized{false};
        std::uint8_t sequence{0};
        std::string contentFingerprint;
    };

    void ExpireLocalContent(std::uint64_t nowUs);
    SsemUtcTime ResolveTimestamp(
        const std::chrono::microseconds& now,
        const std::vector<SsemRequestRecord>& records) const;

    SsemRequestRegistry& m_registry;
    ISsemDecisionPolicy& m_policy;
    SsemTimingPolicy m_timing;
    std::uint32_t m_stationId;
    UtcClock m_utcClock;
    SsemTrafficSnapshot m_snapshot;

    bool m_hasActiveContent{false};
    bool m_hasMessageSequence{false};
    bool m_contentExpired{false};
    std::uint8_t m_messageSequence{0};
    std::uint64_t m_lastEmissionAtSimUs{0};
    std::uint64_t m_lastContentChangeAtSimUs{0};
    std::string m_messageFingerprint;
    std::string m_expiredFingerprint;
    std::optional<SsemMessage> m_lastMessage;
    std::map<std::string, IntersectionSequenceState> m_intersectionStates;
};

} // namespace ns3
