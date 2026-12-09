#include "vanetza_integration/vam/codec/vam_uper_decoder.h"

#include <vanetza/asn1/vam.hpp>
#include <vanetza/asn1/its/r2/AccelerationConfidence.h>
#include <vanetza/asn1/its/r2/AltitudeConfidence.h>
#include <vanetza/asn1/its/r2/AltitudeValue.h>
#include <vanetza/asn1/its/r2/GenerationDeltaTime.h>
#include <vanetza/asn1/its/r2/HeadingValue.h>
#include <vanetza/asn1/its/r2/Latitude.h>
#include <vanetza/asn1/its/r2/Longitude.h>
#include <vanetza/asn1/its/r2/LongitudinalAccelerationValue.h>
#include <vanetza/asn1/its/r2/MessageId.h>
#include <vanetza/asn1/its/r2/SpeedValue.h>
#include <vanetza/asn1/its/r2/TrafficParticipantType.h>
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
