#include "ns3_access_adapter.h"

#include "vanetza_integration/context/vehicle_state.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/core/packet_id_tag/packet_id_tag.h"
#include "vanetza_integration/transport/geo_net_link.h"

#include "ns3/ipv4-address.h"
#include "ns3/log.h"
#include "ns3/packet.h"
#include "ns3/event-id.h"
#include "ns3/simulator.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-phy.h"

#include <vanetza/access/data_request.hpp>
#include <vanetza/common/archives.hpp>
#include <vanetza/common/byte_buffer.hpp>
#include <vanetza/common/its_aid.hpp>
#include <vanetza/geonet/address.hpp>
#include <vanetza/geonet/basic_header.hpp>
#include <vanetza/geonet/beacon_header.hpp>
#include <vanetza/geonet/common_header.hpp>
#include <vanetza/geonet/gbc_header.hpp>
#include <vanetza/geonet/shb_header.hpp>
#include <vanetza/geonet/dcc_field.hpp>
#include <vanetza/geonet/header_type.hpp>
#include <vanetza/geonet/header_variant.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/parser.hpp>
#include <vanetza/geonet/position_vector.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/geonet/timestamp.hpp>
#include <vanetza/net/chunk_packet.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/Ieee1609Dot2Data.h>
#include <vanetza/asn1/support/oer_decoder.h>

#include <boost/variant/get.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>


namespace ns3 {


struct AccessAdapterLifetimeState
{
    struct PendingEvent
    {
        EventId event;
        std::shared_ptr<PacketContext> context;
        std::shared_ptr<TxCompletion> completion;
    };

    bool closed{false};
    std::uint64_t nextEventId{1};
    std::unordered_map<std::uint64_t, PendingEvent> pending;
};

namespace {

void
ScheduleTrackedAccessEvent(
    const std::shared_ptr<AccessAdapterLifetimeState>& state,
    std::int64_t delayUs,
    std::function<void()> callback,
    std::shared_ptr<PacketContext> context = {},
    std::shared_ptr<TxCompletion> completion = {})
{
    if (!state || state->closed)
    {
        const auto nowUs = Simulator::Now().GetMicroSeconds();

        if (context)
        {
            context->MarkFailure();
            context->reason = "access_adapter_shutdown";
        }

        if (completion)
        {
            completion->Complete({
                TxCompletionStatus::Failure,
                nowUs,
                "access_adapter_shutdown"
            });
        }

        return;
    }

    const std::uint64_t eventId = state->nextEventId++;
    const std::weak_ptr<AccessAdapterLifetimeState> weakState = state;

    const EventId event = Simulator::Schedule(
        MicroSeconds(delayUs),
        [weakState, eventId, callback = std::move(callback)]() mutable
        {
            const auto activeState = weakState.lock();
            if (!activeState || activeState->closed)
            {
                return;
            }

            const auto pending = activeState->pending.find(eventId);
            if (pending == activeState->pending.end())
            {
                return;
            }

            // Remove the event before running user/transport code.
            // This makes reentrant Shutdown() safe.
            activeState->pending.erase(pending);

            if (callback)
            {
                callback();
            }
        });

    state->pending.emplace(
        eventId,
        AccessAdapterLifetimeState::PendingEvent{
            event,
            std::move(context),
            std::move(completion)
        });
}


    const char* LayerName(vanetza::OsiLayer layer)
    {
        switch (layer)
        {
            case vanetza::OsiLayer::Physical:
                return "Physical";

            case vanetza::OsiLayer::Link:
                return "Link";

            case vanetza::OsiLayer::Network:
                return "Network";

            case vanetza::OsiLayer::Transport:
                return "Transport";

            case vanetza::OsiLayer::Session:
                return "Session";

            case vanetza::OsiLayer::Presentation:
                return "Presentation";

            case vanetza::OsiLayer::Application:
                return "Application";
        }

        return "Unknown";
    }


    std::string
    HexDump(
        const std::vector<uint8_t>& data,
        std::size_t bytesPerLine = 16)
    {
        std::ostringstream oss;

        oss << std::hex << std::setfill('0');

        for (std::size_t i = 0;
             i < data.size();
             ++i)
        {
            if (i % bytesPerLine == 0)
            {
                if (i != 0)
                {
                    oss << '\n';
                }

                oss << std::setw(4)
                    << i
                    << ": ";
            }

            oss << std::setw(2)
                << static_cast<unsigned>(data[i])
                << ' ';
        }

        return oss.str();
    }


    std::string
    NextHeaderBasicToString(uint8_t nh)
    {
        switch (nh)
        {
            case 0:
                return "ANY";

            case 1:
                return "COMMON_HEADER";

            case 2:
                return "SECURED_PACKET";

            default:
                return "UNKNOWN";
        }
    }


    /**
     * Extract the GeoNetworking payload contained in a secured V3 packet.
     *
     * Wire layout:
     *
     *     Basic Header
     *         ->
     *     SecuredMessage V3
     *         ->
     *     SecuredMessage::payload()
     *         ->
     *     GeoNetworking payload
     *
     * No fixed SecuredMessage size or fixed Common Header offset is used.
     */
    bool
    ExtractSecuredV3GeoNetworkingPayload(
        const std::vector<uint8_t>& networkBytes,
        vanetza::ByteBuffer& geoNetworkingPayload,
        vanetza::ItsAid& itsAid)
    {
        constexpr std::size_t basicHeaderSize = 4;

        geoNetworkingPayload.clear();
        itsAid = 0;

        if (networkBytes.size() <= basicHeaderSize)
        {
            return false;
        }

        const uint8_t firstOctet =
            networkBytes[0];

        const uint8_t version =
            (firstOctet >> 4) & 0x0F;

        const uint8_t nextHeader =
            firstOctet & 0x0F;

        if (version != 1 ||
            nextHeader != 2)
        {
            return false;
        }

        const std::vector<uint8_t> securedBytes(
            networkBytes.begin() + basicHeaderSize,
            networkBytes.end());

        if (securedBytes.empty())
        {
            return false;
        }

        const std::string serialized(
            reinterpret_cast<const char*>(
                securedBytes.data()),
            securedBytes.size());

        std::istringstream input(
            serialized,
            std::ios::binary);

        vanetza::InputArchive archive(input);

        vanetza::security::v3::SecuredMessage securedMessage;

        try
        {
            const std::size_t consumed =
                vanetza::security::v3::deserialize(
                    archive,
                    securedMessage);

            if (consumed == 0)
            {
                return false;
            }

            if (!archive.is_good())
            {
                return false;
            }

            if (archive.remaining_bytes() != 0)
            {
                return false;
            }
        }
        catch (...)
        {
            return false;
        }

        itsAid =
            securedMessage.its_aid();

        const vanetza::PacketVariant payload =
            securedMessage.payload();

        boost::apply_visitor(
            [&geoNetworkingPayload](const auto& packet)
            {
                using Packet =
                    std::decay_t<decltype(packet)>;

                if constexpr (
                    std::is_same_v<
                        Packet,
                        vanetza::CohesivePacket>)
                {
                    const auto range =
                        packet[
                            vanetza::OsiLayer::Network];

                    geoNetworkingPayload.assign(
                        range.begin(),
                        range.end());
                }
                else
                {
                    packet[
                        vanetza::OsiLayer::Network]
                        .convert(geoNetworkingPayload);
                }
            },
            payload);

        return !geoNetworkingPayload.empty();
    }


