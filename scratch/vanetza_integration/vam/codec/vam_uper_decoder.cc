#include "vanetza_integration/vam/codec/vam_uper_decoder.h"

#include <vanetza/asn1/vam.hpp>
#include <vanetza/asn1/its/r2/AccelerationConfidence.h>
#include <vanetza/asn1/its/r2/AltitudeConfidence.h>
#include <vanetza/asn1/its/r2/AltitudeValue.h>
#include <vanetza/asn1/its/r2/ClusterBreakupInfo.h>
#include <vanetza/asn1/its/r2/ClusterJoinInfo.h>
#include <vanetza/asn1/its/r2/ClusterLeaveInfo.h>
#include <vanetza/asn1/its/r2/DeltaTimeQuarterSecond.h>
#include <vanetza/asn1/its/r2/GenerationDeltaTime.h>
#include <vanetza/asn1/its/r2/HeadingValue.h>
#include <vanetza/asn1/its/r2/Latitude.h>
#include <vanetza/asn1/its/r2/Longitude.h>
#include <vanetza/asn1/its/r2/LongitudinalAccelerationValue.h>
#include <vanetza/asn1/its/r2/MessageId.h>
#include <vanetza/asn1/its/r2/Shape.h>
#include <vanetza/asn1/its/r2/SpeedValue.h>
#include <vanetza/asn1/its/r2/TrafficParticipantType.h>
#include <vanetza/asn1/its/r2/VruClusterInformationContainer.h>
#include <vanetza/asn1/its/r2/VruClusterOperationContainer.h>
#include <vanetza/asn1/its/r2/VruProfileAndSubprofile.h>
#include <vanetza/asn1/its/r2/VruSubProfilePedestrian.h>
#include <vanetza/asn1/its/r2/Wgs84AngleValue.h>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <utility>

extern "C"
{
#include <vanetza/asn1/support/asn_application.h>
#include <vanetza/asn1/support/asn_internal.h>
#include <vanetza/asn1/support/constr_TYPE.h>
}

