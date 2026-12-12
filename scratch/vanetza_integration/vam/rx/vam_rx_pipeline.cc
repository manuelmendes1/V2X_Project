#include "vanetza_integration/vam/rx/vam_rx_pipeline.h"

#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/its_time/its_freshness_policy.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/vam/codec/vam_uper_decoder.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"

#include <chrono>
#include <cmath>
#include <optional>
#include <sstream>
#include <string>

namespace ns3
{
namespace
{

bool Fail(
    PacketContext& context,
    const char* reason,
    const std::string& detail,
    PipelineResult result = PipelineResult::FAIL)
{
    context.reason = reason;
    context.MarkResult(result);

    V2XWriteLog(
        context,
        result == PipelineResult::DROP
            ? V2XLogLevel::WARN
            : V2XLogLevel::ERROR,
        "VAM",
        reason,
        detail);

    return false;
}

std::string ClusterInformationSummary(
    const std::optional<
        vanetza_integration::vam::VamClusterInformation>& information)
{
    if (!information.has_value())
    {
        return {};
    }

    std::ostringstream out;
    out << " cluster_info_id=";

    if (information->clusterId.has_value())
    {
        out << static_cast<unsigned>(information->clusterId->value);
    }
    else
    {
        out << "unavailable";
    }

    out << " cluster_cardinality="
        << static_cast<unsigned>(
               information->clusterCardinalitySize);

    if (information->boundingBox.has_value())
    {
        out << " cluster_radius_m="
            << information->boundingBox->radiusMeters;

        if (information->boundingBox->heightMeters.has_value())
        {
            out << " cluster_height_m="
                << *information->boundingBox->heightMeters;
        }
    }

    if (information->profiles.has_value())
    {
        out << " cluster_profiles=";
        bool first = true;

        for (const auto profile : *information->profiles)
        {
            if (!first)
            {
                out << ',';
            }

            out << static_cast<unsigned>(profile);
            first = false;
        }
    }

    return out.str();
}

std::string ClusterOperationSummary(
    const std::optional<
        vanetza_integration::vam::VamClusterOperation>& operation)
{
    if (!operation.has_value())
    {
        return {};
    }

    std::ostringstream out;

    out << " cluster_join_id=";

    if (operation->clusterJoinInfo.has_value())
    {
        out << static_cast<unsigned>(
            operation->clusterJoinInfo->clusterId.value);
    }
    else
    {
        out << "none";
    }

    out << " cluster_leave_id=";

    if (operation->clusterLeaveInfo.has_value())
    {
        out << static_cast<unsigned>(
                   operation->clusterLeaveInfo->clusterId.value)
            << " cluster_leave_reason="
            << static_cast<unsigned>(
                   operation->clusterLeaveInfo->clusterLeaveReason);
    }
    else
    {
        out << "none";
    }

    out << " cluster_breakup_reason=";

    if (operation->clusterBreakupInfo.has_value())
    {
        out << static_cast<unsigned>(
            operation->clusterBreakupInfo->clusterBreakupReason);
    }
    else
    {
        out << "none";
    }

    out << " cluster_id_change=";

    if (operation->clusterIdChangeTimeInfo.has_value())
    {
        out << "1 cluster_id_change_time_ms=";

        if (operation->clusterIdChangeTimeInfo->duration.has_value())
        {
            out << operation->clusterIdChangeTimeInfo->duration->count();
        }
        else
        {
            out << "unavailable";
        }
    }
    else
    {
        out << "0 cluster_id_change_time_ms=none";
    }

    return out.str();
}

std::string MessageSummary(
    const vanetza_integration::vam::VamMessage& message)
{
    std::ostringstream out;
    out << "station="
        << message.originatingStation.stationId.value
        << " generation_time_its_us="
        << message.generationTimeIts.count()
        << " reference_position_time_its_us="
        << message.referencePositionTimeIts.count()
        << " received_at_unix_ms="
        << message.receivedAtUnixMs;

    out << ClusterInformationSummary(message.clusterInformation);
    out << ClusterOperationSummary(message.clusterOperation);

    return out.str();
}

std::string ReceptionSummary(
    const PacketContext& context,
    const vanetza_integration::vam::VamMessage& message)
{
    const std::int64_t generationTimeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            message.generationTimeIts)
            .count();
    const std::int64_t referenceTimeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            message.referencePositionTimeIts)
            .count();