    /**
     * Validate the complete GeoNetworking payload before ACCESS_TX is allowed
     * to schedule a UDP send. The input starts at the Common Header. In the
     * secured case it also contains the BTP/application payload; in the
     * unsecured case those bytes remain in their ChunkPacket OSI layers.
     */
    bool
    ValidateGeoNetworkingPayloadTx(
        const vanetza::ByteBuffer& geoNetworkingPayload,
        const std::vector<uint8_t>& networkBytes,
        const vanetza::geonet::MIB& mib,
        bool securedPacket,
        std::size_t transportSize,
        std::size_t applicationSize,
        std::size_t frameSize,
        std::string& failureReason)
    {
        using namespace vanetza::geonet;

        constexpr std::size_t basicHeaderSize = BasicHeader::length_bytes;
        constexpr std::size_t commonHeaderSize = CommonHeader::length_bytes;
        constexpr std::size_t btpBHeaderSize = 4;
        constexpr std::size_t geoAngleScale = 10000000;

        const auto fail = [&failureReason](
            const std::string& reason,
            const std::string& detail)
        {
            failureReason = reason;
            NS_LOG_UNCOND(
                "[GEONET_TX] RESULT=FAIL reason="
                << reason << " detail=" << detail);
            return false;
        };

        if (networkBytes.size() < basicHeaderSize)
        {
            return fail(
                "geonet_common_header_validation_failed",
                "network_layer_shorter_than_basic_header");
        }

        std::size_t expectedFrameSize = networkBytes.size();
        if (!securedPacket)
        {
            if (transportSize >
                    std::numeric_limits<std::size_t>::max() - expectedFrameSize ||
                applicationSize >
                    std::numeric_limits<std::size_t>::max() -
                        expectedFrameSize - transportSize)
            {
                return fail(
                    "geonet_common_header_validation_failed",
                    "outer_layer_size_overflow");
            }

            expectedFrameSize += transportSize + applicationSize;
        }
        else if (transportSize != 0 || applicationSize != 0)
        {
            return fail(
                "geonet_common_header_validation_failed",
                "secured_payload_has_unencapsulated_outer_layers");
        }

        if (frameSize != expectedFrameSize)
        {
            return fail(
                "geonet_common_header_validation_failed",
                "serialized_frame_size_mismatch");
        }

        Parser parser(
            geoNetworkingPayload.begin(),
            geoNetworkingPayload.end());
        CommonHeader common;

        if (parser.parse_common(common) != commonHeaderSize)
        {
            // Preserve the established secured-payload failure contract:
            // a structurally valid V3 envelope can still carry bytes that do
            // not contain a decodable GeoNetworking Common Header.
            return fail(
                securedPacket
                    ? "secured_geo_payload_common_parse_failed"
                    : "geonet_common_header_validation_failed",
                "common_header_parse_failed");
        }

        const bool isBeacon =
            common.header_type == HeaderType::Beacon;
        const bool isShb =
            common.header_type == HeaderType::TSB_Single_Hop;
        const bool isGbcCircle =
            common.header_type == HeaderType::GeoBroadcast_Circle;

        if (!isBeacon && !isShb && !isGbcCircle)
        {
            return fail(
                "unsupported_geonet_header_type",
                "header_type=" + std::to_string(
                    static_cast<unsigned>(common.header_type)));
        }

        const NextHeaderCommon expectedNextHeader =
            isBeacon ? NextHeaderCommon::Any : NextHeaderCommon::BTP_B;
        const uint8_t expectedFlags = mib.itsGnIsMobile ? 0x80 : 0x00;
        const uint8_t basicHopLimit = networkBytes[3];

        if (common.next_header != expectedNextHeader ||
            common.reserved1.raw() != 0 ||
            common.reserved2 != 0 ||
            common.flags != expectedFlags)
        {
            return fail(
                "geonet_common_header_validation_failed",
                "next_header_reserved_or_flags_invalid");
        }

        // TrafficClass is an opaque 8-bit value at this boundary. Do not
        // restrict it to zero: Vanetza carries SCF, channel-offload and TC-ID.
        if (isBeacon || isShb)
        {
            // Router::create_beacon_pdu() and create_shb_pdu() both set
            // Basic Hop Limit and Common Maximum Hop Limit to one.
            if (basicHopLimit != 1 || common.maximum_hop_limit != 1)
            {
                return fail(
                    "geonet_common_header_validation_failed",
                    "beacon_or_shb_hop_limit_must_be_one");
            }
        }
        else
        {
            // GBC may use the MIB default or a request override. Its
            // remaining Basic Hop Limit cannot exceed the original maximum.
            if (common.maximum_hop_limit == 0 ||
                basicHopLimit == 0 ||
                basicHopLimit > common.maximum_hop_limit)
            {
                return fail(
                    "geonet_common_header_validation_failed",
                    "basic_hop_limit_exceeds_gbc_maximum");
            }
        }

        HeaderVariant extended;
        const std::size_t extendedBytes =
            parser.parse_extended(extended, common.header_type);
        if (extendedBytes == 0)
        {
            const std::string reason = isBeacon
                ? "geonet_beacon_header_validation_failed"
                : (isShb
                    ? "geonet_shb_header_validation_failed"
                    : "geonet_gbc_header_validation_failed");
            return fail(reason, "extended_header_parse_failed");
        }

        const std::size_t parsedHeaderBytes = parser.parsed_bytes();
        if (parsedHeaderBytes != commonHeaderSize + extendedBytes)
        {
            const std::string reason = isBeacon
                ? "geonet_beacon_header_validation_failed"
                : (isShb
                    ? "geonet_shb_header_validation_failed"
                    : "geonet_gbc_header_validation_failed");
            return fail(reason, "unexpected_extended_header_length");
        }

        // Check the source Long Position Vector using Vanetza's own semantic
        // validator rather than duplicating coordinate/heading constraints.
        bool sourcePositionValid = false;
        if (isBeacon)
        {
            const auto* beacon = boost::get<BeaconHeader>(&extended);
            sourcePositionValid = beacon &&
                extendedBytes == BeaconHeader::length_bytes &&
                is_valid(beacon->source_position);
        }
        else if (isShb)
        {
            const auto* shb = boost::get<ShbHeader>(&extended);
            sourcePositionValid = shb &&
                extendedBytes == ShbHeader::length_bytes &&
                is_valid(shb->source_position);
        }
        else
        {
            const auto* gbc = boost::get<GeoBroadcastHeader>(&extended);
            sourcePositionValid = gbc &&
                extendedBytes == detail::GbcGacHeader::length_bytes &&
                is_valid(gbc->source_position);

            if (sourcePositionValid)
            {
                if (gbc->reserved1 != 0 || gbc->reserved2 != 0)
                {
                    return fail(
                        "geonet_gbc_header_validation_failed",
                        "gbc_reserved_field_nonzero");
                }

                // GBC geometry starts after sequence number, reserved1 and
                // source LPV. Coordinates use the GeoNetworking 1e-7 degree
                // integer representation. Circle distance_a is the radius.
                const auto readSigned32 =
                    [&geoNetworkingPayload](std::size_t offset) -> int32_t
                    {
                        const uint32_t raw =
                            (static_cast<uint32_t>(geoNetworkingPayload[offset]) << 24) |
                            (static_cast<uint32_t>(geoNetworkingPayload[offset + 1]) << 16) |
                            (static_cast<uint32_t>(geoNetworkingPayload[offset + 2]) << 8) |
                            static_cast<uint32_t>(geoNetworkingPayload[offset + 3]);
                        return static_cast<int32_t>(raw);
                    };

                constexpr std::size_t gbcExtendedOffset = commonHeaderSize;
                constexpr std::size_t areaLatitudeOffset = gbcExtendedOffset + 28;
                constexpr std::size_t areaLongitudeOffset = gbcExtendedOffset + 32;
                constexpr std::size_t circleRadiusOffset = gbcExtendedOffset + 36;
                constexpr std::size_t circleDistanceBOffset = gbcExtendedOffset + 38;
                constexpr std::size_t circleAngleOffset = gbcExtendedOffset + 40;

                const double areaLatitude =
                    static_cast<double>(readSigned32(areaLatitudeOffset)) /
                    static_cast<double>(geoAngleScale);
                const double areaLongitude =
                    static_cast<double>(readSigned32(areaLongitudeOffset)) /
                    static_cast<double>(geoAngleScale);

                const auto readUnsigned16 =
                    [&geoNetworkingPayload](std::size_t offset) -> uint16_t
                    {
                        return static_cast<uint16_t>(
                            (static_cast<uint16_t>(geoNetworkingPayload[offset]) << 8) |
                            static_cast<uint16_t>(geoNetworkingPayload[offset + 1]));
                    };

                const uint16_t radiusRaw = readUnsigned16(circleRadiusOffset);
                const uint16_t distanceBRaw = readUnsigned16(circleDistanceBOffset);
                const uint16_t angleRaw = readUnsigned16(circleAngleOffset);

                if (areaLatitude < -90.0 || areaLatitude > 90.0 ||
                    areaLongitude < -180.0 || areaLongitude > 180.0 ||
                    radiusRaw == 0 ||
                    distanceBRaw != 0 ||
                    angleRaw != 0)
                {
                    return fail(
                        "geonet_gbc_header_validation_failed",
                        "gbc_circle_area_or_radius_or_distance_b_or_angle_invalid");
                }
            }
        }

        if (!sourcePositionValid)
        {
            const std::string reason = isBeacon
                ? "geonet_beacon_header_validation_failed"
                : (isShb
                    ? "geonet_shb_header_validation_failed"
                    : "geonet_gbc_header_validation_failed");
            return fail(reason, "source_position_invalid_or_header_variant_mismatch");
        }

        if (isBeacon)
        {
            if (common.payload != 0 ||
                geoNetworkingPayload.size() != parsedHeaderBytes ||
                transportSize != 0 ||
                applicationSize != 0)
            {
                return fail(
                    "geonet_beacon_header_validation_failed",
                    "beacon_must_not_contain_payload_or_trailing_bytes");
            }
        }
        else
        {
            if (common.payload < btpBHeaderSize)
            {
                return fail(
                    "geonet_common_header_validation_failed",
                    "declared_payload_shorter_than_btp_b_header");
            }

            if (securedPacket)
            {
                const std::size_t expectedGeoPayloadSize =
                    parsedHeaderBytes + static_cast<std::size_t>(common.payload);

                if (geoNetworkingPayload.size() < expectedGeoPayloadSize)
                {
                    return fail(
                        "geonet_common_header_validation_failed",
                        "declared_payload_exceeds_embedded_bytes");
                }
                if (geoNetworkingPayload.size() > expectedGeoPayloadSize)
                {
                    const std::string reason = isShb
                        ? "geonet_shb_header_validation_failed"
                        : "geonet_gbc_header_validation_failed";
                    return fail(reason, "trailing_bytes_after_declared_payload");
                }
            }
            else
            {
                if (transportSize != btpBHeaderSize ||
                    static_cast<std::size_t>(common.payload) !=
                        transportSize + applicationSize)
                {
                    return fail(
                        "geonet_common_header_validation_failed",
                        "declared_payload_does_not_match_btp_and_application_layers");
                }

                if (geoNetworkingPayload.size() != parsedHeaderBytes)
                {
                    const std::string reason = isShb
                        ? "geonet_shb_header_validation_failed"
                        : "geonet_gbc_header_validation_failed";
                    return fail(reason, "trailing_bytes_in_network_layer");
                }
            }
        }

        NS_LOG_UNCOND(
            "[GEONET_TX] secured=" << (securedPacket ? "YES" : "NO")
            << " header_type=0x" << std::hex
            << static_cast<unsigned>(common.header_type) << std::dec
            << " traffic_class=" << static_cast<unsigned>(common.traffic_class.raw())
            << " maximum_hop_limit=" << static_cast<unsigned>(common.maximum_hop_limit)
            << " basic_hop_limit=" << static_cast<unsigned>(basicHopLimit)
            << " common_payload=" << common.payload
            << " parsed_header_bytes=" << parsedHeaderBytes
            << " geo_payload_bytes=" << geoNetworkingPayload.size()
            << " RESULT=PASS");

        failureReason.clear();
        return true;
    }



} // anonymous namespace


Ptr<WifiPhy>
Ns3AccessAdapter::GetWifiPhy() const
{
    NS_ABORT_MSG_IF(
        m_node == nullptr,
        "[DCC] Vehicle has no node");

    for (uint32_t i = 0;
         i < m_node->GetNDevices();
         ++i)
    {
        Ptr<WifiNetDevice> wifiDevice =
            DynamicCast<WifiNetDevice>(
                m_node->GetDevice(i));

        if (wifiDevice != nullptr)
        {
            Ptr<WifiPhy> phy =
                wifiDevice->GetPhy();

            NS_ABORT_MSG_IF(
                phy == nullptr,
                "[DCC] WifiNetDevice has no WifiPhy");

            return phy;
        }
    }

    NS_ABORT_MSG(
        "[DCC] No WifiNetDevice found for vehicle");

    return nullptr;
}

bool
Ns3AccessAdapter::ValidateSecuredMessageV3Tx(
    const std::vector<uint8_t>& networkBytes) const
{
    constexpr std::size_t basicHeaderSize = 4;

    if (networkBytes.size() <= basicHeaderSize)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=NO_SECURED_PAYLOAD "
            "network_size="
            << networkBytes.size());

