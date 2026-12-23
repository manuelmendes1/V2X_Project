#include "vanetza_integration/ssem/rx/ssem_rx_pipeline.h"

#include <string>

#include "vanetza_integration/context/its_time/its_freshness_policy.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/ssem/logging/ssem_log_fields.h"
#include "vanetza_integration/ssem/replay/ssem_replay_protection.h"
#include "vanetza_integration/ssem/security/ssem_ssp_validator.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

namespace ns3
{

bool
SsemRxPipeline::Process(
    PacketContext& context,
    const std::vector<std::uint8_t>& payload,
    SsemMessage& message,
    SsemReceiveMetadata& metadata,
    SsemReplayContext& replay,
    ISsemStatusConsumer& consumer)
{
    context.payload.type = PayloadType::SSEM;
    context.payload.bytes = payload;
    context.AdvancePipeline(PipelineStage::VERIFY);

    if (context.btpDestinationPort != kSsemBtpPort)
    {
        context.reason = "wrong_ssem_btp_port";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_RX_REJECTED",
            context.reason);
        return false;
    }
    if (!context.geonet.hasItsAid ||
        context.geonet.itsAid != kSsemItsAid)
    {
        context.reason = "wrong_ssem_its_aid";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_RX_REJECTED",
            context.reason);
        return false;
    }
    if (!context.verificationPerformed ||
        !context.verificationSucceeded)
    {
        context.reason = "ssem_security_verification_failed";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_SECURITY_VERIFY_FAIL",
            "aid=" + std::to_string(kSsemItsAid));
        return false;
    }
    if (context.verifiedItsAid != kSsemItsAid)
    {
        context.reason = "ssem_verified_its_aid_mismatch";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_SECURITY_VERIFY_FAIL",
            "verified_aid=" +
                std::to_string(context.verifiedItsAid) +
                " expected_aid=" +
                std::to_string(kSsemItsAid));
        return false;
    }

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "SSEM",
        "SSEM_SECURITY_VERIFY_OK",
        "aid=" + std::to_string(kSsemItsAid) +
            " verified_aid=" +
            std::to_string(context.verifiedItsAid));

    context.AdvancePipeline(PipelineStage::DECODE);
    const auto decoded = VanetzaSsemCodec::Decode(payload);
    if (!decoded.success || !decoded.message)
    {
        context.reason = decoded.error.empty()
            ? "ssem_decode_failed"
            : decoded.error;
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_DECODE_FAIL",
            context.reason +
                " payload_bytes=" +
                std::to_string(payload.size()));
        return false;
    }

    message = *decoded.message;

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "SSEM",
        "SSEM_DECODE_OK",
        "payload_bytes=" + std::to_string(payload.size()) +
            " " + SsemMessageLogFields(message));

    if (context.verifiedSsp.empty())
    {
        context.reason = "missing_authenticated_ssem_ssp";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_SSP_DENIED",
            context.reason);
        return false;
    }

    const auto sspVerdict =
        SsemSspValidator::Validate(context.verifiedSsp);
    if (!sspVerdict.allowed)
    {
        context.reason = sspVerdict.reason;
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SSEM",
            "SSEM_SSP_DENIED",
            sspVerdict.reason);
        return false;
    }

    if (const char* semanticError =
            SsemSemanticValidationError(message))
    {
        context.reason = semanticError;
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SSEM",
            "SSEM_SEMANTIC_REJECTED",
            context.reason);
        return false;
    }

    // SSEM generation time must be checked against the RX ITS clock.
    // PacketContext::timestamp is simulation time in microseconds and
    // must not be used for this UTC freshness calculation.
    if (context.itsTimestampMs < 0)
    {
        context.reason = "ssem_receive_its_timestamp_unavailable";
        context.MarkDrop();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SSEM",
            "SSEM_FRESHNESS_REJECTED",
            context.reason);
        return false;
    }

    const ItsUtcTimeReference ssemTimestamp{
        message.timestamp.minuteOfYear,
        message.timestamp.dSecond,
        0};

    std::string freshnessError;
    if (!ItsTimeConverter::ValidateUtcFreshness(
            ssemTimestamp,
            context.itsTimestampMs,
            kSsemFreshnessPolicy,
            freshnessError))
    {
        if (freshnessError.find("stale") != std::string::npos)
        {
            context.reason = "ssem_stale";
        }
        else if (freshnessError.find("future") != std::string::npos)
        {
            context.reason = "ssem_future";
        }
        else
        {
            context.reason = "ssem_freshness_invalid";
        }

        context.MarkDrop();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SSEM",
            "SSEM_FRESHNESS_REJECTED",
            context.reason + " detail=" + freshnessError);
        return false;
    }

    metadata.receivedAtSimUs = context.timestamp;
    metadata.senderStationId = message.stationId;
    metadata.senderNodeId = context.senderNodeId;
    metadata.itsAid = kSsemItsAid;
    metadata.btpDestinationPort = kSsemBtpPort;

    context.AdvancePipeline(PipelineStage::REPLAY);
    const auto replayDecision =
        SsemReplayProtection::Process(
            context,
            message,
            replay,
            context.verifiedCertificateIdHex);
    if (replayDecision != SsemReplayDecision::Accepted)
    {
        context.reason =
            replayDecision == SsemReplayDecision::Duplicate
                ? "ssem_duplicate"
                : replayDecision == SsemReplayDecision::OutOfOrder
                    ? "ssem_out_of_order"
                    : replayDecision == SsemReplayDecision::Conflict
                        ? "ssem_replay_conflict"
                        : "ssem_replay_invalid";
        context.MarkDrop();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SSEM",
            "SSEM_REPLAY_REJECTED",
            context.reason);
        return false;
    }

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "SSEM",
        "SSEM_REPLAY_OK",
        "ssm_sequence=" +
            std::to_string(message.sequenceNumber.value_or(0)));

    context.AdvancePipeline(PipelineStage::DELIVER);
    if (!consumer.OnSsem(message, metadata))
    {
        context.reason = "ssem_consumer_rejected";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SSEM",
            "SSEM_RX_DELIVER_FAIL",
            context.reason);
        return false;
    }

    context.MarkSuccess();

    V2XWriteLog(
        context,
        V2XLogLevel::INFO,
        "SSEM",
        "SSEM_RX_DELIVER_OK",
        SsemMessageLogFields(message));

    return true;
}

} // namespace ns3
