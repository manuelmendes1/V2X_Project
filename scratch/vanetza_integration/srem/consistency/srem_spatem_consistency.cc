#include "vanetza_integration/srem/consistency/srem_spatem_consistency.h"

namespace ns3
{

SremSpatemConsistencyReport
SremSpatemConsistency::Evaluate(
    const SremStatusView& status,
    bool intersectionKnown,
    bool timingFresh,
    bool laneMappingKnown)
{
    SremSpatemConsistencyReport report{
        intersectionKnown,
        timingFresh,
        laneMappingKnown,
        {}};

    if (!intersectionKnown)
    {
        report.warnings.push_back("intersection_not_in_spatem_map");
    }
    if (!timingFresh)
    {
        report.warnings.push_back("spatem_timing_not_fresh");
    }
    if (!laneMappingKnown)
    {
        report.warnings.push_back("lane_mapping_unknown");
    }
    if (status.outbound &&
        status.outbound->lane == status.inbound.lane)
    {
        report.warnings.push_back("inbound_outbound_lane_same");
    }
    return report;
}

} // namespace ns3
