#include "vanetza_integration/vam/codec/vam_uper_decoder.h"
#include "vanetza_integration/vam/codec/vam_uper_encoder.h"
#include "vanetza_integration/vam/reception/vam_reception_queue.h"
#include "vanetza_integration/vam/replay/vam_replay_context.h"
#include "vanetza_integration/vam/types/vam_input.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace
{

using namespace vanetza_integration::vam;

bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

bool Near(double lhs, double rhs, double tolerance = 1e-6)
{
    return std::abs(lhs - rhs) <= tolerance;
}

VamInput MakePedestrianInput()
{
    VamInput input{};
    input.originatingStation.stationId.value = 9001;
    input.vruProfile = VruProfile::Pedestrian;
    input.vruRole.role =
        vanetza_integration::vru::role::VruRoleStatus::On;
    input.vruRole.vbs =
        vanetza_integration::vru::role::VbsState::ActiveStandalone;

    input.generationTimeIts = std::chrono::microseconds{123456000};
    input.referencePositionTimeIts =
        std::chrono::microseconds{123445000};

    input.referencePosition.latitudeDeg = 41.42528995;
    input.referencePosition.longitudeDeg = -8.43407620;
    input.referencePosition.altitudeMeters = std::nullopt;

    input.highFrequencyState.headingDeg = 90.0;
    input.highFrequencyState.speedMps = 5.12;
    input.highFrequencyState.longitudinalAccelerationMps2 = -0.3;

    VamLowFrequencyAttributes lowFrequency{};
    lowFrequency.subProfileLabel = "ordinary_pedestrian";
    input.lowFrequencyAttributes = lowFrequency;

    return input;
}

bool TestDecoderRoundTrip()
{
    bool passed = true;

    const VamInput input = MakePedestrianInput();
    VamUperEncodeOptions options{};
    options.includeLowFrequencyContainer = true;

    const VamUperEncodeResult encoded =
        VamUperEncoder::Encode(input, options);

    passed = Check(
        encoded.success && !encoded.bytes.empty(),
        "DECODER_TEST_INPUT_ENCODED") && passed;

    if (!encoded.success)
    {
        std::cerr << "ENCODE_ERROR=" << encoded.error << '\n';
        return false;
    }

    constexpr std::int64_t kReceivedAtUnixMs = 1765000000000LL;
    constexpr std::int64_t kItsNowMs = 123445LL;

    const VamUperDecodeResult decoded =
        VamUperDecoder::Decode(
            encoded.bytes,
            kReceivedAtUnixMs,
            kItsNowMs);

    passed = Check(
        decoded.success && decoded.message.has_value(),
        "DECODER_ACCEPTS_ENCODED_PROFILE1") && passed;

    if (!decoded.success || !decoded.message)
    {
        std::cerr << "DECODE_ERROR=" << decoded.error << '\n';
        return false;
    }

    const VamMessage& message = *decoded.message;

    passed = Check(
        message.originatingStation.stationId.value == 9001 &&
        message.vruProfile == VruProfile::Pedestrian &&
        message.receivedAtUnixMs == kReceivedAtUnixMs,
        "DECODER_PRESERVES_IDENTITY_AND_RECEIVE_TIME") && passed;

    const auto generationTimeMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            message.generationTimeIts)
            .count();

    passed = Check(
        generationTimeMs == 123445LL,
        "DECODER_RECOVERS_ABSOLUTE_GENERATION_TIME") && passed;

    passed = Check(
        message.referencePosition.latitudeDeg.has_value() &&
        message.referencePosition.longitudeDeg.has_value() &&
        Near(*message.referencePosition.latitudeDeg, 41.425290) &&
        Near(*message.referencePosition.longitudeDeg, -8.4340762),
        "DECODER_PRESERVES_REFERENCE_POSITION") && passed;

    passed = Check(
        !message.referencePosition.altitudeMeters.has_value(),
        "DECODER_PRESERVES_UNAVAILABLE_ALTITUDE") && passed;

    passed = Check(
        message.highFrequencyState.headingDeg.has_value() &&
        message.highFrequencyState.speedMps.has_value() &&
        message.highFrequencyState
            .longitudinalAccelerationMps2.has_value() &&
        Near(*message.highFrequencyState.headingDeg, 90.0) &&
        Near(*message.highFrequencyState.speedMps, 5.12, 1e-9) &&
        Near(
            *message.highFrequencyState
                 .longitudinalAccelerationMps2,
            -0.3,
            1e-9),
        "DECODER_PRESERVES_HIGH_FREQUENCY_STATE") && passed;

    passed = Check(
        message.lowFrequencyAttributes.has_value() &&
        message.lowFrequencyAttributes->subProfileLabel ==
            "ordinary_pedestrian",
        "DECODER_PRESERVES_LOW_FREQUENCY_CONTAINER") && passed;

    return passed;
}

