#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/srem/rx/srem_rx_pipeline.h"
#include "vanetza_integration/srem/security/srem_ssp_validator.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

constexpr std::int64_t kSremTestMaximumAgeMs = 5000;
constexpr std::int64_t kSremTestMaximumFutureSkewMs = 1000;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';

    if (condition) {
        ++passed;
    } else {
        ++failed;
    }

    return condition;
}

std::int64_t ItsMilliseconds(const char* utc)
{
    vanetza::Clock::time_point instant{};
    std::string error;

    if (!ItsStartTimeParser::ParseUtc(utc, instant, error))
    {
        throw std::runtime_error(
            "Unable to parse test ITS time: " + error);
    }

    return instant.time_since_epoch().count() / 1000;
}

ns3::SremMessage MakeMessage()
{
    ns3::SremMessage message{};
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = 7;

    message.requestor.stationId = 9001;
    message.requestor.role = 1;

    ns3::SremRequestPackage request{};
    request.intersection.id = 321;
    request.requestId = 42;
    request.requestType = ns3::SremRequestType::PriorityRequest;
    request.inbound.lane = 3;

    message.requests =
        std::vector<ns3::SremRequestPackage>{request};

    return message;
}

std::vector<std::uint8_t> MakeAuthorizedSsp()
{
    // Version 3, SREM request authorization and role 1 authorization.
    return {3, 0xC0, 0, 0, 0, 0, 0};
}

ns3::PacketContext MakeVerifiedContext()
{
    ns3::PacketContext context{};
    context.timestamp = 123456;
    context.itsTimestampMs =
        ItsMilliseconds("2026-01-09T13:45:01");
    context.senderNodeId = 7;
    context.senderStationId = 9001;
    context.receiverNodeId = 8;
    context.receiverStationId = 9002;

    context.btpDestinationPort = ns3::kSremBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = ns3::kSremItsAid;

    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verificationReport = 0;
    context.verifiedItsAid = ns3::kSremItsAid;
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    context.verifiedSsp = MakeAuthorizedSsp();

    return context;
}

class CaptureConsumer final : public ns3::ISremRequestConsumer
{
public:
    bool OnSrem(
        const ns3::SremMessage& message,
        const ns3::SremReceiveMetadata& metadata) override
    {
        ++calls;
        receivedMessage = message;
        receivedMetadata = metadata;
        return accept;
    }

    unsigned calls{0};
    bool accept{true};
    ns3::SremMessage receivedMessage{};
    ns3::SremReceiveMetadata receivedMetadata{};
};

} // namespace

