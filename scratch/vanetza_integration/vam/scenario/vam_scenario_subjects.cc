#include "vanetza_integration/vam/scenario/vam_scenario_subjects.h"

#include <cstdint>
#include <vector>

namespace ns3
{

namespace
{

using vanetza_integration::vam::VamClusterBoundingBox;
using vanetza_integration::vam::VamClusterId;
using vanetza_integration::vam::VamClusterInformation;
using vanetza_integration::vam::VamClusterProfile;

constexpr std::uint8_t kEvaluationClusterId = 7U;

VamClusterInformation MakeEvaluationClusterInformation()
{
    VamClusterInformation information;
    information.clusterId = VamClusterId{kEvaluationClusterId};
    information.boundingBox =
        VamClusterBoundingBox{5.0, 2.0};
    information.clusterCardinalitySize = 1;
    information.profiles =
        std::vector<VamClusterProfile>{VamClusterProfile::Pedestrian};
    return information;
}

} // namespace

std::vector<VamVruScenarioSubjectConfig>
MakeVamEvaluationScenarioSubjects()
{
    // Synthetic evaluation fixture only; this is not a real-world
    // station identity assignment. The ego subject is explicitly declared
    // as a cluster leader; creation still goes through the lifecycle API
    // when the SUMO person is activated at runtime.
    return {
        VamVruScenarioSubjectConfig{
            "vam-eval-ego-001",
            0x70000001U,
            true,
            VamVruScenarioSubjectConfig::VbsState::ActiveStandalone,
            VamVruScenarioSubjectClusterConfig{
                VamClusterId{kEvaluationClusterId},
                MakeEvaluationClusterInformation()
            }
        },
        VamVruScenarioSubjectConfig{
            "vam-eval-peer-001",
            0x70000002U,
            true,
            VamVruScenarioSubjectConfig::VbsState::ActiveStandalone
        }
    };
}

} // namespace ns3
