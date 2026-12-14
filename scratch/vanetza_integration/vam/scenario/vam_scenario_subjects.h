#pragma once

#include <cstddef>
#include <vector>

#include "vanetza_integration/context/simulation_controller/simulation_controller.h"

namespace ns3
{

// Returns the explicitly declared synthetic VAM evaluation subjects.
// The returned identity is a test identity, not a real-world assignment.
std::vector<VamVruScenarioSubjectConfig>
MakeVamEvaluationScenarioSubjects();

// Returns `count` deterministic synthetic subjects for congestion runs.
// The first subject is the cluster leader; the remaining subjects are
// individual VRUs. No identity is derived from SUMO or ns-3 IDs.
std::vector<VamVruScenarioSubjectConfig>
MakeVamEvaluationScenarioSubjects(std::size_t count);

} // namespace ns3