        return false;
    }

    const uint8_t firstOctet =
        networkBytes[0];

    const uint8_t version =
        (firstOctet >> 4) & 0x0F;

    const uint8_t nextHeader =
        firstOctet & 0x0F;

    if (version != 1)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=INVALID_GN_VERSION "
            "version="
            << static_cast<unsigned>(version));

        return false;
    }

    if (nextHeader != 2)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=NOT_SECURED_PACKET "
            "next_header="
            << static_cast<unsigned>(nextHeader)
            << " name="
            << NextHeaderBasicToString(
                   nextHeader));

        return false;
    }

    const std::vector<uint8_t> securedBytes(
        networkBytes.begin() + basicHeaderSize,
        networkBytes.end());

    if (securedBytes.empty())
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=EMPTY_SECURED_MESSAGE");

        return false;
    }

    // Deserialize directly through the ASN.1 OER decoder before using
    // Vanetza's SecuredMessage::deserialize(). The latter consumes all bytes
    // from InputArchive and reports that total length on successful decode;
    // it therefore cannot distinguish one OER object from concatenated ones.
    void* decodedData = nullptr;
    asn_codec_ctx_t codecContext{};
    const asn_dec_rval_t oerResult = oer_decode(
        &codecContext,
        &asn_DEF_Vanetza_Security_Ieee1609Dot2Data,
        &decodedData,
        securedBytes.data(),
        securedBytes.size());

    const bool exactlyOneCompleteMessage =
        decodedData != nullptr &&
        oerResult.code == RC_OK &&
        oerResult.consumed > 0 &&
        oerResult.consumed == securedBytes.size();

    // oer_decode() may leave a partially allocated ASN.1 structure on
    // failure. Always release it through the matching generated descriptor.
    vanetza::asn1::free(
        asn_DEF_Vanetza_Security_Ieee1609Dot2Data,
        decodedData);

    NS_LOG_UNCOND(
        "[SECURED_TX_OER] "
        "decode_code="
        << static_cast<unsigned>(oerResult.code)
        << " oer_consumed="
        << oerResult.consumed
        << " secured_size="
        << securedBytes.size()
        << " exactly_one="
        << (exactlyOneCompleteMessage ? "YES" : "NO"));

    if (!exactlyOneCompleteMessage)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=OER_MESSAGE_NOT_EXACTLY_ONE");

        return false;
    }

    const std::string serialized(
        reinterpret_cast<const char*>(
            securedBytes.data()),
        securedBytes.size());

    std::istringstream input(
        serialized,
        std::ios::binary);

    vanetza::InputArchive archive(input);

    vanetza::security::v3::SecuredMessage securedMessage;

    std::size_t consumed = 0;

    try
    {
        consumed =
            vanetza::security::v3::deserialize(
                archive,
                securedMessage);
    }
    catch (const std::exception& e)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=DESERIALIZATION_EXCEPTION "
            "error="
            << e.what());

        return false;
    }
    catch (...)
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=DESERIALIZATION_EXCEPTION "
            "error=UNKNOWN");

        return false;
    }

    if (!archive.is_good())
    {
        NS_LOG_UNCOND(
            "[SECURED_TX] RESULT=FAIL "
            "reason=DESERIALIZATION_ARCHIVE_ERROR "
            "remaining="
            << archive.remaining_bytes());

        return false;
    }

    const vanetza::ItsAid actualAid =
        securedMessage.its_aid();

    const std::size_t securedSize =
        securedBytes.size();

    const std::size_t remaining =
        archive.remaining_bytes();

    // A zero return from Vanetza's OER decoder is not a successful parse,
    // even if the archive cursor reports no remaining bytes. This occurs for
    // truncated envelopes and must fail at the structural-validation stage.
    const bool completeMessageConsumed =
        consumed > 0 &&
        consumed == securedSize &&
        remaining == 0;

    const bool aidOk =
        actualAid != 0;

    NS_LOG_UNCOND(
        "[SECURED_TX] "
        "version="
        << static_cast<unsigned>(version)

        << " next_header="
        << static_cast<unsigned>(nextHeader)

        << " network_size="
        << networkBytes.size()

        << " secured_size="
        << securedSize

        << " consumed="
        << consumed

        << " remaining="
        << remaining

        << " its_aid="
        << static_cast<unsigned>(actualAid)

        << " expected_its_aid=ANY_SUPPORTED"

        << " aid_ok="
        << (aidOk ? "YES" : "NO")

        << " complete="
        << (completeMessageConsumed ? "YES" : "NO")

        << " RESULT="
        << ((aidOk &&
             completeMessageConsumed)
                ? "PASS"
                : "FAIL"));

    return aidOk &&
           completeMessageConsumed;
}