bool TestDecoderRejections()
{
    bool passed = true;

    const VamUperDecodeResult empty =
        VamUperDecoder::Decode({}, 1, 1);

    passed = Check(
        !empty.success && !empty.error.empty(),
        "DECODER_REJECTS_EMPTY_PAYLOAD") && passed;

    const VamUperDecodeResult negativeTime =
        VamUperDecoder::Decode({0x01, 0x02}, 1, -1);

    passed = Check(
        !negativeTime.success,
        "DECODER_REJECTS_NEGATIVE_ITS_TIME") && passed;

    const VamInput input = MakePedestrianInput();
    VamUperEncodeOptions options{};
    options.includeLowFrequencyContainer = false;
    const VamUperEncodeResult encoded =
        VamUperEncoder::Encode(input, options);

    if (!encoded.success)
    {
        return Check(false, "DECODER_TEST_PAYLOAD_ENCODED");
    }

    std::vector<std::uint8_t> trailing = encoded.bytes;
    trailing.push_back(0x00);

    const VamUperDecodeResult trailingResult =
        VamUperDecoder::Decode(trailing, 1, 123445);

    passed = Check(
        !trailingResult.success,
        "DECODER_REJECTS_TRAILING_BYTES") && passed;

    const VamUperDecodeResult noLowFrequency =
        VamUperDecoder::Decode(
            encoded.bytes,
            1,
            123445);

    passed = Check(
        noLowFrequency.success &&
        noLowFrequency.message.has_value() &&
        !noLowFrequency.message->lowFrequencyAttributes.has_value(),
        "DECODER_ACCEPTS_ABSENT_LOW_FREQUENCY_CONTAINER") && passed;

    return passed;
}

