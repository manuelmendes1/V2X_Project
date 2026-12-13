#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/rx/rx_unpack/rx_unpack.h"
#include "vanetza_integration/wrappers/vanetza/cam/vanetza_cam_codec.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "[PASS] " : "[FAIL] ")
              << name << '\n';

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

std::vector<std::uint8_t> EncodeCam()
{
    CamInput input{};
    input.stationId = 4242;
    input.latitude = 38.7223;
    input.longitude = -9.1393;
    input.speed = 12.5;
    input.heading = 90.0;
    input.acceleration = 0.5;
    input.generationDeltaTime = 1000;

    const auto encoded = VanetzaCamCodec::Encode(input);

    if (!encoded.success)
    {
        return {};
    }

    return encoded.bytes;
}

} // namespace

int main()
{
    bool ok = true;

    const auto encoded = EncodeCam();
    ok &= Check(
        "CAM_FRAMING_FIXTURE_ENCODED",
        !encoded.empty());

    if (encoded.empty())
    {
        std::cout << "CAM_RX_FRAMING=FAIL\n";
        return 1;
    }

    // Exact CAM payload: the UPER boundary consumes the whole buffer.
    {
        ns3::PacketContext context{};
        CamPayloadParts frame{};

        const bool accepted =
            RxUnpack::ExtractRaw(
                context,
                encoded,
                frame);

        ok &= Check(
            "CAM_FRAMING_EXACT_ACCEPTED",
            accepted);

        ok &= Check(
            "CAM_FRAMING_EXACT_PAYLOAD",
            frame.payload == encoded);

        ok &= Check(
            "CAM_FRAMING_EXACT_NO_SIGNATURE",
            frame.signature.empty());
    }

    // Legacy trailing application signature: the CAM boundary is still the
    // UPER-consumed prefix, never the full buffer.
    {
        auto withSignature = encoded;
        withSignature.insert(
            withSignature.end(),
            {0xDEu, 0xADu, 0xBEu, 0xEFu});

        ns3::PacketContext context{};
        CamPayloadParts frame{};

        const bool accepted =
            RxUnpack::ExtractRaw(
                context,
                withSignature,
                frame);

        ok &= Check(
            "CAM_FRAMING_TRAILING_ACCEPTED",
            accepted);

        ok &= Check(
            "CAM_FRAMING_TRAILING_SPLIT",
            frame.payload == encoded &&
                frame.signature.size() == 4);
    }

    // Trailing zero octets are still signature bytes, not UPER padding.
    {
        auto withZeroSignature = encoded;
        withZeroSignature.insert(withZeroSignature.end(), 4, 0x00u);

        ns3::PacketContext context{};
        CamPayloadParts frame{};
        const bool accepted =
            RxUnpack::ExtractRaw(context, withZeroSignature, frame);

        ok &= Check(
            "CAM_FRAMING_ZERO_SIGNATURE_ACCEPTED",
            accepted);

        ok &= Check(
            "CAM_FRAMING_ZERO_SIGNATURE_PRESERVED",
            frame.payload == encoded &&
                frame.signature == std::vector<std::uint8_t>(4, 0x00u));
    }

    // A truncated CAM must fail closed at the codec boundary.
    {
        auto truncated = encoded;
        truncated.resize(encoded.size() / 2);

        ns3::PacketContext context{};
        CamPayloadParts frame{};

        const bool accepted =
            RxUnpack::ExtractRaw(
                context,
                truncated,
                frame);

        ok &= Check(
            "CAM_FRAMING_TRUNCATED_REJECTED",
            !accepted);

        ok &= Check(
            "CAM_FRAMING_TRUNCATED_REASON",
            context.reason == "cam_decode_failed" ||
                context.reason == "cam_size_exceeds_buffer");
    }

    // An empty buffer is rejected before decoding.
    {
        ns3::PacketContext context{};
        CamPayloadParts frame{};

        const bool accepted =
            RxUnpack::ExtractRaw(
                context,
                {},
                frame);

        ok &= Check(
            "CAM_FRAMING_EMPTY_REJECTED",
            !accepted &&
                context.reason == "empty_buffer");
    }

    // Arbitrary bytes must not produce a partially decoded CAM.
    {
        const std::vector<std::uint8_t> garbage(
            8,
            0xFFu);

        ns3::PacketContext context{};
        CamPayloadParts frame{};

        const bool accepted =
            RxUnpack::ExtractRaw(
                context,
                garbage,
                frame);

        ok &= Check(
            "CAM_FRAMING_GARBAGE_REJECTED",
            !accepted &&
                !context.reason.empty());
    }

    std::cout << "CAM_RX_FRAMING_PASSED=" << passed << '\n';
    std::cout << "CAM_RX_FRAMING_FAILED=" << failed << '\n';
    std::cout << "CAM_RX_FRAMING="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