    std::ostringstream out;
    out << MessageSummary(message)
        << " reception_time_its_ms=" << context.itsTimestampMs
        << " generation_age_ms="
        << (context.itsTimestampMs - generationTimeMs)
        << " reference_time_age_ms="
        << (context.itsTimestampMs - referenceTimeMs);

    return out.str();
}

bool ValidateSemantics(
    const vanetza_integration::vam::VamMessage& message,
    std::string& error)
{
    if (message.originatingStation.stationId.value == 0)
    {
        error = "vam_station_id_invalid";
        return false;
    }

    if (message.generationTimeIts.count() < 0)
    {
        error = "vam_generation_time_invalid";
        return false;
    }

    const auto& reference = message.referencePosition;

    if (!reference.latitudeDeg.has_value() ||
        !reference.longitudeDeg.has_value())
    {
        error = "vam_reference_position_unavailable";
        return false;
    }

    if (!std::isfinite(*reference.latitudeDeg) ||
        !std::isfinite(*reference.longitudeDeg) ||
        *reference.latitudeDeg < -90.0 ||
        *reference.latitudeDeg > 90.0 ||
        *reference.longitudeDeg <= -180.0 ||
        *reference.longitudeDeg > 180.0)
    {
        error = "vam_reference_position_invalid";
        return false;
    }

    if (reference.altitudeMeters.has_value() &&
        !std::isfinite(*reference.altitudeMeters))
    {
        error = "vam_altitude_invalid";
        return false;
    }

    return true;
}

} // namespace

