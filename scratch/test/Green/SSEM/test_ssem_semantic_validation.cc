#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/ssem/rx/ssem_rx_pipeline.h"
#include "vanetza_integration/ssem/security/ssem_ssp_validator.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <cstdint>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

constexpr std::int64_t kSsemTestMaximumAgeMs = 5000;
constexpr std::int64_t kSsemTestMaximumFutureSkewMs = 1000;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    if (condition)
    {
        ++passed;
    }
    else
    {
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

ns3::SsemRequester MakeRequester()
{
    ns3::SsemRequester requester{};
    requester.stationId = 9001;
    requester.requestId = 7;
    requester.sequenceNumber = 5;
    requester.role = 3;
    return requester;
}

ns3::SsemStatusPackage MakePackage(
    ns3::SsemResponseStatus status = ns3::SsemResponseStatus::Granted)
{
    ns3::SsemStatusPackage package{};
    package.requester = MakeRequester();
    package.inbound.lane = 4;
    package.outbound = ns3::SsemLaneAccess{8};
    package.estimatedArrival = ns3::SsemUtcTime{12346, 100};
    package.durationMs = 5000;
    package.status = status;
    return package;
}

ns3::SsemStatus MakeStatus(
    std::uint16_t intersectionId = 42,
    std::uint8_t sequenceNumber = 3,
    ns3::SsemResponseStatus status = ns3::SsemResponseStatus::Granted)
{
    ns3::SsemStatus result{};
    result.sequenceNumber = sequenceNumber;
    result.intersection.region = 1;
    result.intersection.id = intersectionId;
    result.packages.push_back(MakePackage(status));
    return result;
}

ns3::SsemMessage MakeMessage()
{
    ns3::SsemMessage message{};
    message.stationId = 9002;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = 1;
    message.statuses.push_back(MakeStatus());
    return message;
}

std::int64_t GenerationMilliseconds()
{
    return ItsMilliseconds("2026-01-09T13:45:00") + 678;
}

ns3::PacketContext MakeVerifiedContext()
{
    ns3::PacketContext context{};
    context.timestamp = 123456;
    context.itsTimestampMs = GenerationMilliseconds() + 322;
    context.senderNodeId = 7;
    context.senderStationId = 9002;
    context.receiverNodeId = 8;
    context.receiverStationId = 9001;

    context.btpDestinationPort = ns3::kSsemBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = ns3::kSsemItsAid;

    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verificationReport = 0;
    context.verifiedItsAid = ns3::kSsemItsAid;
    context.verifiedCertificateIdHex = "ssem-cert-A";
    context.verifiedSsp = {0x01};

    return context;
}

class CaptureConsumer final : public ns3::ISsemStatusConsumer
{
public:
    bool OnSsem(
        const ns3::SsemMessage& value,
        const ns3::SsemReceiveMetadata& valueMetadata) override
    {
        ++calls;
        receivedMessage = value;
        receivedMetadata = valueMetadata;
        return accept;
    }

    unsigned calls{0};
    bool accept{true};
    ns3::SsemMessage receivedMessage{};
    ns3::SsemReceiveMetadata receivedMetadata{};
};

bool SameEntry(
    const ns3::SsemReplayEntry& left,
    const ns3::SsemReplayEntry& right)
{
    return left.hasSequence == right.hasSequence &&
           left.sequence == right.sequence &&
           left.fingerprints == right.fingerprints;
}

template <typename Map>
bool SameMap(const Map& left, const Map& right)
{
    if (left.size() != right.size())
    {
        return false;
    }
    for (const auto& [key, entry] : left)
    {
        const auto found = right.find(key);
        if (found == right.end() || !SameEntry(entry, found->second))
        {
            return false;
        }
    }
    return true;
}

bool SameReplay(
    const ns3::SsemReplayContext& left,
    const ns3::SsemReplayContext& right)
{
    return SameMap(left.messages, right.messages) &&
           SameMap(left.intersections, right.intersections);
}

bool Encode(
    const ns3::SsemMessage& message,
    std::vector<std::uint8_t>& bytes)
{
    const auto encoded = ns3::VanetzaSsemCodec::Encode(message);
    if (!encoded.success || encoded.bytes.empty())
    {
        std::cerr << "encode failed: " << encoded.error << '\n';
        return false;
    }
    bytes = encoded.bytes;
    return true;
}

bool CheckSemanticReason(
    const char* name,
    const ns3::SsemMessage& message,
    const char* expected)
{
    const char* reason = ns3::SsemSemanticValidationError(message);
    const bool matched =
        reason != nullptr && std::string(reason) == expected;
    if (!matched)
    {
        std::cerr << name << " expected=" << expected
                  << " actual=" << (reason ? reason : "<null>") << '\n';
    }
    return Check(name, matched && !ns3::IsValidSsemMessage(message));
}

void TestSemanticValidation()
{
    using namespace ns3;

    Check(
        "VALID_BASELINE_SEMANTIC_ACCEPTED",
        SsemSemanticValidationError(MakeMessage()) == nullptr &&
            IsValidSsemMessage(MakeMessage()));

    bool allSupported = true;
    for (std::uint8_t value = 1; value <= 7; ++value)
    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(value);
        allSupported =
            allSupported && IsValidSsemMessage(message);
    }
    Check("ALL_SUPPORTED_STATUSES_1_TO_7_ACCEPTED", allSupported);

    {
        auto message = MakeMessage();
        auto& package = message.statuses.front().packages.front();
        package.requester->role = std::nullopt;
        package.outbound = std::nullopt;
        package.estimatedArrival = std::nullopt;
        package.durationMs = std::nullopt;
        message.statuses.front().intersection.region = std::nullopt;
        Check(
            "OPTIONAL_FIELDS_ABSENT_ACCEPTED",
            IsValidSsemMessage(message));
    }

    {
        auto message = MakeMessage();
        message.timestamp.minuteOfYear = 0;
        message.timestamp.dSecond = 0;
        message.statuses.front().intersection.id = 0;
        message.statuses.front().intersection.region = 65535;
        message.statuses.front().sequenceNumber = 0;
        auto& package = message.statuses.front().packages.front();
        package.requester->requestId = 255;
        package.requester->sequenceNumber = 127;
        package.requester->role = 65535;
        package.inbound.lane = 0;
        package.outbound->lane = 255;
        package.estimatedArrival = SsemUtcTime{527039, 59999};
        package.durationMs = 65535;
        Check(
            "BOUNDARY_IDS_LANES_AND_DURATION_ACCEPTED",
            IsValidSsemMessage(message));
    }

    {
        auto message = MakeMessage();
        message.timestamp.minuteOfYear = 527040;
        CheckSemanticReason(
            "INVALID_TIMESTAMP_MINUTE_REJECTED",
            message,
            "invalid_ssem_timestamp");
    }

    {
        auto message = MakeMessage();
        message.timestamp.dSecond = 60000;
        CheckSemanticReason(
            "INVALID_TIMESTAMP_DSECOND_REJECTED",
            message,
            "invalid_ssem_timestamp");
    }

    {
        auto message = MakeMessage();
        message.stationId = 0;
        CheckSemanticReason(
            "STATION_ID_ZERO_REJECTED",
            message,
            "ssem_station_id_zero");
    }

    {
        auto message = MakeMessage();
        message.sequenceNumber = std::nullopt;
        CheckSemanticReason(
            "MISSING_SSM_SEQUENCE_REJECTED",
            message,
            "missing_ssem_sequence_number");
    }

    {
        auto message = MakeMessage();
        message.sequenceNumber = 128;
        CheckSemanticReason(
            "SSM_SEQUENCE_128_REJECTED",
            message,
            "ssem_sequence_out_of_range");
    }

    {
        auto message = MakeMessage();
        message.statuses.clear();
        CheckSemanticReason(
            "EMPTY_STATUS_LIST_REJECTED",
            message,
            "invalid_ssem_status_list");
    }

    {
        auto message = MakeMessage();
        while (message.statuses.size() < 33)
        {
            message.statuses.push_back(MakeStatus());
        }
        CheckSemanticReason(
            "TOO_MANY_STATUSES_REJECTED",
            message,
            "invalid_ssem_status_list");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().sequenceNumber = 128;
        CheckSemanticReason(
            "STATUS_SEQUENCE_128_REJECTED",
            message,
            "ssem_status_sequence_out_of_range");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.clear();
        CheckSemanticReason(
            "EMPTY_PACKAGES_REJECTED",
            message,
            "invalid_ssem_status_package_list");
    }

    {
        auto message = MakeMessage();
        while (message.statuses.front().packages.size() < 33)
        {
            message.statuses.front().packages.push_back(MakePackage());
        }
        CheckSemanticReason(
            "TOO_MANY_PACKAGES_REJECTED",
            message,
            "invalid_ssem_status_package_list");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().requester =
            std::nullopt;
        CheckSemanticReason(
            "MISSING_REQUESTER_REJECTED",
            message,
            "missing_ssem_requester");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().requester->stationId = 0;
        CheckSemanticReason(
            "REQUESTER_STATION_ZERO_REJECTED",
            message,
            "invalid_ssem_requester_station_id");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().requester->sequenceNumber =
            128;
        CheckSemanticReason(
            "REQUESTER_SEQUENCE_128_REJECTED",
            message,
            "ssem_requester_sequence_out_of_range");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().estimatedArrival =
            SsemUtcTime{527040, 0};
        CheckSemanticReason(
            "INVALID_ESTIMATED_ARRIVAL_MINUTE_REJECTED",
            message,
            "invalid_ssem_estimated_arrival");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().estimatedArrival =
            SsemUtcTime{12346, 60000};
        CheckSemanticReason(
            "INVALID_ESTIMATED_ARRIVAL_DSECOND_REJECTED",
            message,
            "invalid_ssem_estimated_arrival");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().status =
            SsemResponseStatus::Unknown;
        CheckSemanticReason(
            "UNKNOWN_STATUS_0_REJECTED",
            message,
            "unknown_ssem_status");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(8);
        CheckSemanticReason(
            "EXTENSIBLE_STATUS_8_REJECTED",
            message,
            "unsupported_ssem_status");
    }

    {
        auto message = MakeMessage();
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(255);
        CheckSemanticReason(
            "EXTENSIBLE_STATUS_255_REJECTED",
            message,
            "unsupported_ssem_status");
    }
}

