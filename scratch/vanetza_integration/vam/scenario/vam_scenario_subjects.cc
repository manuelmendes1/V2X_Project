#include "vanetza_integration/vam/scenario/vam_scenario_subjects.h"

#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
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
MakeVamEvaluationScenarioSubjects(std::size_t count)
{
    // Synthetic evaluation fixture only; these are test identities, not
    // real-world assignments. The first subject is the cluster leader;
    // creation still goes through the lifecycle API at runtime.
    std::vector<VamVruScenarioSubjectConfig> subjects;
    subjects.reserve(count);

    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t stationId =
            0x70000000U + static_cast<std::uint32_t>(i + 1U);

        if (i == 0)
        {
            subjects.push_back(VamVruScenarioSubjectConfig{
                "vam-eval-ego-001",
                stationId,
                true,
                VamVruScenarioSubjectConfig::VbsState::ActiveStandalone,
                VamVruScenarioSubjectClusterConfig{
                    VamClusterId{kEvaluationClusterId},
                    MakeEvaluationClusterInformation()
                }
            });
            continue;
        }

        std::ostringstream personId;
        personId << "vam-eval-peer-" << std::setw(3) << std::setfill('0')
                 << i;
        subjects.push_back(VamVruScenarioSubjectConfig{
            personId.str(),
            stationId,
            true,
            VamVruScenarioSubjectConfig::VbsState::ActiveStandalone
        });
    }

    return subjects;
}

std::vector<VamVruScenarioSubjectConfig>
MakeVamEvaluationScenarioSubjects()
{
    return MakeVamEvaluationScenarioSubjects(2);
}

} // namespace ns3