bool
Ns3AccessAdapter::ValidateBasicHeaderTx(
    const std::vector<uint8_t>& networkBytes) const
{
    if (networkBytes.size() < 4)
    {
        NS_LOG_UNCOND(
            "[GEONET_BASIC_TX] RESULT=FAIL "
            "reason=NETWORK_LAYER_TOO_SHORT "
            "size="
            << networkBytes.size());

        return false;
    }

    const uint8_t octet0 =
        networkBytes[0];

    const uint8_t version =
        (octet0 >> 4) & 0x0F;

    const uint8_t nextHeader =
        octet0 & 0x0F;

    const uint8_t reserved =
        networkBytes[1];

    const uint8_t lifetimeRaw =
        networkBytes[2];

    const uint8_t remainingHopLimit =
        networkBytes[3];

    const uint8_t expectedVersion =
        static_cast<uint8_t>(
            m_mib.itsGnProtocolVersion);

    const uint8_t expectedNextHeader =
        m_mib.itsGnSecurity
            ? 2
            : 1;

    const uint8_t lifetimeBase =
        lifetimeRaw & 0x03;

    const uint8_t lifetimeMultiplier =
        lifetimeRaw >> 2;

    double lifetimeSeconds = 0.0;

    switch (lifetimeBase)
    {
        case 0:
            lifetimeSeconds =
                static_cast<double>(
                    lifetimeMultiplier) *
                0.05;
            break;

        case 1:
            lifetimeSeconds =
                static_cast<double>(
                    lifetimeMultiplier);
            break;

        case 2:
            lifetimeSeconds =
                static_cast<double>(
                    lifetimeMultiplier) *
                10.0;
            break;

        case 3:
            lifetimeSeconds =
                static_cast<double>(
                    lifetimeMultiplier) *
                100.0;
            break;

        default:
            lifetimeSeconds =
                -1.0;
            break;
    }

    const bool versionOk =
        version ==
        expectedVersion;

    const bool nextHeaderOk =
        nextHeader ==
        expectedNextHeader;

    const bool reservedOk =
        reserved == 0;

    const bool lifetimeOk =
        lifetimeSeconds >= 0.0;

    const uint8_t minimumRemainingHopLimit =
        1;

    const bool remainingHopLimitOk =
        remainingHopLimit >=
        minimumRemainingHopLimit;

    const bool result =
        versionOk &&
        nextHeaderOk &&
        reservedOk &&
        lifetimeOk &&
        remainingHopLimitOk;

    NS_LOG_UNCOND(
        "[GEONET_BASIC_TX] "
        "version="
        << static_cast<unsigned>(
               version)

        << " expected="
        << static_cast<unsigned>(
               expectedVersion)

        << " ok="
        << (versionOk ? "YES" : "NO")

        << " next_header="
        << static_cast<unsigned>(
               nextHeader)

        << "("
        << NextHeaderBasicToString(
               nextHeader)
        << ")"

        << " expected="
        << static_cast<unsigned>(
               expectedNextHeader)

        << " ok="
        << (nextHeaderOk ? "YES" : "NO")

        << " reserved="
        << static_cast<unsigned>(
               reserved)

        << " ok="
        << (reservedOk ? "YES" : "NO")

        << " lifetime_raw="
        << static_cast<unsigned>(
               lifetimeRaw)

        << " lifetime_base="
        << static_cast<unsigned>(
               lifetimeBase)

        << " lifetime_multiplier="
        << static_cast<unsigned>(
               lifetimeMultiplier)

        << " lifetime_seconds="
        << lifetimeSeconds

        << " ok="
        << (lifetimeOk ? "YES" : "NO")

        << " remaining_hop_limit="
        << static_cast<unsigned>(
               remainingHopLimit)

        << " minimum="
        << static_cast<unsigned>(
               minimumRemainingHopLimit)

        << " ok="
        << (remainingHopLimitOk
                ? "YES"
                : "NO")

        << " raw_octet=0x"
        << std::hex
        << std::setw(2)
        << std::setfill('0')
        << static_cast<unsigned>(
               networkBytes[3])
        << std::dec

        << " raw="
        << std::hex
        << std::setw(2)
        << std::setfill('0')
        << static_cast<unsigned>(
               networkBytes[0])
        << " "
        << std::setw(2)
        << static_cast<unsigned>(
               networkBytes[1])
        << " "
        << std::setw(2)
        << static_cast<unsigned>(
               networkBytes[2])
        << " "
        << std::setw(2)
        << static_cast<unsigned>(
               networkBytes[3])
        << std::dec

        << " RESULT="
        << (result ? "PASS" : "FAIL"));

    return result;
}


