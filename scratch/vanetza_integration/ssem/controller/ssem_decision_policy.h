#pragma once

#include <vector>

#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace ns3
{

// Decision contract consumed by SsemController. Policies operate only on
// neutral snapshots and request records; they do not know ASN.1, BTP or SUMO
// APIs and never mutate traffic-light hardware.
class ISsemDecisionPolicy
{
public:
    virtual ~ISsemDecisionPolicy() = default;

    virtual SsemPolicyDecision Decide(
        const SsemTrafficSnapshot& snapshot,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy& timing) = 0;
};

} // namespace ns3
