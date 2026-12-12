#include "vanetza_integration/vam/cluster/vam_cluster_operation_validation.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <set>

namespace vanetza_integration
{
namespace vam
{
namespace
{

bool Reject(std::string& error, const char* reason)
{
    error = reason;
    return false;
}

bool IsValidTime(const VamClusterOperationTime& time)
{
    if (!time.duration.has_value())
    {
        // ASN.1 unavailable (255).
        return true;
    }

    const auto milliseconds = time.duration->count();

    return milliseconds >= 250 &&
           milliseconds <= 63500 &&
           milliseconds % 250 == 0;
}

bool IsValidLeaveReason(VamClusterLeaveReason reason)
{
    switch (reason)
    {
        case VamClusterLeaveReason::NotProvided:
        case VamClusterLeaveReason::ClusterLeaderLost:
        case VamClusterLeaveReason::ClusterDisbandedByLeader:
        case VamClusterLeaveReason::OutOfClusterBoundingBox:
        case VamClusterLeaveReason::OutOfClusterSpeedRange:
        case VamClusterLeaveReason::JoiningAnotherCluster:
        case VamClusterLeaveReason::CancelledJoin:
        case VamClusterLeaveReason::FailedJoin:
        case VamClusterLeaveReason::SafetyCondition:
            return true;
    }

    return false;
}

bool IsValidBreakupReason(VamClusterBreakupReason reason)
{
    switch (reason)
    {
        case VamClusterBreakupReason::NotProvided:
        case VamClusterBreakupReason::ClusteringPurposeCompleted:
        case VamClusterBreakupReason::LeaderMovedOutOfClusterBoundingBox:
        case VamClusterBreakupReason::JoiningAnotherCluster:
        case VamClusterBreakupReason::EnteringLowRiskAreaBasedOnMaps:
        case VamClusterBreakupReason::ReceptionOfCpmContainingCluster:
            return true;
    }

    return false;
}

bool IsValidClusterProfile(VamClusterProfile profile)
{
    switch (profile)
    {
        case VamClusterProfile::Pedestrian:
        case VamClusterProfile::Bicyclist:
        case VamClusterProfile::Motorcyclist:
        case VamClusterProfile::Animal:
            return true;
    }

    return false;
}

} // namespace

bool ValidateVamClusterInformation(
    const VamClusterInformation& information,
    std::string& error)
{
    error.clear();

    if (information.clusterCardinalitySize == 0)
    {
        return Reject(
            error,
            "cluster cardinality must include at least the leader");
    }

    if (information.boundingBox.has_value())
    {
        const auto& box = *information.boundingBox;

        // StandardLength12b resolves 0.1 m units; 4095 is the reserved
        // unavailable code, so 409.4 m is the largest encodable value.
        if (!std::isfinite(box.radiusMeters) ||
            box.radiusMeters <= 0.0 ||
            box.radiusMeters > 409.4)
        {
            return Reject(
                error,
                "cluster bounding box radius is outside StandardLength12b");
        }

        if (box.heightMeters.has_value() &&
            (!std::isfinite(*box.heightMeters) ||
             *box.heightMeters < 0.0 ||
             *box.heightMeters > 409.4))
        {
            return Reject(
                error,
                "cluster bounding box height is outside StandardLength12b");
        }
    }

    if (information.profiles.has_value())
    {
        if (information.profiles->empty())
        {
            return Reject(error, "cluster profile set must not be empty");
        }

        std::set<std::uint8_t> uniqueProfiles;

        for (const auto profile : *information.profiles)
        {
            if (!IsValidClusterProfile(profile))
            {
                return Reject(error, "cluster profile is undefined");
            }

            if (!uniqueProfiles
                     .insert(static_cast<std::uint8_t>(profile))
                     .second)
            {
                return Reject(error, "cluster profile is duplicated");
            }
        }
    }

    return true;
}

bool VamClusterOperationValidation::Validate(
    const VamClusterOperation& operation,
    std::string& error)
{
    error.clear();

    if (!operation.clusterJoinInfo.has_value() &&
        !operation.clusterLeaveInfo.has_value() &&
        !operation.clusterBreakupInfo.has_value() &&
        !operation.clusterIdChangeTimeInfo.has_value())
    {
        return Reject(error, "cluster operation container is empty");
    }

    if (operation.clusterJoinInfo.has_value() &&
        !IsValidTime(operation.clusterJoinInfo->joinTime))
    {
        return Reject(error, "cluster join time is invalid");
    }

    if (operation.clusterLeaveInfo.has_value() &&
        !IsValidLeaveReason(
            operation.clusterLeaveInfo->clusterLeaveReason))
    {
        return Reject(error, "cluster leave reason is undefined");
    }

    if (operation.clusterBreakupInfo.has_value())
    {
        if (!IsValidBreakupReason(
                operation.clusterBreakupInfo->clusterBreakupReason))
        {
            return Reject(error, "cluster breakup reason is undefined");
        }

        if (!IsValidTime(operation.clusterBreakupInfo->breakupTime))
        {
            return Reject(error, "cluster breakup time is invalid");
        }
    }

    if (operation.clusterIdChangeTimeInfo.has_value() &&
        !IsValidTime(*operation.clusterIdChangeTimeInfo))
    {
        return Reject(error, "cluster ID change time is invalid");
    }

    return true;
}

} // namespace vam
} // namespace vanetza_integration