Ns3AccessAdapter::Ns3AccessAdapter(
    Ptr<Node> node,
    Ptr<Socket> socket,
    const vanetza::geonet::MIB& mib,
    vanetza::geonet::Router& router)
    :
    m_node(node),
    m_socket(socket),
    m_mib(mib),
    m_router(router),
    m_lifetime(std::make_shared<AccessAdapterLifetimeState>())
{
}

Ns3AccessAdapter::Ns3AccessAdapter(
    VehicleState& vehicle,
    const vanetza::geonet::MIB& mib,
    vanetza::geonet::Router& router,
    bool txEnabled)
    : Ns3AccessAdapter(vehicle.node, vehicle.socket, mib, router)
{
    m_txEnabled = txEnabled;
}

Ns3AccessAdapter::Ns3AccessAdapter(
    ItsStationState& station,
    const vanetza::geonet::MIB& mib,
    vanetza::geonet::Router& router)
    : Ns3AccessAdapter(station.node, station.socket, mib, router)
{
}


Ns3AccessAdapter::~Ns3AccessAdapter()
{
    Shutdown();
}

void
Ns3AccessAdapter::Shutdown()
{
    const auto state = m_lifetime;
    if (!state || state->closed)
    {
        return;
    }

    // Close first. Any callback that races with cancellation observes
    // the closed state and is forbidden from calling SendTo().
    state->closed = true;

    std::vector<AccessAdapterLifetimeState::PendingEvent> cancelled;
    cancelled.reserve(state->pending.size());

    for (auto& entry : state->pending)
    {
        entry.second.event.Cancel();
        cancelled.emplace_back(std::move(entry.second));
    }

    // Clear the registry before invoking completion callbacks.
    // Completion callbacks may re-enter Shutdown().
    state->pending.clear();

    const auto completedAtSimUs =
        Simulator::Now().GetMicroSeconds();

    for (auto& pendingEvent : cancelled)
    {
        if (pendingEvent.context)
        {
            pendingEvent.context->MarkFailure();
            pendingEvent.context->reason =
                "access_adapter_shutdown";

            V2XWriteLog(
                *pendingEvent.context,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Access adapter shutdown before deferred transmission");
        }

        if (pendingEvent.completion)
        {
            pendingEvent.completion->Complete({
                TxCompletionStatus::Failure,
                completedAtSimUs,
                "access_adapter_shutdown"
            });
        }
    }
}

std::vector<uint8_t>
Ns3AccessAdapter::SerializePacket(
    const vanetza::ChunkPacket& packet) const
{
    std::vector<uint8_t> bytes;

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] =================================================");

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] BEGIN ChunkPacket -> ns3 frame");

    for (int layer =
             static_cast<int>(
                 vanetza::OsiLayer::Physical);
         layer <=
             static_cast<int>(
                 vanetza::OsiLayer::Application);
         ++layer)
    {
        const auto osiLayer =
            static_cast<vanetza::OsiLayer>(
                layer);

        vanetza::ByteBuffer buffer;

        packet.layer(osiLayer)
            .convert(buffer);

        const std::size_t offset =
            bytes.size();

        const std::size_t size =
            buffer.size();

        std::vector<uint8_t> layerBytes(
            buffer.begin(),
            buffer.end());

        NS_LOG_UNCOND(
            "[TX_BYTELEVEL] layer="
            << LayerName(osiLayer)
            << " offset="
            << offset
            << " size="
            << size);

        if (!layerBytes.empty())
        {
            NS_LOG_UNCOND(
                "[TX_BYTELEVEL] "
                << LayerName(osiLayer)
                << "_HEX_BEGIN");

            NS_LOG_UNCOND(
                HexDump(layerBytes));

            NS_LOG_UNCOND(
                "[TX_BYTELEVEL] "
                << LayerName(osiLayer)
                << "_HEX_END");
        }

        bytes.insert(
            bytes.end(),
            layerBytes.begin(),
            layerBytes.end());
    }

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] FINAL_FRAME_SIZE="
        << bytes.size());

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] FINAL_FRAME_HEX_BEGIN");

    NS_LOG_UNCOND(
        HexDump(bytes));

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] FINAL_FRAME_HEX_END");

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] =================================================");

    return bytes;
}