namespace vanetza_integration
{
namespace vam
{
namespace
{

using AsnRoot = Vanetza_ITS2_VAM_t;

constexpr long kVamProtocolVersion = 3;
constexpr std::int64_t kGenerationDeltaModulus = 65536;
constexpr std::int64_t kGeodeticScale = 10000000LL;
constexpr std::int64_t kAltitudeScale = 100LL;
constexpr std::int64_t kSpeedScale = 100LL;
constexpr std::int64_t kAccelerationScale = 10LL;
constexpr std::int64_t kHeadingScale = 10LL;

void
FreeAsnRoot(AsnRoot* root)
{
    if (root)
    {
        ASN_STRUCT_FREE(asn_DEF_Vanetza_ITS2_VAM, root);
    }
}

VamUperDecodeResult
Reject(std::string error)
{
    VamUperDecodeResult result;
    result.error = std::move(error);
    return result;
}

bool
DecodeReferencePosition(
    const Vanetza_ITS2_ReferencePositionWithConfidence_t& source,
    VamReferencePosition& target,
    std::string& error)
{
    if (source.latitude == Vanetza_ITS2_Latitude_unavailable ||
        source.longitude == Vanetza_ITS2_Longitude_unavailable)
    {
        error = "VAM reference position is unavailable";
        return false;
    }

    if (source.latitude < -900000000L ||
        source.latitude > 900000000L)
    {
        error = "VAM latitude uses an unsupported reserved value";
        return false;
    }

    if (source.longitude <= -1800000000L ||
        source.longitude > 1800000000L)
    {
        error = "VAM longitude uses an unsupported reserved value";
        return false;
    }

    target.latitudeDeg =
        static_cast<double>(source.latitude) /
        static_cast<double>(kGeodeticScale);

    target.longitudeDeg =
        static_cast<double>(source.longitude) /
        static_cast<double>(kGeodeticScale);

    const long altitude = source.altitude.altitudeValue;

    if (altitude == Vanetza_ITS2_AltitudeValue_unavailable)
    {
        target.altitudeMeters.reset();
    }
    else if (altitude <= Vanetza_ITS2_AltitudeValue_negativeOutOfRange ||
             altitude >= Vanetza_ITS2_AltitudeValue_postiveOutOfRange)
    {
        error = "VAM altitude uses a reserved out-of-range value";
        return false;
    }
    else
    {
        target.altitudeMeters =
            static_cast<double>(altitude) /
            static_cast<double>(kAltitudeScale);
    }

    error.clear();
    return true;
}

bool
DecodeHeading(
    const Vanetza_ITS2_Wgs84Angle_t& source,
    VamHighFrequencyState& target,
    std::string& error)
{
    const long value = source.value;

    if (value == Vanetza_ITS2_Wgs84AngleValue_unavailable)
    {
        target.headingDeg.reset();
        return true;
    }

    if (value < 0 ||
        value >= Vanetza_ITS2_Wgs84AngleValue_doNotUse)
    {
        error = "VAM heading uses an unsupported reserved value";
        return false;
    }

    target.headingDeg =
        static_cast<double>(value) /
        static_cast<double>(kHeadingScale);
    return true;
}

bool
DecodeSpeed(
    const Vanetza_ITS2_Speed_t& source,
    VamHighFrequencyState& target,
    std::string& error)
{
    const long value = source.speedValue;

    if (value == Vanetza_ITS2_SpeedValue_unavailable)
    {
        target.speedMps.reset();
        return true;
    }

    if (value < 0 || value >= Vanetza_ITS2_SpeedValue_outOfRange)
    {
        error = "VAM speed uses an unsupported reserved value";
        return false;
    }

    target.speedMps =
        static_cast<double>(value) /
        static_cast<double>(kSpeedScale);
    return true;
}

bool
DecodeLongitudinalAcceleration(
    const Vanetza_ITS2_LongitudinalAcceleration_t& source,
    VamHighFrequencyState& target,
    std::string& error)
{
    const long value = source.longitudinalAccelerationValue;

    if (value ==
        Vanetza_ITS2_LongitudinalAccelerationValue_unavailable)
    {
        target.longitudinalAccelerationMps2.reset();
        return true;
    }

    if (value <=
            Vanetza_ITS2_LongitudinalAccelerationValue_negativeOutOfRange ||
        value >=
            Vanetza_ITS2_LongitudinalAccelerationValue_positiveOutOfRange)
    {
        error = "VAM longitudinal acceleration uses an unsupported reserved value";
        return false;
    }

    target.longitudinalAccelerationMps2 =
        static_cast<double>(value) /
        static_cast<double>(kAccelerationScale);
    return true;
}

bool
DecodeLowFrequencyContainer(
    const Vanetza_ITS2_VamParameters_t& parameters,
    VamSemanticData& target,
    std::string& error)
{
    const auto* container = parameters.vruLowFrequencyContainer;

    if (container == nullptr)
    {
        target.lowFrequencyAttributes.reset();
        return true;
    }

    if (container->profileAndSubprofile.present !=
        Vanetza_ITS2_VruProfileAndSubprofile_PR_pedestrian)
    {
        error = "VAM low-frequency profile is outside Profile 1";
        return false;
    }

    const long subProfile =
        container->profileAndSubprofile.choice.pedestrian;

    std::string label;

    switch (subProfile)
    {
    case Vanetza_ITS2_VruSubProfilePedestrian_unavailable:
        label = "unavailable";
        break;
    case Vanetza_ITS2_VruSubProfilePedestrian_ordinary_pedestrian:
        label = "ordinary_pedestrian";
        break;
    case Vanetza_ITS2_VruSubProfilePedestrian_road_worker:
        label = "road_worker";
        break;
    case Vanetza_ITS2_VruSubProfilePedestrian_first_responder:
        label = "first_responder";
        break;
    default:
        error = "VAM pedestrian sub-profile uses an unsupported value";
        return false;
    }

    target.lowFrequencyAttributes =
        VamLowFrequencyAttributes{label};
    return true;
}

bool
DecodeClusterLength(
    long value,
    const char* name,
    double& meters,
    std::string& error)
{
    // 4095 is the reserved unavailable code of StandardLength12b.
    if (value < 0 || value > 4094)
    {
        error = std::string(name) + " uses a reserved or invalid code";
        return false;
    }

    meters = static_cast<double>(value) / 10.0;
    error.clear();
    return true;
}

bool
DecodeClusterOperationTime(
    long value,
    VamClusterOperationTime& target,
    std::string& error)
{
    if (value == Vanetza_ITS2_DeltaTimeQuarterSecond_unavailable)
    {
        target.duration.reset();
        return true;
    }

    if (value <= 0 || value >= 255)
    {
        error = "VAM cluster operation time is outside the available range";
        return false;
    }

    target.duration =
        std::chrono::milliseconds{
            static_cast<std::int64_t>(value) * 250};
    return true;
}

bool
DecodeClusterLeaveReason(
    long value,
    VamClusterLeaveReason& reason,
    std::string& error)
{
    switch (value)
    {
    case Vanetza_ITS2_ClusterLeaveReason_notProvided:
        reason = VamClusterLeaveReason::NotProvided;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_clusterLeaderLost:
        reason = VamClusterLeaveReason::ClusterLeaderLost;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_clusterDisbandedByLeader:
        reason = VamClusterLeaveReason::ClusterDisbandedByLeader;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_outOfClusterBoundingBox:
        reason = VamClusterLeaveReason::OutOfClusterBoundingBox;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_outOfClusterSpeedRange:
        reason = VamClusterLeaveReason::OutOfClusterSpeedRange;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_joiningAnotherCluster:
        reason = VamClusterLeaveReason::JoiningAnotherCluster;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_cancelledJoin:
        reason = VamClusterLeaveReason::CancelledJoin;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_failedJoin:
        reason = VamClusterLeaveReason::FailedJoin;
        return true;
    case Vanetza_ITS2_ClusterLeaveReason_safetyCondition:
        reason = VamClusterLeaveReason::SafetyCondition;
        return true;
    default:
        error = "VAM cluster leave reason uses an undefined code";
        return false;
    }
}

bool
DecodeClusterBreakupReason(
    long value,
    VamClusterBreakupReason& reason,
    std::string& error)
{
    switch (value)
    {
    case Vanetza_ITS2_ClusterBreakupReason_notProvided:
        reason = VamClusterBreakupReason::NotProvided;
        return true;
    case Vanetza_ITS2_ClusterBreakupReason_clusteringPurposeCompleted:
        reason = VamClusterBreakupReason::ClusteringPurposeCompleted;
        return true;
    case Vanetza_ITS2_ClusterBreakupReason_leaderMovedOutOfClusterBoundingBox:
        reason = VamClusterBreakupReason::LeaderMovedOutOfClusterBoundingBox;
        return true;
    case Vanetza_ITS2_ClusterBreakupReason_joiningAnotherCluster:
        reason = VamClusterBreakupReason::JoiningAnotherCluster;
        return true;
    case Vanetza_ITS2_ClusterBreakupReason_enteringLowRiskAreaBasedOnMaps:
        reason = VamClusterBreakupReason::EnteringLowRiskAreaBasedOnMaps;
        return true;
    case Vanetza_ITS2_ClusterBreakupReason_receptionOfCpmContainingCluster:
        reason = VamClusterBreakupReason::ReceptionOfCpmContainingCluster;
        return true;
    default:
        error = "VAM cluster breakup reason uses an undefined code";
        return false;
    }
}

bool
DecodeClusterInformation(
    const Vanetza_ITS2_VamParameters_t& parameters,
    VamSemanticData& target,
    std::string& error)
{
    const auto* container = parameters.vruClusterInformationContainer;

    if (container == nullptr)
    {
        target.clusterInformation.reset();
        return true;
    }

    const auto& source = container->vruClusterInformation;
    VamClusterInformation information{};

    if (source.clusterId != nullptr)
    {
        if (*source.clusterId < 0 || *source.clusterId > 255)
        {
            error = "VAM cluster identifier is outside Identifier1B";
            return false;
        }

        information.clusterId =
            VamClusterId{
                static_cast<std::uint8_t>(*source.clusterId)};
    }

    if (source.clusterBoundingBoxShape != nullptr)
    {
        const auto& shape = *source.clusterBoundingBoxShape;

        if (shape.present != Vanetza_ITS2_Shape_PR_circular)
        {
            // The neutral model only represents a circular cluster
            // bounding box; other shapes must not be silently dropped.
            error =
                "VAM cluster bounding box shape is outside the supported circular model";
            return false;
        }

        VamClusterBoundingBox box{};

        if (!DecodeClusterLength(
                shape.choice.circular.radius,
                "VAM cluster bounding box radius",
                box.radiusMeters,
                error))
        {
            return false;
        }

        if (shape.choice.circular.height != nullptr)
        {
            double height = 0.0;

            if (!DecodeClusterLength(
                    *shape.choice.circular.height,
                    "VAM cluster bounding box height",
                    height,
                    error))
            {
                return false;
            }

            box.heightMeters = height;
        }

        information.boundingBox = box;
    }

    if (source.clusterCardinalitySize < 1 ||
        source.clusterCardinalitySize > 255)
    {
        error = "VAM cluster cardinality is outside CardinalNumber1B";
        return false;
    }

    information.clusterCardinalitySize =
        static_cast<std::uint8_t>(source.clusterCardinalitySize);

    if (source.clusterProfiles != nullptr)
    {
        const auto& profiles = *source.clusterProfiles;

        if (profiles.size != 1 || profiles.bits_unused != 4)
        {
            error = "VAM cluster profiles are not the fixed four-bit set";
            return false;
        }

        if ((profiles.buf[0] & 0x0FU) != 0U)
        {
            error = "VAM cluster profiles set bits outside the defined profiles";
            return false;
        }

        std::vector<VamClusterProfile> decodedProfiles;

        for (unsigned bit = 0; bit < 4; ++bit)
        {
            if ((profiles.buf[0] & (0x80U >> bit)) != 0U)
            {
                decodedProfiles.push_back(
                    static_cast<VamClusterProfile>(bit));
            }
        }

        if (decodedProfiles.empty())
        {
            error = "VAM cluster profile set is empty";
            return false;
        }

        information.profiles = std::move(decodedProfiles);
    }

    target.clusterInformation = std::move(information);
    error.clear();
    return true;
}

bool
DecodeClusterOperation(
    const Vanetza_ITS2_VamParameters_t& parameters,
    VamSemanticData& target,
    std::string& error)
{
    const auto* container = parameters.vruClusterOperationContainer;

    if (container == nullptr)
    {
        target.clusterOperation.reset();
        return true;
    }

    VamClusterOperation operation{};

    if (container->clusterJoinInfo != nullptr)
    {
        const auto& join = *container->clusterJoinInfo;

        if (join.clusterId < 0 || join.clusterId > 255)
        {
            error = "VAM cluster join identifier is outside Identifier1B";
            return false;
        }

        VamClusterJoinInfo decoded{};
        decoded.clusterId =
            VamClusterId{static_cast<std::uint8_t>(join.clusterId)};

        if (!DecodeClusterOperationTime(
                join.joinTime, decoded.joinTime, error))
        {
            return false;
        }

        operation.clusterJoinInfo = decoded;
    }

    if (container->clusterLeaveInfo != nullptr)
    {
        const auto& leave = *container->clusterLeaveInfo;

        if (leave.clusterId < 0 || leave.clusterId > 255)
        {
            error = "VAM cluster leave identifier is outside Identifier1B";
            return false;
        }

        VamClusterLeaveInfo decoded{};
        decoded.clusterId =
            VamClusterId{static_cast<std::uint8_t>(leave.clusterId)};

        if (!DecodeClusterLeaveReason(
                leave.clusterLeaveReason,
                decoded.clusterLeaveReason,
                error))
        {
            return false;
        }

        operation.clusterLeaveInfo = decoded;
    }

    if (container->clusterBreakupInfo != nullptr)
    {
        const auto& breakup = *container->clusterBreakupInfo;

        VamClusterBreakupInfo decoded{};

        if (!DecodeClusterBreakupReason(
                breakup.clusterBreakupReason,
                decoded.clusterBreakupReason,
                error))
        {
            return false;
        }

        if (!DecodeClusterOperationTime(
                breakup.breakupTime, decoded.breakupTime, error))
        {
            return false;
        }

        operation.clusterBreakupInfo = decoded;
    }

    if (container->clusterIdChangeTimeInfo != nullptr)
    {
        VamClusterOperationTime decoded{};

        if (!DecodeClusterOperationTime(
                *container->clusterIdChangeTimeInfo,
                decoded,
                error))
        {
            return false;
        }

        operation.clusterIdChangeTimeInfo = decoded;
    }

    if (!operation.clusterJoinInfo.has_value() &&
        !operation.clusterLeaveInfo.has_value() &&
        !operation.clusterBreakupInfo.has_value() &&
        !operation.clusterIdChangeTimeInfo.has_value())
    {
        error = "VAM cluster operation container is empty";
        return false;
    }

    target.clusterOperation = std::move(operation);
    error.clear();
    return true;
}

std::int64_t
RecoverAbsoluteGenerationTimeMs(
    long generationDeltaTime,
    std::int64_t itsNowMs)
{
    const std::int64_t delta =
        static_cast<std::int64_t>(generationDeltaTime);

    const std::int64_t base =
        itsNowMs - (itsNowMs % kGenerationDeltaModulus);

    const std::int64_t candidates[3] = {
        base + delta,
        base + delta - kGenerationDeltaModulus,
        base + delta + kGenerationDeltaModulus
    };

    std::int64_t best = candidates[0];
    std::int64_t bestDistance =
        std::llabs(candidates[0] - itsNowMs);

    for (int index = 1; index < 3; ++index)
    {
        const std::int64_t distance =
            std::llabs(candidates[index] - itsNowMs);

        if (distance < bestDistance)
        {
            best = candidates[index];
            bestDistance = distance;
        }
    }

    return best;
}

} // namespace

VamUperDecodeResult
VamUperDecoder::Decode(
    const std::vector<std::uint8_t>& payload,
    std::int64_t receivedAtUnixMs,
    std::int64_t itsNowMs)
{
    if (payload.empty())
    {
        return Reject("empty VAM payload");
    }

    if (itsNowMs < 0)
    {
        return Reject("VAM decoder requires a non-negative ITS time");
    }

    AsnRoot* rawRoot = nullptr;

    const asn_dec_rval_t decodeResult = uper_decode(
        nullptr,
        &asn_DEF_Vanetza_ITS2_VAM,
        reinterpret_cast<void**>(&rawRoot),
        payload.data(),
        payload.size(),
        0,
        0);

    std::unique_ptr<AsnRoot, decltype(&FreeAsnRoot)> decoded(
        rawRoot,
        &FreeAsnRoot);

    if (decodeResult.code != RC_OK || !decoded)
    {
        return Reject("VAM ASN.1 decode failed");
    }

    const std::size_t consumedBits =
        static_cast<std::size_t>(decodeResult.consumed);
    const std::size_t consumedBytes = (consumedBits + 7U) / 8U;

    if (consumedBytes != payload.size())
    {
        return Reject("VAM ASN.1 payload has trailing or truncated bytes");
    }

    // UPER occupies complete octets on the wire. Bits not used by the
    // final ASN.1 value are padding and must be zero.
    const unsigned usedBitsInLastOctet =
        static_cast<unsigned>(consumedBits % 8U);

    if (usedBitsInLastOctet != 0U)
    {
        const unsigned paddingBits = 8U - usedBitsInLastOctet;
        const auto paddingMask =
            static_cast<std::uint8_t>((1U << paddingBits) - 1U);

        if ((payload.back() & paddingMask) != 0U)
        {
            return Reject("VAM ASN.1 payload has non-zero padding bits");
        }
    }

    char constraintBuffer[512] = {};
    std::size_t constraintLength = sizeof(constraintBuffer);

    if (asn_check_constraints(
            &asn_DEF_Vanetza_ITS2_VAM,
            decoded.get(),
            constraintBuffer,
            &constraintLength) != 0)
    {
        return Reject("VAM ASN.1 payload violates an active constraint");
    }

    const auto& header = decoded->header;

    if (header.protocolVersion != kVamProtocolVersion)
    {
        return Reject("unsupported VAM protocolVersion");
    }

    if (header.messageId != Vanetza_ITS2_MessageId_vam)
    {
        return Reject("unsupported VAM messageId");
    }

    if (header.stationId <= 0 ||
        static_cast<unsigned long long>(header.stationId) >
            std::numeric_limits<std::uint32_t>::max())
    {
        return Reject("VAM stationId is outside the supported range");
    }

    const long generationDeltaTime =
        decoded->vam.generationDeltaTime;

    if (generationDeltaTime < 0 ||
        generationDeltaTime >= kGenerationDeltaModulus)
    {
        return Reject("VAM generationDeltaTime is outside its 16-bit range");
    }

    const auto& parameters = decoded->vam.vamParameters;

    if (parameters.basicContainer.stationType !=
        Vanetza_ITS2_TrafficParticipantType_pedestrian)
    {
        return Reject("VAM stationType is outside Profile 1 (pedestrian)");
    }

    VamMessage message{};

    message.originatingStation.stationId =
        VamStationId{
            static_cast<std::uint32_t>(header.stationId)};
    message.originatingStation.originatingItsSTypeLabel =
        std::string("pedestrian");
    message.vruProfile = VruProfile::Pedestrian;
    message.receivedAtUnixMs = receivedAtUnixMs;

    const std::int64_t generationTimeMs =
        RecoverAbsoluteGenerationTimeMs(
            generationDeltaTime,
            itsNowMs);

    if (generationTimeMs < 0)
    {
        return Reject("VAM generation time cannot be represented");
    }

    message.generationTimeIts =
        std::chrono::milliseconds(generationTimeMs);
    message.referencePositionTimeIts =
        std::chrono::milliseconds(generationTimeMs);

    std::string error;

    if (!DecodeReferencePosition(
            parameters.basicContainer.referencePosition,
            message.referencePosition,
            error))
    {
        return Reject(error);
    }

    if (!DecodeHeading(
            parameters.vruHighFrequencyContainer.heading,
            message.highFrequencyState,
            error) ||
        !DecodeSpeed(
            parameters.vruHighFrequencyContainer.speed,
            message.highFrequencyState,
            error) ||
        !DecodeLongitudinalAcceleration(
            parameters.vruHighFrequencyContainer.longitudinalAcceleration,
            message.highFrequencyState,
            error))
    {
        return Reject(error);
    }

    if (!DecodeLowFrequencyContainer(
            parameters,
            message,
            error))
    {
        return Reject(error);
    }

    if (!DecodeClusterInformation(parameters, message, error) ||
        !DecodeClusterOperation(parameters, message, error))
    {
        return Reject(error);
    }

    // The initial Profile 1 decoder rejects optional high-frequency fields
    // it does not model. Accepting a decoded container while silently
    // discarding its semantics would violate the neutral-model contract.
    const auto& highFrequency =
        parameters.vruHighFrequencyContainer;

    if (highFrequency.curvature != nullptr ||
        highFrequency.curvatureCalculationMode != nullptr ||
        highFrequency.yawRate != nullptr ||
        highFrequency.lateralAcceleration != nullptr ||
        highFrequency.verticalAcceleration != nullptr ||
        highFrequency.vruLanePosition != nullptr ||
        highFrequency.environment != nullptr ||
        highFrequency.movementControl != nullptr ||
        highFrequency.orientation != nullptr ||
        highFrequency.rollAngle != nullptr ||
        highFrequency.deviceUsage != nullptr)
    {
        return Reject("VAM high-frequency container is outside Profile 1 U1");
    }

    VamUperDecodeResult result;
    result.success = true;
    result.message = std::move(message);
    result.error.clear();
    return result;
}

} // namespace vam
} // namespace vanetza_integration
