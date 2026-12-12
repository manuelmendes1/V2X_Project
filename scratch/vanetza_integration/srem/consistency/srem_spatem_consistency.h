#pragma once

#include "vanetza_integration/srem/types/srem_status.h"

namespace ns3
{

class SremSpatemConsistency
{
public:
    static SremSpatemConsistencyReport Evaluate(
        const SremStatusView& status,
        bool intersectionKnown,
        bool timingFresh,
        bool laneMappingKnown);
};

} // namespace ns3