int main()
{
    using namespace ns3;

    const auto source = MakeMessage();
    const auto encoded = VanetzaSremCodec::Encode(source);

    if (!Check(
            "VALID_SREM_FIXTURE_ENCODED",
            encoded.success && !encoded.bytes.empty())) {
        std::cout << "SREM_RX_PIPELINE=FAIL\n";
        return 1;
    }

    // ------------------------------------------------------------
    // PacketContext lifecycle: execution state vs packet security evidence
    // ------------------------------------------------------------

    PacketContext executionStateContext{};
    executionStateContext.verificationPerformed = true;
    executionStateContext.verificationSucceeded = true;
    executionStateContext.verificationReport = 7;
    executionStateContext.verifiedItsAid = kSremItsAid;
    executionStateContext.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    executionStateContext.verifiedSsp = MakeAuthorizedSsp();
    executionStateContext.pipelineStage = PipelineStage::VERIFY;
    executionStateContext.pipelineResult = PipelineResult::FAIL;
    executionStateContext.pipelineStep = 2;
    executionStateContext.pipelineTotal = 5;
    executionStateContext.reason = "previous_execution";
    executionStateContext.durationUs = 123;

    executionStateContext.ClearExecutionState();

    Check("CLEAR_EXECUTION_STATE_PRESERVES_PACKET_SECURITY_EVIDENCE",
        executionStateContext.verificationPerformed &&
        executionStateContext.verificationSucceeded &&
        executionStateContext.verificationReport == 7 &&
        executionStateContext.verifiedItsAid == kSremItsAid &&
        executionStateContext.verifiedCertificateIdHex == "aaaaaaaaaaaaaaaa" &&
        executionStateContext.verifiedSsp == MakeAuthorizedSsp() &&
        executionStateContext.pipelineStage == PipelineStage::NONE &&
        executionStateContext.pipelineResult == PipelineResult::NONE &&
        executionStateContext.pipelineStep == 0 &&
        executionStateContext.pipelineTotal == 0 &&
        executionStateContext.reason.empty() &&
        executionStateContext.durationUs == 0);

    PacketContext resetContext{};
    resetContext.verificationPerformed = true;
    resetContext.verificationSucceeded = true;
    resetContext.verificationReport = 7;
    resetContext.verifiedItsAid = kSremItsAid;
    resetContext.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    resetContext.verifiedSsp = MakeAuthorizedSsp();

    resetContext.Reset();

    Check("PACKET_CONTEXT_RESET_CLEARS_VERIFICATION_STATE",
        !resetContext.verificationPerformed &&
        !resetContext.verificationSucceeded &&
        resetContext.verificationReport == 0 &&
        resetContext.verifiedItsAid == 0 &&
        resetContext.verifiedCertificateIdHex.empty() &&
        resetContext.verifiedSsp.empty());

    // ------------------------------------------------------------
    // Authorized SREM reception
    // ------------------------------------------------------------

    PacketContext context = MakeVerifiedContext();
    SremReplayContext replay{};
    SremReceiveMetadata metadata{};
    SremMessage delivered{};
    CaptureConsumer consumer{};

    const bool result = SremRxPipeline::Process(
        context,
        encoded.bytes,
        delivered,
        metadata,
        replay,
        consumer);

    Check("AUTHORIZED_SREM_ACCEPTED", result);
    Check("AUTHORIZED_SREM_REACHES_DELIVER", result &&
        context.pipelineStage == PipelineStage::DELIVER);
    Check("AUTHORIZED_SREM_CONSUMER_CALLED_ONCE",
        consumer.calls == 1);

    Check("RX_PAYLOAD_TYPE_IS_SREM",
        context.payload.type == PayloadType::SREM);

    Check("RX_PAYLOAD_BYTES_PRESERVED",
        context.payload.bytes == encoded.bytes);

    Check("RX_SENDER_NODE_ID_PRESERVED",
        result && consumer.receivedMetadata.senderNodeId == 7);

    Check("RX_SENDER_STATION_ID_PRESERVED",
        result && consumer.receivedMetadata.senderStationId == 9001);

    Check("RX_SIMULATION_TIMESTAMP_PRESERVED",
        result && consumer.receivedMetadata.receivedAtSimUs == 123456);

    // ------------------------------------------------------------
    // RED: stale SREM must be rejected before replay and delivery.
    //
    // Source: 2026-01-09 13:45:00.678 UTC
    // Reception: source + 5001 ms
    // Test maximum age: 5000 ms
    // ------------------------------------------------------------

    PacketContext staleContext = MakeVerifiedContext();
    const std::int64_t generationItsMs =
        ItsMilliseconds("2026-01-09T13:45:00") + 678;

    staleContext.itsTimestampMs =
        generationItsMs + kSremTestMaximumAgeMs + 1;

    SremReplayContext staleReplay{};
    SremReceiveMetadata staleMetadata{};
    SremMessage staleMessage{};
    CaptureConsumer staleConsumer{};

    const bool staleResult = SremRxPipeline::Process(
        staleContext,
        encoded.bytes,
        staleMessage,
        staleMetadata,
        staleReplay,
        staleConsumer);

    Check("STALE_SREM_REJECTED", !staleResult);

    Check("STALE_SREM_REASON_PRESERVED",
        staleContext.reason == "srem_message_stale");

    Check("STALE_SREM_STOPS_AT_DECODE",
        staleContext.pipelineStage == PipelineStage::DECODE &&
        staleContext.pipelineResult == PipelineResult::DROP);

    Check("STALE_SREM_NOT_REPLAYED_OR_DELIVERED",
        staleReplay.database.empty() &&
        staleConsumer.calls == 0);

    // ------------------------------------------------------------
    // Freshness boundary: exactly maximum age must be accepted.
    // ------------------------------------------------------------

    PacketContext maximumAgeContext = MakeVerifiedContext();
    maximumAgeContext.itsTimestampMs =
        generationItsMs + kSremTestMaximumAgeMs;

    SremReplayContext maximumAgeReplay{};
    SremReceiveMetadata maximumAgeMetadata{};
    SremMessage maximumAgeMessage{};
    CaptureConsumer maximumAgeConsumer{};

    const bool maximumAgeResult = SremRxPipeline::Process(
        maximumAgeContext,
        encoded.bytes,
        maximumAgeMessage,
        maximumAgeMetadata,
        maximumAgeReplay,
        maximumAgeConsumer);

    Check("SREM_AT_MAXIMUM_AGE_ACCEPTED", maximumAgeResult);
    Check("SREM_AT_MAXIMUM_AGE_DELIVERED_ONCE",
        maximumAgeConsumer.calls == 1);

    // ------------------------------------------------------------
    // Future boundary: exactly maximum future skew is accepted.
    // ------------------------------------------------------------

    PacketContext futureBoundaryContext = MakeVerifiedContext();
    futureBoundaryContext.itsTimestampMs =
        generationItsMs - kSremTestMaximumFutureSkewMs;

    SremReplayContext futureBoundaryReplay{};
    SremReceiveMetadata futureBoundaryMetadata{};
    SremMessage futureBoundaryMessage{};
    CaptureConsumer futureBoundaryConsumer{};

    const bool futureBoundaryResult = SremRxPipeline::Process(
        futureBoundaryContext,
        encoded.bytes,
        futureBoundaryMessage,
        futureBoundaryMetadata,
        futureBoundaryReplay,
        futureBoundaryConsumer);

    Check("SREM_AT_MAXIMUM_FUTURE_SKEW_ACCEPTED",
        futureBoundaryResult);

    // ------------------------------------------------------------
    // RED: a message 1001 ms in the future must be rejected.
    // ------------------------------------------------------------

    PacketContext futureContext = MakeVerifiedContext();
    futureContext.itsTimestampMs =
        generationItsMs - kSremTestMaximumFutureSkewMs - 1;

    SremReplayContext futureReplay{};
    SremReceiveMetadata futureMetadata{};
    SremMessage futureMessage{};
    CaptureConsumer futureConsumer{};

    const bool futureResult = SremRxPipeline::Process(
        futureContext,
        encoded.bytes,
        futureMessage,
        futureMetadata,
        futureReplay,
        futureConsumer);

    Check("FUTURE_SREM_REJECTED", !futureResult);
    Check("FUTURE_SREM_REASON_PRESERVED",
        futureContext.reason == "srem_message_future");
    Check("FUTURE_SREM_STOPS_AT_DECODE",
        futureContext.pipelineStage == PipelineStage::DECODE &&
        futureContext.pipelineResult == PipelineResult::DROP);
    Check("FUTURE_SREM_NOT_REPLAYED_OR_DELIVERED",
        futureReplay.database.empty() &&
        futureConsumer.calls == 0);

    // ------------------------------------------------------------
    // RED: reception without an ITS timestamp must fail closed.
    // ------------------------------------------------------------

    PacketContext missingItsTimeContext = MakeVerifiedContext();
    missingItsTimeContext.itsTimestampMs = -1;

    SremReplayContext missingItsTimeReplay{};
    SremReceiveMetadata missingItsTimeMetadata{};
    SremMessage missingItsTimeMessage{};
    CaptureConsumer missingItsTimeConsumer{};

    const bool missingItsTimeResult = SremRxPipeline::Process(
        missingItsTimeContext,
        encoded.bytes,
        missingItsTimeMessage,
        missingItsTimeMetadata,
        missingItsTimeReplay,
        missingItsTimeConsumer);

    Check("MISSING_RX_ITS_TIMESTAMP_REJECTED",
        !missingItsTimeResult);
    Check("MISSING_RX_ITS_TIMESTAMP_REASON",
        missingItsTimeContext.reason ==
            "srem_receive_its_timestamp_unavailable");
    Check("MISSING_RX_ITS_TIMESTAMP_NOT_REPLAYED_OR_DELIVERED",
        missingItsTimeReplay.database.empty() &&
        missingItsTimeConsumer.calls == 0);

    // ------------------------------------------------------------
    // The GeoNetworking AID is correct, but the verified AID is not.
    // ------------------------------------------------------------

    PacketContext wrongVerifiedAidContext = MakeVerifiedContext();
    wrongVerifiedAidContext.verifiedItsAid = 37;

    SremReplayContext wrongAidReplay{};
    SremReceiveMetadata wrongAidMetadata{};
    SremMessage wrongAidMessage{};
    CaptureConsumer wrongAidConsumer{};

    const bool wrongAidResult = SremRxPipeline::Process(
        wrongVerifiedAidContext,
        encoded.bytes,
        wrongAidMessage,
        wrongAidMetadata,
        wrongAidReplay,
        wrongAidConsumer);

    Check("WRONG_VERIFIED_AID_REJECTED", !wrongAidResult);
    Check("WRONG_VERIFIED_AID_STOPS_AT_VERIFY",
        !wrongAidResult &&
        wrongVerifiedAidContext.pipelineStage == PipelineStage::VERIFY &&
        wrongVerifiedAidContext.pipelineResult == PipelineResult::FAIL &&
        wrongVerifiedAidContext.reason ==
            "srem_verified_its_aid_mismatch");

    Check("WRONG_VERIFIED_AID_NOT_DELIVERED",
        wrongAidConsumer.calls == 0 &&
        wrongAidReplay.database.empty());

    // ------------------------------------------------------------
    // Missing authenticated SSP
    // ------------------------------------------------------------

    PacketContext missingSspContext = MakeVerifiedContext();
    missingSspContext.verifiedSsp.clear();

    SremReplayContext missingSspReplay{};
    SremReceiveMetadata missingSspMetadata{};
    SremMessage missingSspMessage{};
    CaptureConsumer missingSspConsumer{};

    const bool missingSspResult = SremRxPipeline::Process(
        missingSspContext,
        encoded.bytes,
        missingSspMessage,
        missingSspMetadata,
        missingSspReplay,
        missingSspConsumer);

    Check("MISSING_VERIFIED_SSP_REJECTED", !missingSspResult);
    Check("MISSING_VERIFIED_SSP_NOT_DELIVERED",
        missingSspConsumer.calls == 0 &&
        missingSspReplay.database.empty());

    // ------------------------------------------------------------
    // SSP present, but SREM requests are not authorized.
    // ------------------------------------------------------------

    PacketContext unauthorizedSspContext = MakeVerifiedContext();
    unauthorizedSspContext.verifiedSsp = {
        3, 0x00, 0, 0, 0, 0, 0
    };

    SremReplayContext unauthorizedSspReplay{};
    SremReceiveMetadata unauthorizedSspMetadata{};
    SremMessage unauthorizedSspMessage{};
    CaptureConsumer unauthorizedSspConsumer{};

    const bool unauthorizedSspResult = SremRxPipeline::Process(
        unauthorizedSspContext,
        encoded.bytes,
        unauthorizedSspMessage,
        unauthorizedSspMetadata,
        unauthorizedSspReplay,
        unauthorizedSspConsumer);

    Check("UNAUTHORIZED_SSP_REJECTED", !unauthorizedSspResult);
    Check("UNAUTHORIZED_SSP_REASON_PRESERVED",
        unauthorizedSspContext.reason ==
            "srem_requests_not_authorized");
    Check("UNAUTHORIZED_SSP_NOT_DELIVERED",
        unauthorizedSspConsumer.calls == 0 &&
        unauthorizedSspReplay.database.empty());

    std::cout << "SREM_RX_PIPELINE_PASSED=" << passed << '\n';
    std::cout << "SREM_RX_PIPELINE_FAILED=" << failed << '\n';
    std::cout << "SREM_RX_PIPELINE="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
