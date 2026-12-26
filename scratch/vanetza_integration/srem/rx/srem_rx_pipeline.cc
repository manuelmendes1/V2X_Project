#include "vanetza_integration/srem/rx/srem_rx_pipeline.h"

#include <string>

#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/context/its_time/its_freshness_policy.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/srem/replay/srem_replay_protection.h"
#include "vanetza_integration/srem/security/srem_ssp_validator.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

namespace ns3
{

bool
SremRxPipeline::Process(
    PacketContext& context,
    const std::vector<std::uint8_t>& payload,
    SremMessage& message,
    SremReceiveMetadata& metadata,
    SremReplayContext& replay,
    ISremRequestConsumer& consumer)
{
    context.payload.type = PayloadType::SREM;
    context.payload.bytes = payload;
    context.AdvancePipeline(PipelineStage::VERIFY);

    if (context.btpDestinationPort != kSremBtpPort)
    {
        context.reason = "wrong_srem_btp_port";
        context.MarkFailure();
        return false;
    }
    if (!context.geonet.hasItsAid ||
        context.geonet.itsAid != kSremItsAid)
    {
        context.reason = "wrong_srem_its_aid";
        context.MarkFailure();
        return false;
    }
    if (!context.verificationPerformed ||
        !context.verificationSucceeded)
    {
        context.reason = "srem_security_verification_failed";
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SREM",
            "SREM_SECURITY_VERIFY_FAIL",
            "aid=" + std::to_string(kSremItsAid));
        return false;
    }

    if (context.verifiedItsAid != kSremItsAid)
    {
        context.reason = "srem_verified_its_aid_mismatch";
        context.MarkFailure();

        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SREM",
            "SREM_SECURITY_VERIFY_FAIL",
            "verified_aid=" +
                std::to_string(context.verifiedItsAid) +
                " expected_aid=" +
                std::to_string(kSremItsAid));
        return false;
    }

    context.AdvancePipeline(PipelineStage::DECODE);
    const auto decoded = VanetzaSremCodec::Decode(payload);
    if (!decoded.success ||
        !decoded.message)
    {
        context.reason = decoded.error.empty()
            ? "srem_decode_failed"
            : decoded.error;
        context.MarkFailure();
        return false;
    }

    message = *decoded.message;
    if (context.verifiedSsp.empty())
    {
        context.reason = "missing_authenticated_srem_ssp";
        context.MarkFailure();
        return false;
    }
    const auto sspVerdict =
        SremSspValidator::Validate(context.verifiedSsp, message);
    if (!sspVerdict.allowed)
    {
        context.reason = sspVerdict.reason;
        context.MarkFailure();
        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "SREM",
            "SREM_SSP_DENIED",
            sspVerdict.reason);
        return false;
    }
    // SREM generation time must be checked against the RX ITS clock.
    // PacketContext::timestamp is simulation time in microseconds and
    // must not be used for this UTC freshness calculation.
    if (context.itsTimestampMs < 0)
    {
        context.reason = "srem_receive_its_timestamp_unavailable";
        context.MarkDrop();
        return false;
    }

    const ItsUtcTimeReference sremTimestamp{
        message.timestamp.minuteOfYear,
        message.timestamp.dSecond,
        0};

    std::string freshnessError;
    if (!ItsTimeConverter::ValidateUtcFreshness(
            sremTimestamp,
            context.itsTimestampMs,
            kSremFreshnessPolicy,
            freshnessError))
    {
        if (freshnessError.find("stale") != std::string::npos)
        {
            context.reason = "srem_message_stale";
        }
        else if (freshnessError.find("future") != std::string::npos)
        {
            context.reason = "srem_message_future";
        }
        else
        {
            context.reason = "srem_freshness_invalid";
        }

        context.MarkDrop();
        V2XWriteLog(
            context,
            V2XLogLevel::WARN,
            "SREM",
            "SREM_FRESHNESS_REJECTED",
            context.reason + " detail=" + freshnessError);
        return false;
    }

    metadata.receivedAtSimUs = context.timestamp;
    metadata.senderStationId = message.requestor.stationId;
    metadata.senderNodeId = context.senderNodeId;
    metadata.securityVerified =
        context.verificationPerformed &&
        context.verificationSucceeded;
    metadata.itsAid =
        static_cast<std::uint16_t>(context.verifiedItsAid);
    metadata.btpDestinationPort = context.btpDestinationPort;
    metadata.verifiedSsp = context.verifiedSsp;
    metadata.verifiedCertificateIdHex =
        context.verifiedCertificateIdHex;

    context.AdvancePipeline(PipelineStage::REPLAY);
    const auto replayDecision =
        SremReplayProtection::Process(
            context,
            message,
            replay,
            context.verifiedCertificateIdHex);
    if (replayDecision != SremReplayDecision::Accepted)
    {
        context.reason =
            replayDecision == SremReplayDecision::Duplicate
                ? "srem_duplicate"
                : replayDecision == SremReplayDecision::OutOfOrder
                    ? "srem_out_of_order"
                    : replayDecision == SremReplayDecision::Conflict
                        ? "srem_replay_conflict"
                        : "srem_replay_invalid";
        context.MarkDrop();
        return false;
    }

    context.AdvancePipeline(PipelineStage::DELIVER);
    if (!consumer.OnSrem(message, metadata))
    {
        context.reason = "srem_consumer_rejected";
        context.MarkFailure();
        return false;
    }

    context.MarkSuccess();

    const std::string sremSequence =
        std::to_string(message.sequenceNumber.value_or(0));
    if (message.requests)
    {
        for (const auto& request : *message.requests)
        {
            V2XWriteLog(
                context,
                V2XLogLevel::DEBUG,
                "SREM",
                "SREM_REQUEST_RECEIVED",
                "requester_station=" +
                    std::to_string(message.requestor.stationId) +
                    " request_id=" +
                    std::to_string(
                        static_cast<unsigned>(request.requestId)) +
                    " request_sequence=" + sremSequence +
                    " intersection_id=" +
                    std::to_string(request.intersection.id));
        }
    }

    V2XWriteLog(
        context,
        V2XLogLevel::INFO,
        "SREM",
        "SREM_RX_DELIVER_OK",
        "requester_station=" +
            std::to_string(message.requestor.stationId) +
            " request_count=" +
            std::to_string(
                message.requests ? message.requests->size() : 0) +
            " srem_sequence=" + sremSequence);

    return true;
}

} // namespace ns3
