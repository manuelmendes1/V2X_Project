#pragma once

#include "vanetza_integration/vam/types/vam_message.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vanetza_integration
{
namespace vam
{

struct VamUperDecodeResult
{
    bool success{false};
    std::optional<VamMessage> message;
    std::string error;
};

class VamUperDecoder
{
public:
    // Decodes the supported VAM R2 Profile 1 (pedestrian) subset, including
    // the cluster information and operation containers.
    //
    // receivedAtUnixMs is local reception metadata and is never read from
    // the encoded VAM. itsNowMs is the receiver's current ITS timestamp in
    // milliseconds and is used only to recover the absolute generation time
    // from the 16-bit GenerationDeltaTime.
    //
    // Unsupported containers, reserved values and trailing bytes are
    // rejected instead of being silently discarded.
    static VamUperDecodeResult Decode(
        const std::vector<std::uint8_t>& payload,
        std::int64_t receivedAtUnixMs,
        std::int64_t itsNowMs);
};

} // namespace vam
} // namespace vanetza_integration