void TestSspValidator()
{
    using namespace ns3;

    {
        const auto verdict = SsemSspValidator::Validate({0x01});
        Check(
            "SSP_01_ALLOWED",
            verdict.allowed && verdict.reason == "authorized");
    }
    {
        const auto verdict = SsemSspValidator::Validate({});
        Check(
            "SSP_EMPTY_REJECTED",
            !verdict.allowed &&
                verdict.reason == "missing_ssem_ssp");
    }
    {
        const auto verdict = SsemSspValidator::Validate({0x00});
        Check(
            "SSP_00_REJECTED",
            !verdict.allowed &&
                verdict.reason == "invalid_ssem_ssp_version");
    }
    {
        const auto verdict = SsemSspValidator::Validate({0x02});
        Check(
            "SSP_02_REJECTED",
            !verdict.allowed &&
                verdict.reason == "invalid_ssem_ssp_version");
    }
    {
        const auto verdict = SsemSspValidator::Validate({0x01, 0x00});
        Check(
            "SSP_0100_REJECTED",
            !verdict.allowed &&
                verdict.reason == "invalid_ssem_ssp_length");
    }
    {
        const auto verdict = SsemSspValidator::Validate(
            {0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00});
        Check(
            "SSP_SREM_V3_REJECTED",
            !verdict.allowed &&
                verdict.reason == "invalid_ssem_ssp_length");
    }
}

