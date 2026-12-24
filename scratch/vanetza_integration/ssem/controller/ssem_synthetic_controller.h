#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>

#include "vanetza_integration/ssem/controller/ssem_decision_policy.h"

namespace ns3
{

// Explicit synthetic fixture scenario. The default values match the
// versioned JSON fixture and are used only by tests and the synthetic proof;
// they are not production defaults for other controllers.
struct SsemSyntheticScenario
{
    std::optional<std::uint16_t> region{1};
    std::uint16_t intersectionId{42};
    std::uint8_t inboundLane{2};
    std::uint8_t outboundLane{10};
    std::uint16_t durationMs{8000};
    std::uint16_t publicTransportRole{10};
    std::uint16_t ambulanceRole{5};
};

// Deterministic policy for the synthetic priority scenario. It never knows
// ASN.1, BTP or SPATEM and never promotes `processing` to `granted` unless an
// explicit directive is active. Directives model explicit decisions from the
// service authority (grant, reject, maxPresence, reserviceLocked, etc.).
class SsemSyntheticController final : public ISsemDecisionPolicy
{
public:
    explicit SsemSyntheticController(
        SsemSyntheticScenario scenario = FixtureScenario());

    static SsemSyntheticScenario FixtureScenario();

    void SetDirective(
        const SsemRequestKey& key,
        SsemResponseStatus status,
        std::optional<std::uint16_t> durationMs = std::nullopt);

    void ClearDirective(const SsemRequestKey& key);
    void ClearDirectives();

    SsemPolicyDecision Decide(
        const SsemTrafficSnapshot& snapshot,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy& timing) override;

private:
    struct Directive
    {
        SsemResponseStatus status{SsemResponseStatus::Unknown};
        std::optional<std::uint16_t> durationMs;
    };

    bool AllowedRole(std::uint16_t role) const;
    std::uint8_t RolePriorityRank(std::uint16_t role) const;
    std::uint16_t GrantedDuration(
        const SsemRequestRecord& record,
        const Directive* directive,
        const SsemTimingPolicy& timing) const;

    SsemSyntheticScenario m_scenario;
    std::unordered_map<SsemRequestKey, Directive, SsemRequestKeyHash>
        m_directives;
};

} // namespace ns3
