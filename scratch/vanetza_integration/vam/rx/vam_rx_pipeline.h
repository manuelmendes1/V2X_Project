#pragma once

#include <cstdint>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/vam/reception/vam_reception_queue.h"
#include "vanetza_integration/vam/replay/vam_replay_context.h"
#include "vanetza_integration/vam/types/vam_message.h"

namespace ns3
{

class VamRxPipeline
{
public:
    // Completes the VAM receive pipeline after the GeoNetworking router has
    // delivered the application payload:
    //
    //   GEONET_RX -> BTP_RX -> VERIFY -> DECODE -> freshness ->
    //   identity binding -> REPLAY -> RECEPTION -> DELIVER
    //
    // Cryptographic verification is produced upstream by the Vanetza
    // security entity; this pipeline consumes and enforces that result.
    static bool Process(
        PacketContext& context,
        const std::vector<std::uint8_t>& payload,
        vanetza_integration::vam::VamMessage& message,
        std::int64_t receivedAtUnixMs,
        VamReplayContext& replay,
        VamReceptionQueue& receptionQueue);
};

} // namespace ns3