bool TestReplayContext()
{
    bool passed = true;

    ns3::VamReplayContext replay;
    const std::vector<std::uint8_t> payload{1, 2, 3};
    const std::vector<std::uint8_t> emptyPayload{};

    passed = Check(
        replay.AcceptIfNew(7, emptyPayload, 1000) ==
            ns3::VamReplayDecision::InvalidPayload,
        "REPLAY_REJECTS_EMPTY_PAYLOAD") && passed;

    passed = Check(
        replay.AcceptIfNew(7, payload, 1000) ==
            ns3::VamReplayDecision::Accepted,
        "REPLAY_ACCEPTS_FIRST_OCCURRENCE") && passed;

    passed = Check(
        replay.AcceptIfNew(7, payload, 1001) ==
            ns3::VamReplayDecision::Duplicate,
        "REPLAY_REJECTS_EXACT_DUPLICATE") && passed;

    passed = Check(
        replay.AcceptIfNew(8, payload, 1002) ==
            ns3::VamReplayDecision::Accepted,
        "REPLAY_SCOPES_KEY_TO_STATION") && passed;

    passed = Check(
        replay.AcceptIfNew(7, payload, 5'001'000) ==
            ns3::VamReplayDecision::Accepted,
        "REPLAY_ACCEPTS_AFTER_TTL_EXPIRY") && passed;

    ns3::VamReplayContext bounded;
    constexpr std::size_t kLimit =
        ns3::VamReplayContext::kMaximumFingerprints;

    for (std::size_t index = 0; index < kLimit; ++index)
    {
        const std::vector<std::uint8_t> distinct{
            static_cast<std::uint8_t>(index & 0xffU),
            static_cast<std::uint8_t>((index >> 8) & 0xffU),
            static_cast<std::uint8_t>((index >> 16) & 0xffU)};

        if (bounded.AcceptIfNew(1, distinct, 1000) !=
            ns3::VamReplayDecision::Accepted)
        {
            passed = Check(false, "REPLAY_ACCEPTS_WITHIN_CAPACITY");
            return passed;
        }
    }

    const std::vector<std::uint8_t> overflowPayload{0xa1, 0xb2, 0xc3};

    passed = Check(
        bounded.AcceptIfNew(1, overflowPayload, 1000) ==
            ns3::VamReplayDecision::CapacityExceeded,
        "REPLAY_REJECTS_NEW_FINGERPRINT_AT_CAPACITY") && passed;

    const std::vector<std::uint8_t> oldest{
        0x00, 0x00, 0x00};

    passed = Check(
        bounded.AcceptIfNew(1, oldest, 1000) ==
            ns3::VamReplayDecision::Duplicate,
        "REPLAY_RETAINS_OLDEST_FINGERPRINT_AT_CAPACITY") && passed;

    passed = Check(
        bounded.AcceptIfNew(1, overflowPayload, 5'001'000) ==
            ns3::VamReplayDecision::Accepted,
        "REPLAY_REUSES_CAPACITY_AFTER_MONOTONIC_TTL") && passed;

    passed = Check(
        bounded.AcceptIfNew(1, oldest, 5'001'000) ==
            ns3::VamReplayDecision::Accepted,
        "REPLAY_EXPIRES_OLDEST_FINGERPRINT_AFTER_TTL") && passed;

    return passed;
}

bool TestReceptionQueue()
{
    bool passed = true;

    ns3::VamReceptionQueue queue;

    for (std::size_t index = 0; index < ns3::VamReceptionQueue::kCapacity;
         ++index)
    {
        VamMessage message{};
        message.originatingStation.stationId =
            VamStationId{static_cast<std::uint32_t>(index + 1)};

        if (!queue.TryPush(message))
        {
            passed = Check(false, "RECEPTION_ACCEPTS_WITHIN_CAPACITY");
            return passed;
        }
    }

    passed = Check(
        queue.Size() == ns3::VamReceptionQueue::kCapacity &&
        !queue.CanAccept(),
        "RECEPTION_REPORTS_FULL_CAPACITY") && passed;

    VamMessage overflow{};
    passed = Check(
        !queue.TryPush(overflow),
        "RECEPTION_REJECTS_OVERFLOW") && passed;

    VamMessage popped{};
    passed = Check(
        queue.TryPop(popped) &&
        popped.originatingStation.stationId.value == 1,
        "RECEPTION_POPS_IN_FIFO_ORDER") && passed;

    passed = Check(
        queue.CanAccept(),
        "RECEPTION_CAPACITY_RECOVERED_AFTER_POP") && passed;

    return passed;
}

} // namespace

int main()
{
    bool passed = true;

    passed = TestDecoderRoundTrip() && passed;
    passed = TestDecoderRejections() && passed;
    passed = TestReplayContext() && passed;
    passed = TestReceptionQueue() && passed;

    if (passed)
    {
        std::cout << "VAM_RX_PRIMITIVES_TESTS=PASS\n";
        return 0;
    }

    std::cout << "VAM_RX_PRIMITIVES_TESTS=FAIL\n";
    return 1;
}