bool RunPipeline(
    ns3::PacketContext& context,
    const std::vector<std::uint8_t>& bytes,
    ns3::SsemReplayContext& replay,
    CaptureConsumer& consumer,
    ns3::SsemMessage& message,
    ns3::SsemReceiveMetadata& metadata)
{
    return ns3::SsemRxPipeline::Process(
        context,
        bytes,
        message,
        metadata,
        replay,
        consumer);
}

void TestRxPipeline()
{
    using namespace ns3;

    const auto valid = MakeMessage();
    std::vector<std::uint8_t> validBytes;
    if (!Check("VALID_SSEM_FIXTURE_ENCODED", Encode(valid, validBytes)))
    {
        return;
    }

    {
        auto context = MakeVerifiedContext();
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check("AUTHORIZED_SSEM_ACCEPTED", result);
        Check(
            "AUTHORIZED_SSEM_REACHES_DELIVER",
            result &&
                context.pipelineStage == PipelineStage::DELIVER &&
                context.pipelineResult == PipelineResult::OK);
        Check(
            "AUTHORIZED_SSEM_PAYLOAD_TYPE_AND_BYTES_PRESERVED",
            context.payload.type == PayloadType::SSEM &&
                context.payload.bytes == validBytes);
        Check(
            "AUTHORIZED_SSEM_DELIVERED_ONCE",
            consumer.calls == 1 &&
                delivered.stationId == valid.stationId &&
                delivered.statuses.size() == 1);
        Check(
            "RX_METADATA_PRESERVED",
            metadata.receivedAtSimUs == 123456 &&
                metadata.senderStationId == valid.stationId &&
                metadata.senderNodeId == 7 &&
                metadata.itsAid == kSsemItsAid &&
                metadata.btpDestinationPort == kSsemBtpPort &&
                consumer.receivedMetadata.senderStationId == valid.stationId);
        Check(
            "AUTHORIZED_SSEM_REPLAY_STATE_RECORDED",
            replay.messages.size() == 1 &&
                replay.intersections.size() == 1);
    }

    auto expectPreVerifyFailure =
        [&](const char* label,
            const std::function<void(PacketContext&)>& mutate,
            const char* expectedReason)
        {
            auto context = MakeVerifiedContext();
            mutate(context);
            SsemReplayContext replay{};
            CaptureConsumer consumer{};
            SsemMessage delivered{};
            SsemReceiveMetadata metadata{};

            const bool result = RunPipeline(
                context,
                validBytes,
                replay,
                consumer,
                delivered,
                metadata);

            Check(label, !result);
            Check(
                (std::string(label) + "_REASON").c_str(),
                context.reason == expectedReason &&
                    context.pipelineStage == PipelineStage::VERIFY &&
                    context.pipelineResult == PipelineResult::FAIL);
            Check(
                (std::string(label) + "_NOT_DELIVERED").c_str(),
                consumer.calls == 0 && replay.messages.empty() &&
                    replay.intersections.empty());
        };

    expectPreVerifyFailure(
        "WRONG_BTP_PORT_REJECTED",
        [](PacketContext& context)
        {
            context.btpDestinationPort = 2007;
        },
        "wrong_ssem_btp_port");
    expectPreVerifyFailure(
        "WRONG_ITS_AID_REJECTED",
        [](PacketContext& context)
        {
            context.geonet.itsAid = 140;
        },
        "wrong_ssem_its_aid");
    expectPreVerifyFailure(
        "UNVERIFIED_ENVELOPE_REJECTED",
        [](PacketContext& context)
        {
            context.verificationPerformed = false;
            context.verificationSucceeded = false;
        },
        "ssem_security_verification_failed");
    expectPreVerifyFailure(
        "FAILED_VERIFICATION_REJECTED",
        [](PacketContext& context)
        {
            context.verificationSucceeded = false;
        },
        "ssem_security_verification_failed");
    expectPreVerifyFailure(
        "VERIFIED_AID_MISMATCH_REJECTED",
        [](PacketContext& context)
        {
            context.verifiedItsAid = 140;
        },
        "ssem_verified_its_aid_mismatch");

    {
        auto context = MakeVerifiedContext();
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};
        const std::vector<std::uint8_t> truncated{
            validBytes.begin(), validBytes.begin() + 1};

        const bool result = RunPipeline(
            context,
            truncated,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "DECODE_FAILURE_REJECTED",
            !result &&
                context.reason == "ssem_uper_decode_failed" &&
                context.pipelineStage == PipelineStage::DECODE &&
                context.pipelineResult == PipelineResult::FAIL &&
                consumer.calls == 0 && replay.messages.empty());
    }

    {
        auto context = MakeVerifiedContext();
        context.verifiedSsp.clear();
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "MISSING_AUTHENTICATED_SSP_REJECTED",
            !result &&
                context.reason == "missing_authenticated_ssem_ssp" &&
                context.pipelineResult == PipelineResult::FAIL &&
                consumer.calls == 0 && replay.messages.empty());
    }

    const std::vector<std::pair<std::vector<std::uint8_t>, const char*>>
        invalidSsps = {
            {{0x00}, "invalid_ssem_ssp_version"},
            {{0x02}, "invalid_ssem_ssp_version"},
            {{0x01, 0x00}, "invalid_ssem_ssp_length"},
            {{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00},
             "invalid_ssem_ssp_length"}};

    for (const auto& [ssp, expectedReason] : invalidSsps)
    {
        auto context = MakeVerifiedContext();
        context.verifiedSsp = ssp;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            ("SSP_" + std::to_string(ssp.front()) + "_PIPELINE_REJECTED").c_str(),
            !result && context.reason == expectedReason &&
                context.pipelineResult == PipelineResult::FAIL &&
                consumer.calls == 0 && replay.messages.empty());
    }

    {
        auto invalid = valid;
        invalid.statuses.front().packages.front().status =
            SsemResponseStatus::Unknown;
        std::vector<std::uint8_t> invalidBytes;
        if (Check(
                "UNKNOWN_STATUS_WIRE_ENCODED",
                Encode(invalid, invalidBytes)))
        {
            auto context = MakeVerifiedContext();
            SsemReplayContext replay{};
            CaptureConsumer consumer{};
            SsemMessage delivered{};
            SsemReceiveMetadata metadata{};

            const bool result = RunPipeline(
                context,
                invalidBytes,
                replay,
                consumer,
                delivered,
                metadata);

            Check(
                "UNKNOWN_STATUS_PIPELINE_REJECTED",
                !result &&
                    context.reason == "unknown_ssem_status" &&
                    context.pipelineStage == PipelineStage::DECODE &&
                    context.pipelineResult == PipelineResult::FAIL &&
                    consumer.calls == 0 &&
                    replay.messages.empty());
        }
    }

    {
        auto invalid = valid;
        invalid.statuses.front().packages.front().requester =
            std::nullopt;
        std::vector<std::uint8_t> invalidBytes;
        if (Check(
                "MISSING_REQUESTER_WIRE_ENCODED",
                Encode(invalid, invalidBytes)))
        {
            auto context = MakeVerifiedContext();
            SsemReplayContext replay{};
            CaptureConsumer consumer{};
            SsemMessage delivered{};
            SsemReceiveMetadata metadata{};

            const bool result = RunPipeline(
                context,
                invalidBytes,
                replay,
                consumer,
                delivered,
                metadata);

            Check(
                "MISSING_REQUESTER_PIPELINE_REJECTED",
                !result &&
                    context.reason == "missing_ssem_requester" &&
                    context.pipelineStage == PipelineStage::DECODE &&
                    context.pipelineResult == PipelineResult::FAIL &&
                    consumer.calls == 0 &&
                    replay.messages.empty());
        }
    }

    {
        auto context = MakeVerifiedContext();
        context.itsTimestampMs =
            GenerationMilliseconds() + kSsemTestMaximumAgeMs + 1;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "STALE_SSEM_REJECTED",
            !result && context.reason == "ssem_stale" &&
                context.pipelineStage == PipelineStage::DECODE &&
                context.pipelineResult == PipelineResult::DROP &&
                consumer.calls == 0 && replay.messages.empty());
    }

    {
        auto context = MakeVerifiedContext();
        context.itsTimestampMs =
            GenerationMilliseconds() + kSsemTestMaximumAgeMs;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};
        Check(
            "SSEM_AT_MAXIMUM_AGE_ACCEPTED",
            RunPipeline(
                context,
                validBytes,
                replay,
                consumer,
                delivered,
                metadata) &&
                consumer.calls == 1);
    }

    {
        auto context = MakeVerifiedContext();
        context.itsTimestampMs =
            GenerationMilliseconds() - kSsemTestMaximumFutureSkewMs;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};
        Check(
            "SSEM_AT_MAXIMUM_FUTURE_SKEW_ACCEPTED",
            RunPipeline(
                context,
                validBytes,
                replay,
                consumer,
                delivered,
                metadata) &&
                consumer.calls == 1);
    }

    {
        auto context = MakeVerifiedContext();
        context.itsTimestampMs =
            GenerationMilliseconds() - kSsemTestMaximumFutureSkewMs - 1;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "FUTURE_SSEM_REJECTED",
            !result && context.reason == "ssem_future" &&
                context.pipelineStage == PipelineStage::DECODE &&
                context.pipelineResult == PipelineResult::DROP &&
                consumer.calls == 0 && replay.messages.empty());
    }

    {
        auto context = MakeVerifiedContext();
        context.itsTimestampMs = -1;
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "MISSING_RX_ITS_TIME_REJECTED",
            !result &&
                context.reason ==
                    "ssem_receive_its_timestamp_unavailable" &&
                context.pipelineResult == PipelineResult::DROP &&
                consumer.calls == 0 && replay.messages.empty());
    }

    // Replay through the pipeline, including rejection without delivery.
    {
        auto sequenced = valid;
        sequenced.sequenceNumber = 5;
        sequenced.statuses.front().sequenceNumber = 5;
        std::vector<std::uint8_t> sequencedBytes;
        if (!Encode(sequenced, sequencedBytes))
        {
            Check("REPLAY_BASELINE_ENCODED", false);
            return;
        }

        auto context = MakeVerifiedContext();
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        Check(
            "PIPELINE_REPLAY_BASELINE_ACCEPTED",
            RunPipeline(
                context,
                sequencedBytes,
                replay,
                consumer,
                delivered,
                metadata) &&
                consumer.calls == 1);
        const SsemReplayContext before = replay;

        {
            auto duplicateContext = MakeVerifiedContext();
            const bool result = RunPipeline(
                duplicateContext,
                sequencedBytes,
                replay,
                consumer,
                delivered,
                metadata);
            Check(
                "PIPELINE_DUPLICATE_REJECTED_WITHOUT_MUTATION",
                !result &&
                    duplicateContext.reason == "ssem_duplicate" &&
                    duplicateContext.pipelineStage ==
                        PipelineStage::REPLAY &&
                    duplicateContext.pipelineResult ==
                        PipelineResult::DROP &&
                    consumer.calls == 1 &&
                    SameReplay(replay, before));
        }

        {
            auto conflict = sequenced;
            conflict.statuses.front().packages.front().status =
                SsemResponseStatus::Rejected;
            std::vector<std::uint8_t> conflictBytes;
            if (!Encode(conflict, conflictBytes))
            {
                Check("PIPELINE_CONFLICT_ENCODED", false);
                return;
            }
            auto conflictContext = MakeVerifiedContext();
            const bool result = RunPipeline(
                conflictContext,
                conflictBytes,
                replay,
                consumer,
                delivered,
                metadata);
            Check(
                "PIPELINE_CONFLICT_REJECTED_WITHOUT_MUTATION",
                !result &&
                    conflictContext.reason == "ssem_replay_conflict" &&
                    conflictContext.pipelineStage ==
                        PipelineStage::REPLAY &&
                    conflictContext.pipelineResult ==
                        PipelineResult::DROP &&
                    consumer.calls == 1 &&
                    SameReplay(replay, before));
        }

        {
            auto older = sequenced;
            older.sequenceNumber = 4;
            older.statuses.front().sequenceNumber = 4;
            std::vector<std::uint8_t> olderBytes;
            if (!Encode(older, olderBytes))
            {
                Check("PIPELINE_OUT_OF_ORDER_ENCODED", false);
                return;
            }
            auto olderContext = MakeVerifiedContext();
            const bool result = RunPipeline(
                olderContext,
                olderBytes,
                replay,
                consumer,
                delivered,
                metadata);
            Check(
                "PIPELINE_OUT_OF_ORDER_REJECTED_WITHOUT_MUTATION",
                !result &&
                    olderContext.reason == "ssem_out_of_order" &&
                    olderContext.pipelineStage ==
                        PipelineStage::REPLAY &&
                    olderContext.pipelineResult ==
                        PipelineResult::DROP &&
                    consumer.calls == 1 &&
                    SameReplay(replay, before));
        }
    }

    {
        auto context = MakeVerifiedContext();
        SsemReplayContext replay{};
        CaptureConsumer consumer{};
        consumer.accept = false;
        SsemMessage delivered{};
        SsemReceiveMetadata metadata{};

        const bool result = RunPipeline(
            context,
            validBytes,
            replay,
            consumer,
            delivered,
            metadata);

        Check(
            "CONSUMER_REJECTION_REPORTED",
            !result && context.reason == "ssem_consumer_rejected" &&
                context.pipelineStage == PipelineStage::DELIVER &&
                context.pipelineResult == PipelineResult::FAIL &&
                consumer.calls == 1 && replay.messages.size() == 1);
    }
}

} // namespace

int main()
{
    TestSemanticValidation();
    TestSspValidator();
    TestRxPipeline();

    std::cout << "SSEM_SEMANTIC_VALIDATION_PASSED=" << passed << '\n';
    std::cout << "SSEM_SEMANTIC_VALIDATION_FAILED=" << failed << '\n';
    std::cout << "SSEM_SEMANTIC_VALIDATION="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';
    return failed == 0 ? 0 : 1;
}