void
Ns3AccessAdapter::request(
    const vanetza::access::DataRequest&,
    std::unique_ptr<vanetza::ChunkPacket> packet)
{
    // Consume the complete DCC/application binding. The Access layer
    // owns both references throughout the asynchronous socket operation.
    TxBridgeBinding binding = TxBridgeContext::Take();

    std::shared_ptr<PacketContext> ctx = binding.context;
    std::shared_ptr<TxCompletion> completion = binding.completion;

    const auto completeFailure =
        [&completion](const std::string& reason)
        {
            if (completion)
            {
                completion->Complete({
                    TxCompletionStatus::Failure,
                    Simulator::Now().GetMicroSeconds(),
                    reason
                });
            }
        };

    if (m_lifetime->closed)
    {
        if (ctx)
        {
            ctx->AdvancePipeline(PipelineStage::ACCESS_TX);
            ctx->MarkFailure();
            ctx->reason = "access_adapter_shutdown";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Request rejected after Access adapter shutdown");
        }

        completeFailure("access_adapter_shutdown");
        return;
    }

    // RX-only is a vehicle-originated TX policy. Reject before packet
    // serialization, validation, or any socket operation.
    if (!m_txEnabled)
    {
        if (ctx)
        {
            ctx->AdvancePipeline(PipelineStage::ACCESS_TX);
            ctx->MarkFailure();
            ctx->reason = "vehicle_rx_only";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Vehicle-originated TX rejected by RX-only policy");
        }

        completeFailure("vehicle_rx_only");
        return;
    }

    //----------------------------------------------------------------------
    // Validation
    //----------------------------------------------------------------------

    if (!packet)
    {
        if (ctx)
        {
            ctx->AdvancePipeline(
                PipelineStage::ACCESS_TX);

            ctx->MarkFailure();
            ctx->reason = "null_packet";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Null ChunkPacket");
        }

        completeFailure("null_packet");
        return;
    }

    if (!m_socket)
    {
        if (ctx)
        {
            ctx->AdvancePipeline(
                PipelineStage::ACCESS_TX);

            ctx->MarkFailure();
            ctx->reason = "socket_unavailable";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Socket unavailable");
        }

        completeFailure("socket_unavailable");
        return;
    }

    //----------------------------------------------------------------------
    // Serialize complete Down/ChunkPacket
    //----------------------------------------------------------------------

    std::vector<uint8_t> frame =
        SerializePacket(*packet);

    //----------------------------------------------------------------------
    // GeoNetworking Network Layer
    //----------------------------------------------------------------------

    vanetza::ByteBuffer networkBuffer;

    packet->layer(
        vanetza::OsiLayer::Network)
        .convert(networkBuffer);

    std::vector<uint8_t> networkBytes(
        networkBuffer.begin(),
        networkBuffer.end());

    NS_LOG_UNCOND(
        "[GEONET_BASIC_TX] network_layer_size="
        << networkBytes.size());

    if (!networkBytes.empty())
    {
        NS_LOG_UNCOND(
            "[GEONET_BASIC_TX] NETWORK_HEX_BEGIN");

        NS_LOG_UNCOND(
            HexDump(networkBytes));

        NS_LOG_UNCOND(
            "[GEONET_BASIC_TX] NETWORK_HEX_END");
    }

    if (!ValidateBasicHeaderTx(
            networkBytes))
    {
        if (ctx)
        {
            ctx->AdvancePipeline(
                PipelineStage::ACCESS_TX);

            ctx->MarkFailure();
            ctx->reason = "basic_header_validation_failed";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Basic header validation failed");
        }

        completeFailure("basic_header_validation_failed");
        return;
    }

#if defined(V2X_ENABLE_SECURITY_TEST_HOOKS)
    vanetza::ItsAid securedTxAid = 0;
    bool securedTxAidValid = false;
#endif

    vanetza::ByteBuffer geoNetworkingPayload;
    std::size_t transportSize = 0;
    std::size_t applicationSize = 0;
    vanetza::ItsAid securedAid = 0;

    if (m_mib.itsGnSecurity)
    {
        if (!ValidateSecuredMessageV3Tx(networkBytes))
        {
            if (ctx)
            {
                ctx->AdvancePipeline(
                    PipelineStage::ACCESS_TX);
                ctx->MarkFailure();
                ctx->reason = "secured_message_validation_failed";
                V2XWriteLog(
                    *ctx,
                    V2XLogLevel::ERROR,
                    "ACCESS",
                    "ACCESS_TX_FAIL",
                    "Secured message validation failed");
            }

            completeFailure("secured_message_validation_failed");
            return;
        }

        if (!ExtractSecuredV3GeoNetworkingPayload(
                networkBytes,
                geoNetworkingPayload,
                securedAid))
        {
            NS_LOG_UNCOND(
                "[GEONET_TX] RESULT=FAIL "
                "reason=SECURED_GEO_PAYLOAD_EXTRACTION_FAILED");

            if (ctx)
            {
                ctx->AdvancePipeline(PipelineStage::ACCESS_TX);
                ctx->MarkFailure();
                ctx->reason = "secured_geo_payload_extraction_failed";
                V2XWriteLog(
                    *ctx,
                    V2XLogLevel::ERROR,
                    "ACCESS",
                    "ACCESS_TX_FAIL",
                    "Secured GeoNetworking payload extraction failed");
            }

            completeFailure("secured_geo_payload_extraction_failed");
            return;
        }

#if defined(V2X_ENABLE_SECURITY_TEST_HOOKS)
        securedTxAid = securedAid;
        securedTxAidValid = true;
#endif
    }
    else
    {
        // The Basic Header was validated above; expose only the bytes from
        // the Common Header onwards to the shared GeoNetworking validator.
        if (networkBuffer.size() < vanetza::geonet::BasicHeader::length_bytes)
        {
            if (ctx)
            {
                ctx->AdvancePipeline(PipelineStage::ACCESS_TX);
                ctx->MarkFailure();
                ctx->reason = "geonet_common_header_validation_failed";
                V2XWriteLog(
                    *ctx,
                    V2XLogLevel::ERROR,
                    "ACCESS",
                    "ACCESS_TX_FAIL",
                    "GeoNetworking Network layer lacks a Common Header");
            }
            completeFailure("geonet_common_header_validation_failed");
            return;
        }

        geoNetworkingPayload.assign(
            networkBuffer.begin() + vanetza::geonet::BasicHeader::length_bytes,
            networkBuffer.end());

        vanetza::ByteBuffer transportBuffer;
        packet->layer(vanetza::OsiLayer::Transport).convert(transportBuffer);
        transportSize = transportBuffer.size();

        vanetza::ByteBuffer applicationBuffer;
        packet->layer(vanetza::OsiLayer::Application).convert(applicationBuffer);
        applicationSize = applicationBuffer.size();
    }

    std::string geoNetworkingFailureReason;
    if (!ValidateGeoNetworkingPayloadTx(
            geoNetworkingPayload,
            networkBytes,
            m_mib,
            m_mib.itsGnSecurity,
            transportSize,
            applicationSize,
            frame.size(),
            geoNetworkingFailureReason))
    {
        if (geoNetworkingFailureReason.empty())
        {
            geoNetworkingFailureReason =
                "geonet_common_header_validation_failed";
        }

        NS_LOG_UNCOND(
            "[GEONET_TX] ACCESS_TX_REJECTED reason="
            << geoNetworkingFailureReason
            << " aid=" << static_cast<unsigned>(securedAid));

        if (ctx)
        {
            ctx->AdvancePipeline(PipelineStage::ACCESS_TX);
            ctx->MarkFailure();
            ctx->reason = geoNetworkingFailureReason;
            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "GeoNetworking header or payload validation failed: " +
                    geoNetworkingFailureReason);
        }

        completeFailure(geoNetworkingFailureReason);
        return;
    }

    if (frame.empty())
    {
        if (ctx)
        {
            ctx->AdvancePipeline(
                PipelineStage::ACCESS_TX);

            ctx->MarkFailure();
            ctx->reason = "empty_frame";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::ERROR,
                "ACCESS",
                "ACCESS_TX_FAIL",
                "Serialized frame is empty");
        }

        completeFailure("empty_frame");
        return;
    }

    //----------------------------------------------------------------------