bool
VamRxPipeline::Process(
    PacketContext& context,
    const std::vector<std::uint8_t>& payload,
    vanetza_integration::vam::VamMessage& message,
    std::int64_t receivedAtUnixMs,
    VamReplayContext& replay,
    VamReceptionQueue& receptionQueue)
{
    context.AdvancePipeline(PipelineStage::GEONET_RX);
    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_GEONET_RX_OK",
        "GeoNetworking upper-layer indication");

    // BTP_RX: enforce the VAM application boundary and retain the original
    // bytes for exact replay detection.
    context.AdvancePipeline(PipelineStage::BTP_RX);

    if (context.btpDestinationPort != kVamBtpPort)
    {
        return Fail(
            context,
            "VAM_BTP_RX_FAIL",
            "vam_invalid_btp_port");
    }

    if (payload.empty())
    {
        return Fail(
            context,
            "VAM_BTP_RX_FAIL",
            "vam_empty_payload");
    }

    context.payload.bytes = payload;
    context.payload.type = PayloadType::VAM;
    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_BTP_RX_OK",
        "port=" + std::to_string(kVamBtpPort) +
            " bytes=" + std::to_string(payload.size()));

    // VERIFY: consume the neutral cryptographic result produced upstream.
    // A missing or failed verification must fail closed.
    context.AdvancePipeline(PipelineStage::VERIFY);

    if (!context.geonet.hasItsAid ||
        context.geonet.itsAid != kVamItsAid)
    {
        return Fail(
            context,
            "VAM_PROFILE_CHECK_FAIL",
            "vam_invalid_its_aid",
            PipelineResult::DROP);
    }

    if (!context.verificationPerformed)
    {
        return Fail(
            context,
            "VAM_CRYPTO_VERIFY_FAIL",
            "vam_cryptographic_verification_missing",
            PipelineResult::DROP);
    }

    if (!context.verificationSucceeded)
    {
        return Fail(
            context,
            "VAM_CRYPTO_VERIFY_FAIL",
            "vam_cryptographic_verification_failed",
            PipelineResult::DROP);
    }

    if (context.verifiedItsAid != kVamItsAid)
    {
        return Fail(
            context,
            "VAM_CRYPTO_VERIFY_FAIL",
            "vam_verified_its_aid_mismatch",
            PipelineResult::DROP);
    }

    std::string identityError;
    if (!V2xV3IdentityRegistry::Instance().Validate(
            context,
            context.senderStationId,
            identityError))
    {
        const std::string reason =
            identityError.find("missing") != std::string::npos
                ? "vam_certificate_identity_missing"
                : identityError.find("unregistered") != std::string::npos
                    ? "vam_certificate_identity_unregistered"
                    : "vam_certificate_identity_mismatch";
        return Fail(
            context,
            "VAM_IDENTITY_BINDING_FAIL",
            reason,
            PipelineResult::DROP);
    }

    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_PROFILE_CHECK_OK",
        "BTP profile and successful security verification accepted for AID 638");

    // DECODE: convert ASN.1/UPER into the neutral VAM message.
    context.AdvancePipeline(PipelineStage::DECODE);

    if (context.itsTimestampMs < 0)
    {
        return Fail(
            context,
            "VAM_DECODE_FAIL",
            "vam_receiver_its_time_unavailable",
            PipelineResult::DROP);
    }

    const auto decoded = vanetza_integration::vam::VamUperDecoder::Decode(
        payload,
        receivedAtUnixMs,
        context.itsTimestampMs);

    if (!decoded.success || !decoded.message)
    {
        return Fail(
            context,
            "VAM_DECODE_FAIL",
            "vam_decode_failed: " + decoded.error);
    }

    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_DECODE_OK",
        ReceptionSummary(context, *decoded.message));

    std::string semanticError;
    if (!ValidateSemantics(*decoded.message, semanticError))
    {
        return Fail(
            context,
            "VAM_SEMANTIC_VALIDATION_FAIL",
            semanticError);
    }

    const std::int64_t generationTimeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            decoded.message->generationTimeIts)
            .count();

    std::string freshnessError;
    if (!ItsTimeConverter::ValidateAbsoluteFreshness(
            generationTimeMs,
            context.itsTimestampMs,
            kVamFreshnessPolicy,
            freshnessError))
    {
        const std::string reason =
            freshnessError.find("stale") != std::string::npos
                ? "vam_stale"
                : freshnessError.find("future") != std::string::npos
                    ? "vam_future"
                    : "vam_freshness_invalid";
        return Fail(
            context,
            "VAM_FRESHNESS_DROP",
            reason,
            PipelineResult::DROP);
    }

    // Bind the semantic origin to the identity resolved by the RX boundary.
    if (context.senderStationId == 0)
    {
        return Fail(
            context,
            "VAM_SENDER_IDENTITY_FAIL",
            "vam_sender_identity_missing",
            PipelineResult::DROP);
    }

    if (decoded.message->originatingStation.stationId.value !=
        context.senderStationId)
    {
        return Fail(
            context,
            "VAM_SENDER_IDENTITY_FAIL",
            "vam_sender_identity_mismatch",
            PipelineResult::DROP);
    }

    if (context.senderStationId == context.receiverStationId &&
        context.senderNodeId == context.receiverNodeId)
    {
        return Fail(
            context,
            "VAM_SELF_RECEPTION_DROP",
            "vam_self_reception",
            PipelineResult::DROP);
    }

    // Reserve application capacity before mutating replay history. The ns-3
    // dispatch is synchronous, so no other callback can fill the queue
    // between this check and the subsequent push.
    if (!receptionQueue.CanAccept())
    {
        return Fail(
            context,
            "VAM_APPLICATION_QUEUE_FULL",
            "vam_application_reception_queue_full",
            PipelineResult::DROP);
    }

    context.AdvancePipeline(PipelineStage::REPLAY);

    const VamReplayDecision replayDecision = replay.AcceptIfNew(
        decoded.message->originatingStation.stationId.value,
        payload,
        context.timestamp);

    if (replayDecision != VamReplayDecision::Accepted)
    {
        const bool cacheFull =
            replayDecision == VamReplayDecision::CapacityExceeded;
        const bool invalidPayload =
            replayDecision == VamReplayDecision::InvalidPayload;

        return Fail(
            context,
            cacheFull
                ? "VAM_REPLAY_CACHE_FULL"
                : "VAM_REPLAY_DROP",
            cacheFull
                ? "vam_replay_cache_full"
                : invalidPayload
                    ? "vam_replay_payload_invalid"
                    : "vam_exact_payload_replay_detected",
            PipelineResult::DROP);
    }

    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_REPLAY_OK",
        ReceptionSummary(context, *decoded.message));

    context.AdvancePipeline(PipelineStage::RECEPTION);
    message = *decoded.message;

    if (!receptionQueue.TryPush(message))
    {
        return Fail(
            context,
            "VAM_APPLICATION_QUEUE_FULL",
            "vam_application_reception_queue_full",
            PipelineResult::DROP);
    }

    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::INFO,
        "VAM",
        "VAM_RECEPTION_OK",
        ReceptionSummary(context, message));

    context.AdvancePipeline(PipelineStage::DELIVER);
    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::INFO,
        "VAM",
        "VAM_DELIVER_OK",
        ReceptionSummary(context, message));

    return true;
}

} // namespace ns3