#if defined(V2X_ENABLE_SECURITY_TEST_HOOKS)

    // TEST HOOK: deterministic DENM V3 wire tampering.
    //
    // Applied only after the complete secured frame has been serialized
    // and all TX structural validation has already succeeded.
    //
    // The target is the final byte of the serialized Network layer.
    // With the current V3 layout this byte is inside the SecuredMessage
    // signature field. The actual ns-3 Packet is created only afterwards,
    // so this mutation affects the bytes put on the simulated wire.
    //
    // Normal behavior is unchanged unless:
    //     V2X_DENM_TAMPER=1
    //----------------------------------------------------------------------

    const char* tamperEnv =
        std::getenv("V2X_DENM_TAMPER");

    if (securedTxAidValid &&
        securedTxAid == 37 &&
        tamperEnv != nullptr &&
        std::string(tamperEnv) == "1" &&
        !frame.empty() &&
        !networkBytes.empty() &&
        networkBytes.size() <= frame.size())
    {
        const std::size_t networkOffset =
            frame.size() - networkBytes.size();

        const std::size_t tamperOffset =
            networkOffset + networkBytes.size() - 1;

        const uint8_t originalByte =
            frame[tamperOffset];

        frame[tamperOffset] ^= 0x01;

        NS_LOG_UNCOND(
            "[DENM_V3_TAMPER] "
            "aid=37 "
            "target=network_last_byte "
            "offset="
            << tamperOffset
            << " original=0x"
            << std::hex
            << std::setw(2)
            << std::setfill('0')
            << static_cast<unsigned>(
                   originalByte)
            << " tampered=0x"
            << std::setw(2)
            << static_cast<unsigned>(
                   frame[tamperOffset])
            << std::dec
            << " frame_size="
            << frame.size()
            << " network_size="
            << networkBytes.size());
    }


    //----------------------------------------------------------------------
    // TEST HOOK: deterministic CPM V3 signature tampering.
    //
    // Mutate the serialized secured frame only after normal TX validation.
    // This is test-only behavior, disabled unless V2X_CPM_TAMPER=1.
    // It is scoped exclusively to CPM ITS-AID 639.
    //----------------------------------------------------------------------

    const char* cpmTamperEnv =
        std::getenv("V2X_CPM_TAMPER");

    if (securedTxAidValid &&
        securedTxAid == 639 &&
        cpmTamperEnv != nullptr &&
        std::string(cpmTamperEnv) == "1" &&
        !frame.empty() &&
        !networkBytes.empty() &&
        networkBytes.size() <= frame.size())
    {
        const std::size_t networkOffset =
            frame.size() - networkBytes.size();

        const std::size_t tamperOffset =
            networkOffset + networkBytes.size() - 1;

        const uint8_t originalByte =
            frame[tamperOffset];

        frame[tamperOffset] ^= 0x01;

        NS_LOG_UNCOND(
            "[CPM_V3_TAMPER] "
            "aid=639 "
            "target=network_last_byte "
            "offset="
            << tamperOffset
            << " original=0x"
            << std::hex
            << std::setw(2)
            << std::setfill('0')
            << static_cast<unsigned>(originalByte)
            << " tampered=0x"
            << std::setw(2)
            << static_cast<unsigned>(frame[tamperOffset])
            << std::dec
            << " frame_size="
            << frame.size()
            << " network_size="
            << networkBytes.size());
    }

#endif // V2X_ENABLE_SECURITY_TEST_HOOKS

    //----------------------------------------------------------------------
    // STEP 6 : ACCESS_TX
    //----------------------------------------------------------------------

    if (ctx)
    {
        ctx->AdvancePipeline(
            PipelineStage::ACCESS_TX);

        ctx->payload.bytes =
            frame;

        V2XWriteLog(
            *ctx,
            V2XLogLevel::DEBUG,
            "ACCESS",
            "ACCESS_TX_BEGIN",
            "Serialized complete Vanetza frame");

        ctx->MarkSuccess();

        V2XWriteLog(
            *ctx,
            V2XLogLevel::DEBUG,
            "ACCESS",
            "ACCESS_TX_OK",
            "bytes="
            + std::to_string(
                  frame.size()));
    }

    //----------------------------------------------------------------------
    // Convert vector<uint8_t> -> ns3::Packet
    //----------------------------------------------------------------------

    Ptr<Packet> ns3Packet =
        Create<Packet>(
            frame.data(),
            frame.size());

    if (ctx && ctx->packetId != 0)
    {
        PacketIdTag tag(ctx->packetId);
        ns3Packet->AddPacketTag(tag);

        NS_LOG_UNCOND(
            "[TX_PACKET_ID_TAG] packet_id="
            << ctx->packetId);
    }

    NS_LOG_UNCOND(
        "[TX_BYTELEVEL] ns3::Packet created size="
        << ns3Packet->GetSize());

    NS_ASSERT_MSG(
        ns3Packet->GetSize() ==
            frame.size(),
        "ns3::Packet size differs from serialized frame");

    Ptr<Socket> socket =
        m_socket;

    //----------------------------------------------------------------------
#if defined(V2X_ENABLE_SECURITY_TEST_HOOKS)

    // TEST HOOK: deterministic DENM V3 duplicate.
    //
    // Reuses an exact copy of the already serialized ns3::Packet so that
    // the simulated wire receives the same secured DENM twice.
    //
    // Normal behavior is unchanged unless:
    //     V2X_DENM_DUPLICATE=1
    //----------------------------------------------------------------------

    const char* duplicateEnv =
        std::getenv("V2X_DENM_DUPLICATE");

    const bool duplicateDenm =
        ctx &&
        securedTxAidValid &&
        securedTxAid == 37 &&
        duplicateEnv != nullptr &&
        std::string(duplicateEnv) == "1";

    // SPATEM-specific physical duplicate injection.
    // Disabled unless explicitly requested for ITS-AID 137.
    const char* spatemDuplicateEnv =
        std::getenv("V2X_SPATEM_DUPLICATE");

    const bool duplicateSpatem =
        ctx &&
        securedTxAidValid &&
        securedTxAid == 137 &&
        spatemDuplicateEnv != nullptr &&
        std::string(spatemDuplicateEnv) == "1";

    // CPM-specific physical duplicate injection. Disabled by default.
    const char* cpmDuplicateEnv =
        std::getenv("V2X_CPM_DUPLICATE");

    const bool duplicateCpm =
        ctx &&
        securedTxAidValid &&
        securedTxAid == 639 &&
        cpmDuplicateEnv != nullptr &&
        std::string(cpmDuplicateEnv) == "1";

#else
    const bool duplicateDenm = false;
    const bool duplicateSpatem = false;
    const bool duplicateCpm = false;
#endif // V2X_ENABLE_SECURITY_TEST_HOOKS

    //----------------------------------------------------------------------
    // Deferred send
    //----------------------------------------------------------------------

    const PacketSocketAddress linkBroadcast =
        MakeGeoNetBroadcastAddress(m_node);

    const std::weak_ptr<AccessAdapterLifetimeState> weakLifetime =
        m_lifetime;

    ScheduleTrackedAccessEvent(
        m_lifetime,
        0,
        [ctx, completion, socket, linkBroadcast, ns3Packet,
         duplicateDenm, duplicateSpatem, duplicateCpm, weakLifetime]()
        {

            //--------------------------------------------------------------
            // Internal Router transmissions without application context
            //--------------------------------------------------------------

            if (!ctx)
            {
                const int sent = socket->SendTo(
                    ns3Packet,
                    0,
                    linkBroadcast);

                if (completion)
                {
                    completion->Complete({
                        sent < 0
                            ? TxCompletionStatus::Failure
                            : TxCompletionStatus::Success,
                        Simulator::Now().GetMicroSeconds(),
                        sent < 0 ? "SendTo failed" : "TX_COMPLETE"
                    });
                }

                return;
            }

            const auto lifetime = weakLifetime.lock();
            if (!lifetime || lifetime->closed)
            {
                return;
            }

            //------------------------------------------------------------------
#if defined(V2X_ENABLE_SECURITY_TEST_HOOKS)

            // TEST HOOK: send an identical DENM frame again.
            //
            // The first SEND follows the normal path below. The duplicate is
            // scheduled 100 us later so that it is an independent wire
            // transmission while preserving exactly the same bytes.
            //------------------------------------------------------------------

            if (duplicateDenm)
            {
                Ptr<Packet> duplicatePacket =
                    ns3Packet->Copy();

                ScheduleTrackedAccessEvent(
                    lifetime,
                    100,
                    [socket, linkBroadcast, duplicatePacket]()
                    {
                        const int duplicateSent =
                            socket->SendTo(
                                duplicatePacket,
                                0,
                                linkBroadcast);

                        NS_LOG_UNCOND(
                            "[DENM_V3_DUPLICATE] "
                            "aid=37 "
                            "delay_us=100 "
                            "sent_bytes="
                            << duplicateSent
                            << " packet_bytes="
                            << duplicatePacket->GetSize());
                    });
            }

            //------------------------------------------------------------------
            // TEST HOOK: exact duplicate of an already serialized SPATEM.
            // The copy preserves Packet tags, including PacketIdTag.
            // Normal operation is unchanged unless V2X_SPATEM_DUPLICATE=1.
            //------------------------------------------------------------------

            if (duplicateSpatem)
            {
                Ptr<Packet> duplicatePacket =
                    ns3Packet->Copy();

                const uint64_t duplicatePacketId =
                    ctx->packetId;

                ScheduleTrackedAccessEvent(
                    lifetime,
                    100,
                    [socket, linkBroadcast, duplicatePacket,
                     duplicatePacketId]()
                    {
                        const int duplicateSent =
                            socket->SendTo(
                                duplicatePacket,
                                0,
                                linkBroadcast);

                        NS_LOG_UNCOND(
                            "[SPATEM_PHYSICAL_DUPLICATE] "
                            "aid=137 packet_id="
                            << duplicatePacketId
                            << " delay_us=100 sent_bytes="
                            << duplicateSent
                            << " packet_bytes="
                            << duplicatePacket->GetSize());
                    });
            }


            //------------------------------------------------------------------
            // TEST HOOK: retransmit an exact CPM V3 packet.
            //
            // The duplicate preserves the serialized security envelope and
            // Packet tags. Disabled unless V2X_CPM_DUPLICATE=1.
            //------------------------------------------------------------------

            if (duplicateCpm)
            {
                Ptr<Packet> duplicatePacket =
                    ns3Packet->Copy();

                const uint64_t duplicatePacketId =
                    ctx->packetId;

                ScheduleTrackedAccessEvent(
                    lifetime,
                    2000,
                    [socket, linkBroadcast, duplicatePacket,
                     duplicatePacketId]()
                    {
                        const int duplicateSent =
                            socket->SendTo(
                                duplicatePacket,
                                0,
                                linkBroadcast);

                        NS_LOG_UNCOND(
                            "[CPM_V3_DUPLICATE] "
                            "aid=639 packet_id="
                            << duplicatePacketId
                            << " delay_us=2000 sent_bytes="
                            << duplicateSent
                            << " packet_bytes="
                            << duplicatePacket->GetSize());
                    });
            }

#endif // V2X_ENABLE_SECURITY_TEST_HOOKS

            //--------------------------------------------------------------
            // STEP 7 : SEND
            //--------------------------------------------------------------

            ctx->AdvancePipeline(
                PipelineStage::SEND);

            V2XWriteLog(
                *ctx,
                V2XLogLevel::DEBUG,
                "ACCESS",
                "SEND_BEGIN",
                "ns3_packet_bytes="
                + std::to_string(
                      ns3Packet->GetSize()));

            int sent =
                socket->SendTo(
                    ns3Packet,
                    0,
                    linkBroadcast);

            if (sent < 0)
            {
                ctx->MarkFailure();

                ctx->reason =
                    "SendTo failed";

                V2XWriteLog(
                    *ctx,
                    V2XLogLevel::ERROR,
                    "ACCESS",
                    "SEND_FAIL",
                    "SendTo returned "
                    + std::to_string(
                          sent));

                if (completion)
                {
                    completion->Complete({
                        TxCompletionStatus::Failure,
                        Simulator::Now().GetMicroSeconds(),
                        "SendTo failed"
                    });
                }

                return;
            }

            ctx->MarkSuccess();

            ctx->reason =
                "SendTo OK";

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "ACCESS",
                "SEND_OK",
                "bytes="
                + std::to_string(
                      sent));

            //--------------------------------------------------------------
            // STEP 8 : TX_COMPLETE
            //--------------------------------------------------------------

            ctx->AdvancePipeline(
                PipelineStage::TX_COMPLETE);

            ctx->MarkSuccess();

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "TX",
                "TX_COMPLETE",
                "Transmission completed");

            if (completion)
            {
                completion->Complete({
                    TxCompletionStatus::Success,
                    Simulator::Now().GetMicroSeconds(),
                    "TX_COMPLETE"
                });
            }
        },
        ctx,
        completion);
}

} // namespace ns3
