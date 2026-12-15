#include <cstdlib>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <vanetza/access/data_request.hpp>
#include <vanetza/common/archives.hpp>
#include <vanetza/common/byte_buffer.hpp>
#include <vanetza/common/byte_buffer_convertible.hpp>
#include <vanetza/common/clock.hpp>
#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/geonet/address.hpp>
#include <vanetza/geonet/areas.hpp>
#include <vanetza/geonet/basic_header.hpp>
#include <vanetza/geonet/beacon_header.hpp>
#include <vanetza/geonet/common_header.hpp>
#include <vanetza/geonet/gbc_header.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/position_vector.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/geonet/serialization_buffer.hpp>
#include <vanetza/geonet/shb_header.hpp>
#include <vanetza/geonet/traffic_class.hpp>
#include <vanetza/net/chunk_packet.hpp>
#include <vanetza/net/mac_address.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/Ieee1609Dot2Data.h>
#include <vanetza/asn1/support/oer_decoder.h>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>
#include <vanetza/units/time.hpp>
#include <vanetza/units/velocity.hpp>

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/propagation-module.h"
#include "ns3/traffic-control-module.h"
#include "ns3/wifi-module.h"

#include "vanetza_integration/context/its_station/network/its_station_network_builder.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.h"

namespace
{
using namespace ns3;

constexpr vanetza::ItsAid kTestItsAid = 37;
constexpr std::size_t kCommonHeaderSize = 8;
constexpr std::size_t kBtpBHeaderSize = 4;
constexpr std::size_t kApplicationSize = 4;
constexpr uint16_t kBtpDestinationPort = 2001;

// The test drives Ns3AccessAdapter directly with wire bytes produced by
// Vanetza's serializers. Invalid cases mutate one field after serialization.
enum class PacketKind
{
    Beacon,
    Shb,
    GbcCircle
};

enum class Mutation
{
    None,
    CommonReserved1,
    CommonNextHeader,
    InvalidSourcePosition,
    TrailingGeoNetworkingByte,
    CommonPayloadLengthPlusOne,
    GbcReserved1,
    GbcReserved2,
    GbcCircleRadiusZero,
    GbcCircleDistanceBNonzero,
    GbcCircleAngleNonzero,
    BasicHopLimitAboveMaximum,
    UnsupportedHeaderType,
    BasicHeaderVersion,
    BasicHeaderReserved,
    BasicHeaderNextHeader,
    BasicHeaderZeroHopLimit,
    SecuredEnvelopeTrailingByte,
    SecuredEnvelopeTruncated
};

struct ScenarioSpec
{
    const char* name;
    PacketKind kind;
    bool secured;
    Mutation mutation;
    uint8_t trafficClass;
    uint8_t maximumHopLimit;
    uint8_t basicHopLimit;
    bool expectValid;
    const char* expectedFailureReason;
    uint64_t packetId;
};

struct UdpReceiverCounter
{
    uint32_t received{0};

    void Receive(Ptr<Socket> socket)
    {
        Address from;
        while (true)
        {
            Ptr<Packet> packet = socket->RecvFrom(from);
            if (!packet)
            {
                break;
            }
            ++received;
        }
    }
};

struct ScenarioObservation
{
    uint32_t udpDatagramsReceived{0};
    unsigned completionCalls{0};
    TxCompletionResult completionResult{};
    bool bridgeEmptyAfterRequest{false};
    bool securedEnvelopeRoundTrip{true};
    bool accessDestroyedBeforeRun{false};
    bool accessTxPendingAtShutdown{false};
    bool completionPendingAtShutdown{false};
    bool primaryTxCompletedBeforeShutdown{false};
    bool accessDestroyedAfterPrimaryTx{false};
    std::shared_ptr<PacketContext> context;
    std::shared_ptr<TxCompletion> completion;
};

bool Check(bool condition, const std::string& name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

const char* PacketKindName(PacketKind kind)
{
    switch (kind)
    {
        case PacketKind::Beacon:
            return "BEACON";
        case PacketKind::Shb:
            return "SHB";
        case PacketKind::GbcCircle:
            return "GBC_CIRCLE";
    }
    return "UNKNOWN";
}

void ConfigureMib(vanetza::geonet::MIB& mib, bool secured)
{
    const vanetza::MacAddress localMac{
        0x02, 0x00, 0x00, 0x00, 0x00, 0x11};
    vanetza::geonet::Address localAddress(localMac);
    mib.itsGnLocalGnAddr = localAddress;
    mib.itsGnSecurity = secured;
    mib.itsGnIsMobile = true;
    mib.itsGnMaxSduSize = 1400;
    mib.itsGnMaxPacketLifetime.encode(
        vanetza::units::Duration::from_value(10.0));
    mib.itsGnDefaultPacketLifetime.encode(
        vanetza::units::Duration::from_value(1.0));
    mib.vanetzaDisableBeaconing = true;
}

void ConfigurePosition(
    vanetza::geonet::Router& router,
    vanetza::ManualRuntime& runtime)
{
    vanetza::PositionFix position;
    position.timestamp = runtime.now();
    position.latitude = vanetza::units::GeoAngle::from_value(38.7223);
    position.longitude = vanetza::units::GeoAngle::from_value(-9.1393);
    position.confidence.semi_major =
        vanetza::units::Length::from_value(5.0);
    position.confidence.semi_minor =
        vanetza::units::Length::from_value(5.0);
    position.confidence.orientation =
        vanetza::units::TrueNorth::from_value(0.0);
    position.course =
        vanetza::ConfidentQuantity<vanetza::units::TrueNorth>(
            vanetza::units::TrueNorth::from_value(0.0));
    position.speed =
        vanetza::ConfidentQuantity<vanetza::units::Velocity>(
            vanetza::units::Velocity::from_value(0.0));
    router.update_position(position);
}

vanetza::ByteBuffer MakeBtpBHeader()
{
    // BTP-B header: destination port 2001, destination-port-info 0,
    // both represented in network byte order.
    return vanetza::ByteBuffer{
        static_cast<uint8_t>((kBtpDestinationPort >> 8) & 0xff),
        static_cast<uint8_t>(kBtpDestinationPort & 0xff),
        0x00,
        0x00};
}

vanetza::ByteBuffer MakeApplicationPayload()
{
    return vanetza::ByteBuffer{0xde, 0xad, 0xbe, 0xef};
}

vanetza::ByteBuffer MakeV3Envelope(
    const vanetza::ByteBuffer& innerPayload)
{
    auto message =
        vanetza::security::v3::SecuredMessage::with_signed_data();
    message.set_payload(innerPayload);

    // Structural fixture only. This dummy signature is not cryptographically
    // valid and this test does not claim to verify message authentication.
    message.set_dummy_signature();
    message.set_its_aid(kTestItsAid);
    message.set_generation_time(1);
    message.set_signer_identifier_self();
    return message.encode();
}

bool IsStructurallyValidV3Envelope(
    const vanetza::ByteBuffer& encoded)
{
    if (encoded.empty())
    {
        return false;
    }

    // Use the raw OER result to distinguish the first ASN.1 object from
    // any bytes that follow it. InputArchive::remaining_bytes() cannot do
    // this because SecuredMessage::deserialize() drains the entire archive.
    void* decodedData = nullptr;
    asn_codec_ctx_t codecContext{};
    const asn_dec_rval_t oerResult = oer_decode(
        &codecContext,
        &asn_DEF_Vanetza_Security_Ieee1609Dot2Data,
        &decodedData,
        encoded.data(),
        encoded.size());

    const bool exactlyOneCompleteMessage =
        decodedData != nullptr &&
        oerResult.code == RC_OK &&
        oerResult.consumed > 0 &&
        oerResult.consumed == encoded.size();

    vanetza::asn1::free(
        asn_DEF_Vanetza_Security_Ieee1609Dot2Data,
        decodedData);

    if (!exactlyOneCompleteMessage)
    {
        return false;
    }

    const std::string serialized(encoded.begin(), encoded.end());
    std::istringstream input(
        serialized,
        std::ios::in | std::ios::binary);
    vanetza::InputArchive archive(input);
    vanetza::security::v3::SecuredMessage decoded;

    try
    {
        const std::size_t consumed =
            vanetza::security::v3::deserialize(archive, decoded);
        return consumed > 0 && archive.is_good() &&
               archive.remaining_bytes() == 0 &&
               decoded.its_aid() == kTestItsAid;
    }
    catch (...)
    {
        return false;
    }
}

void ApplyMutation(
    vanetza::ByteBuffer& geoPayload,
    PacketKind kind,
    Mutation mutation)
{
    switch (mutation)
    {
        case Mutation::None:
            break;

        case Mutation::CommonReserved1:
            // Common Header octet 0: preserve Next Header, set reserved1.
            geoPayload.at(0) =
                static_cast<uint8_t>((geoPayload.at(0) & 0xf0) | 0x01);
            break;

        case Mutation::CommonNextHeader:
            // Change the expected BTP-B/Any value to a different valid nibble.
            geoPayload.at(0) =
                static_cast<uint8_t>((geoPayload.at(0) & 0x0f) | 0x10);
            break;

        case Mutation::InvalidSourcePosition:
        {
            // Beacon/SHB begin with the LPV. GBC has sequence + reserved
            // (4 bytes) before its source-position vector.
            const std::size_t latitudeOffset =
                kCommonHeaderSize +
                (kind == PacketKind::GbcCircle ? 4 : 0) +
                8 + 4;
            geoPayload.at(latitudeOffset + 0) = 0x40;
            geoPayload.at(latitudeOffset + 1) = 0x00;
            geoPayload.at(latitudeOffset + 2) = 0x00;
            geoPayload.at(latitudeOffset + 3) = 0x00;
            break;
        }

        case Mutation::TrailingGeoNetworkingByte:
            geoPayload.push_back(0xee);
            break;

        case Mutation::CommonPayloadLengthPlusOne:
        {
            const uint16_t current =
                static_cast<uint16_t>(
                    (static_cast<uint16_t>(geoPayload.at(4)) << 8) |
                    static_cast<uint16_t>(geoPayload.at(5)));
            const uint16_t changed = static_cast<uint16_t>(current + 1);
            geoPayload.at(4) =
                static_cast<uint8_t>((changed >> 8) & 0xff);
            geoPayload.at(5) =
                static_cast<uint8_t>(changed & 0xff);
            break;
        }

        case Mutation::GbcReserved1:
            // GBC extended header: sequence number (2), then reserved1 (2).
            geoPayload.at(kCommonHeaderSize + 3) = 0x01;
            break;

        case Mutation::GbcReserved2:
            // GBC extended-header reserved2 is the final 16-bit field.
            geoPayload.at(kCommonHeaderSize + 43) = 0x01;
            break;

        case Mutation::GbcCircleRadiusZero:
            // Circle distance_a/radius begins 36 bytes into GBC header.
            geoPayload.at(kCommonHeaderSize + 36) = 0x00;
            geoPayload.at(kCommonHeaderSize + 37) = 0x00;
            break;

        case Mutation::GbcCircleDistanceBNonzero:
            // ETSI requires Distance b = 0 for a circular GeoArea.
            geoPayload.at(kCommonHeaderSize + 39) = 0x01;
            break;

        case Mutation::GbcCircleAngleNonzero:
            // ETSI requires Angle = 0 for a circular GeoArea.
            geoPayload.at(kCommonHeaderSize + 41) = 0x01;
            break;

        case Mutation::BasicHopLimitAboveMaximum:
            // The ScenarioSpec supplies the invalid Basic Header hop limit.
            break;

        case Mutation::UnsupportedHeaderType:
            // TSB Multi Hop is recognized by GeoNetworking but unsupported
            // by this integration adapter's current TX contract.
            geoPayload.at(1) = 0x51;
            break;

        case Mutation::BasicHeaderVersion:
        case Mutation::BasicHeaderReserved:
        case Mutation::BasicHeaderNextHeader:
        case Mutation::BasicHeaderZeroHopLimit:
        case Mutation::SecuredEnvelopeTrailingByte:
        case Mutation::SecuredEnvelopeTruncated:
            // These mutations apply after GeoNetworking payload creation.
            break;
    }
}

vanetza::ByteBuffer BuildGeoNetworkingPayload(
    PacketKind kind,
    const ScenarioSpec& scenario,
    const vanetza::geonet::Router& router,
    const vanetza::geonet::MIB& mib)
{
    using namespace vanetza::geonet;

    CommonHeader common(mib);
    common.next_header =
        kind == PacketKind::Beacon
            ? NextHeaderCommon::Any
            : NextHeaderCommon::BTP_B;
    common.reserved1 = 0;
    common.header_type =
        kind == PacketKind::Beacon
            ? HeaderType::Beacon
            : (kind == PacketKind::Shb
                   ? HeaderType::TSB_Single_Hop
                   : HeaderType::GeoBroadcast_Circle);
    common.traffic_class = TrafficClass(scenario.trafficClass);
    common.payload =
        kind == PacketKind::Beacon
            ? 0
            : static_cast<uint16_t>(kBtpBHeaderSize + kApplicationSize);
    common.maximum_hop_limit =
        kind == PacketKind::Beacon || kind == PacketKind::Shb
            ? 1
            : scenario.maximumHopLimit;
    common.reserved2 = 0;

    // Use the Router-provided source position and GN address unchanged.
    // In particular, the default manually-configured bit is false; that is
    // a valid Vanetza Address state and must not be rejected by ACCESS_TX.
    LongPositionVector sourcePosition =
        router.get_local_position_vector();

    vanetza::ByteBuffer commonBytes;
    serialize_into_buffer(common, commonBytes);

    vanetza::ByteBuffer extendedBytes;
    if (kind == PacketKind::Beacon)
    {
        BeaconHeader beacon;
        beacon.source_position = sourcePosition;
        serialize_into_buffer(beacon, extendedBytes);
    }
    else if (kind == PacketKind::Shb)
    {
        ShbHeader shb;
        shb.source_position = sourcePosition;
        shb.dcc = uint32_t{0};
        serialize_into_buffer(shb, extendedBytes);
    }
    else
    {
        GeoBroadcastHeader gbc;
        gbc.source_position = sourcePosition;
        gbc.sequence_number = vanetza::geonet::SequenceNumber(1);

        Area area;
        area.position = GeodeticPosition(
            vanetza::units::GeoAngle::from_value(38.7230),
            vanetza::units::GeoAngle::from_value(-9.1400));
        Circle circle;
        circle.r = vanetza::units::Length::from_value(50.0);
        area.shape = circle;
        area.angle = vanetza::units::Angle::from_value(0.0);
        gbc.destination(area);
        serialize_into_buffer(gbc, extendedBytes);
    }

    vanetza::ByteBuffer geoPayload;
    geoPayload.insert(
        geoPayload.end(), commonBytes.begin(), commonBytes.end());
    geoPayload.insert(
        geoPayload.end(), extendedBytes.begin(), extendedBytes.end());

    ApplyMutation(geoPayload, kind, scenario.mutation);
    return geoPayload;
}

struct BuiltPacket
{
    std::unique_ptr<vanetza::ChunkPacket> packet;
    bool securedEnvelopeRoundTrip{true};
};

BuiltPacket BuildAccessPacket(
    PacketKind kind,
    const ScenarioSpec& scenario,
    const vanetza::geonet::Router& router,
    const vanetza::geonet::MIB& mib)
{
    using namespace vanetza::geonet;

    vanetza::ByteBuffer geoPayload =
        BuildGeoNetworkingPayload(kind, scenario, router, mib);

    const vanetza::ByteBuffer btpHeader = MakeBtpBHeader();
    const vanetza::ByteBuffer application = MakeApplicationPayload();

    if (scenario.secured && kind != PacketKind::Beacon)
    {
        geoPayload.insert(
            geoPayload.end(), btpHeader.begin(), btpHeader.end());
        geoPayload.insert(
            geoPayload.end(), application.begin(), application.end());
    }

    BasicHeader basic(mib);
    basic.next_header =
        scenario.secured
            ? NextHeaderBasic::Secured
            : NextHeaderBasic::Common;
    basic.hop_limit = scenario.basicHopLimit;

    vanetza::ByteBuffer networkBytes;
    serialize_into_buffer(basic, networkBytes);

    bool envelopeRoundTrip = true;
    if (scenario.secured)
    {
        vanetza::ByteBuffer envelope = MakeV3Envelope(geoPayload);
        if (scenario.mutation == Mutation::SecuredEnvelopeTrailingByte)
        {
            // Append a second complete OER object. Unlike a single octet,
            // which this Vanetza decoder can consume as part of the final
            // encoded structure, this tests bytes beyond the first message.
            const vanetza::ByteBuffer trailingMessage = MakeV3Envelope(geoPayload);
            envelope.insert(
                envelope.end(), trailingMessage.begin(), trailingMessage.end());
        }
        else if (scenario.mutation == Mutation::SecuredEnvelopeTruncated)
        {
            if (!envelope.empty())
            {
                envelope.pop_back();
            }
        }
        envelopeRoundTrip = IsStructurallyValidV3Envelope(envelope);
        networkBytes.insert(
            networkBytes.end(), envelope.begin(), envelope.end());
    }
    else
    {
        networkBytes.insert(
            networkBytes.end(), geoPayload.begin(), geoPayload.end());
    }

    // Mutate the Basic Header after serializing it so the production Access
    // adapter receives a malformed wire header, not a malformed fixture.
    if (scenario.mutation == Mutation::BasicHeaderVersion)
    {
        networkBytes.at(0) = static_cast<uint8_t>(
            (0x02 << 4) | (networkBytes.at(0) & 0x0f));
    }
    else if (scenario.mutation == Mutation::BasicHeaderReserved)
    {
        networkBytes.at(1) = 0x01;
    }
    else if (scenario.mutation == Mutation::BasicHeaderNextHeader)
    {
        const uint8_t invalidNextHeader = scenario.secured ? 0x01 : 0x02;
        networkBytes.at(0) = static_cast<uint8_t>(
            (networkBytes.at(0) & 0xf0) | invalidNextHeader);
    }
    else if (scenario.mutation == Mutation::BasicHeaderZeroHopLimit)
    {
        networkBytes.at(3) = 0;
    }

    auto packet = std::make_unique<vanetza::ChunkPacket>();
    packet->layer(vanetza::OsiLayer::Network) =
        vanetza::ByteBufferConvertible(std::move(networkBytes));

    if (!scenario.secured && kind != PacketKind::Beacon)
    {
        packet->layer(vanetza::OsiLayer::Transport) =
            vanetza::ByteBufferConvertible(
                vanetza::ByteBuffer(btpHeader.begin(), btpHeader.end()));
        packet->layer(vanetza::OsiLayer::Application) =
            vanetza::ByteBufferConvertible(
                vanetza::ByteBuffer(application.begin(), application.end()));
    }

    return BuiltPacket{std::move(packet), envelopeRoundTrip};
}

ScenarioObservation RunScenario(
    const ScenarioSpec& scenario,
    bool destroyAccessBeforeRun = false,
    bool shutdownAccessAfterPrimaryBeforeDuplicate = false)
{
    ScenarioObservation observation{};
    TxBridgeContext::Pop();

    UdpReceiverCounter receiverCounter;

    {
        YansWifiChannelHelper channelHelper;
        channelHelper.SetPropagationDelay(
            "ns3::ConstantSpeedPropagationDelayModel");
        channelHelper.AddPropagationLoss(
            "ns3::LogDistancePropagationLossModel",
            "Exponent", DoubleValue(2.7),
            "ReferenceDistance", DoubleValue(1.0));
        Ptr<YansWifiChannel> channel = channelHelper.Create();

        Ipv4AddressHelper ipv4;
        ipv4.SetBase("10.0.0.0", "255.255.255.0");

        Callback<void, Ptr<Socket>> noReceiveCallback;
        ItsStationNetworkConfig senderConfig{};
        senderConfig.initialPosition = Vector(0.0, 0.0, 0.0);
        senderConfig.phyAuditRole = PhyAuditRole::Vru;
        senderConfig.mobilityInstaller = [](Ptr<Node> node)
        {
            MobilityHelper mobility;
            mobility.SetMobilityModel(
                "ns3::ConstantPositionMobilityModel");
            mobility.Install(node);
        };

        const ItsStationNetworkResources sender =
            ItsStationNetworkBuilder::Build(
                channel, ipv4, noReceiveCallback, senderConfig);

        const Callback<void, Ptr<Socket>> receiveCallback =
            MakeCallback(&UdpReceiverCounter::Receive, &receiverCounter);
        ItsStationNetworkConfig receiverConfig{};
        receiverConfig.initialPosition = Vector(2.0, 0.0, 0.0);
        receiverConfig.phyAuditRole = PhyAuditRole::Rsu;
        receiverConfig.mobilityInstaller = [](Ptr<Node> node)
        {
            MobilityHelper mobility;
            mobility.SetMobilityModel(
                "ns3::ConstantPositionMobilityModel");
            mobility.Install(node);
        };

        const ItsStationNetworkResources receiver =
            ItsStationNetworkBuilder::Build(
                channel, ipv4, receiveCallback, receiverConfig);
        // Keep the receiver's node/socket alive through Simulator::Run().
        (void)receiver;

        {
            const auto itsStartTime =
                vanetza::Clock::time_point{
                    std::chrono::seconds{10}};
            vanetza::ManualRuntime runtime(itsStartTime);
            vanetza::geonet::MIB mib;
            ConfigureMib(mib, scenario.secured);

            vanetza::geonet::Router router(runtime, mib);
            router.set_address(mib.itsGnLocalGnAddr);
            ConfigurePosition(router, runtime);

            auto access = std::make_unique<Ns3AccessAdapter>(
                sender.node, sender.socket, mib, router);

            observation.context =
                std::make_shared<PacketContext>();
            observation.context->packetId = scenario.packetId;
            observation.context->senderNodeId = sender.node->GetId();
            observation.context->senderStationId = 9018;
            observation.context->simulationStep = 1;

            observation.completion =
                std::make_shared<TxCompletion>(
                    [&observation](const TxCompletionResult& result)
                    {
                        ++observation.completionCalls;
                        observation.completionResult = result;
                    });

            BuiltPacket built = BuildAccessPacket(
                scenario.kind, scenario, router, mib);
            observation.securedEnvelopeRoundTrip =
                built.securedEnvelopeRoundTrip;

            vanetza::access::DataRequest accessRequest{};
            TxBridgeContext::Push(
                observation.context, observation.completion);
            access->request(accessRequest, std::move(built.packet));

            const TxBridgeBinding afterRequest =
                TxBridgeContext::CurrentBinding();
            observation.bridgeEmptyAfterRequest =
                !afterRequest.context && !afterRequest.completion;

            if (destroyAccessBeforeRun)
            {
                observation.accessTxPendingAtShutdown =
                    observation.context &&
                    observation.context->pipelineStage ==
                        PipelineStage::ACCESS_TX &&
                    observation.context->pipelineResult ==
                        PipelineResult::OK;

                observation.completionPendingAtShutdown =
                    observation.completion &&
                    !observation.completion->IsCompleted();

                // Destroy Access while its ScheduleNow() event is pending.
                access.reset();
                observation.accessDestroyedBeforeRun = !access;
            }

            if (shutdownAccessAfterPrimaryBeforeDuplicate)
            {
                // The primary ScheduleNow() event runs at t=0.
                // The DENM duplicate is scheduled at t=100 us.
                // Shutdown at t=50 us must cancel that duplicate.
                Simulator::Schedule(
                    MicroSeconds(50),
                    [&access, &observation]()
                    {
                        observation.primaryTxCompletedBeforeShutdown =
                            observation.context &&
                            observation.context->pipelineStage ==
                                PipelineStage::TX_COMPLETE &&
                            observation.context->pipelineResult ==
                                PipelineResult::OK &&
                            observation.context->reason == "SendTo OK" &&
                            observation.completion &&
                            observation.completion->IsCompleted() &&
                            observation.completionCalls == 1 &&
                            observation.completionResult.status ==
                                TxCompletionStatus::Success &&
                            observation.completionResult.reason ==
                                "TX_COMPLETE";

                        access.reset();
                        observation.accessDestroyedAfterPrimaryTx =
                            !access;
                    });
            }

            Simulator::Stop(Seconds(1.0));
            Simulator::Run();
        }

        observation.udpDatagramsReceived = receiverCounter.received;
    }

    Simulator::Destroy();
    TxBridgeContext::Pop();
    return observation;
}

bool CheckRejectedScenario(
    const ScenarioSpec& scenario,
    const ScenarioObservation& observation)
{
    const std::string name = scenario.name;
    bool passed = true;

    if (scenario.secured)
    {
        const bool expectsValidEnvelope =
            scenario.mutation != Mutation::SecuredEnvelopeTrailingByte &&
            scenario.mutation != Mutation::SecuredEnvelopeTruncated;
        passed &= Check(
            observation.securedEnvelopeRoundTrip == expectsValidEnvelope,
            name + (expectsValidEnvelope
                ? "_V3_ENVELOPE_STRUCTURALLY_VALID"
                : "_V3_ENVELOPE_STRUCTURALLY_INVALID"));
    }

    passed &= Check(
        observation.udpDatagramsReceived == 0,
        name + "_NO_UDP_DATAGRAM");
    passed &= Check(
        observation.bridgeEmptyAfterRequest,
        name + "_TX_BRIDGE_CONSUMED");
    passed &= Check(
        observation.context &&
            observation.context->pipelineStage == PipelineStage::ACCESS_TX &&
            observation.context->pipelineResult == PipelineResult::FAIL &&
            observation.context->reason == scenario.expectedFailureReason,
        name + "_PACKET_CONTEXT_FAIL_CLOSED");
    passed &= Check(
        observation.completion &&
            observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status ==
                TxCompletionStatus::Failure &&
            observation.completionResult.reason ==
                scenario.expectedFailureReason,
        name + "_COMPLETION_FAILURE_EXACTLY_ONCE");

    std::cout << name
              << " OBSERVED_UDP_RX="
              << observation.udpDatagramsReceived
              << " COMPLETION_CALLS="
              << observation.completionCalls
              << " COMPLETION_REASON="
              << observation.completionResult.reason
              << " CONTEXT_REASON="
              << (observation.context
                      ? observation.context->reason
                      : "NO_CONTEXT")
              << '\n';
    return passed;
}

bool CheckAcceptedScenario(
    const ScenarioSpec& scenario,
    const ScenarioObservation& observation)
{
    const std::string name = scenario.name;
    bool passed = true;

    if (scenario.secured)
    {
        passed &= Check(
            observation.securedEnvelopeRoundTrip,
            name + "_V3_ENVELOPE_STRUCTURALLY_VALID");
    }

    passed &= Check(
        observation.udpDatagramsReceived > 0,
        name + "_UDP_DATAGRAM_RECEIVED");
    passed &= Check(
        observation.bridgeEmptyAfterRequest,
        name + "_TX_BRIDGE_CONSUMED");
    passed &= Check(
        observation.context &&
            observation.context->pipelineStage == PipelineStage::TX_COMPLETE &&
            observation.context->pipelineResult == PipelineResult::OK &&
            observation.context->reason == "SendTo OK",
        name + "_PACKET_CONTEXT_TX_COMPLETE");
    passed &= Check(
        observation.completion &&
            observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status ==
                TxCompletionStatus::Success &&
            observation.completionResult.reason == "TX_COMPLETE",
        name + "_COMPLETION_SUCCESS_EXACTLY_ONCE");

    std::cout << name
              << " OBSERVED_UDP_RX="
              << observation.udpDatagramsReceived
              << " COMPLETION_CALLS="
              << observation.completionCalls
              << " COMPLETION_REASON="
              << observation.completionResult.reason
              << '\n';
    return passed;
}

bool CheckShutdownScenario(
    const ScenarioObservation& observation)
{
    bool passed = true;

    passed &= Check(
        observation.accessDestroyedBeforeRun,
        "SHUTDOWN_ACCESS_DESTROYED_BEFORE_SIMULATOR_RUN");

    passed &= Check(
        observation.accessTxPendingAtShutdown,
        "SHUTDOWN_ACCESS_TX_WAS_PENDING");

    passed &= Check(
        observation.completionPendingAtShutdown,
        "SHUTDOWN_TX_COMPLETION_WAS_PENDING");

    passed &= Check(
        observation.bridgeEmptyAfterRequest,
        "SHUTDOWN_TX_BRIDGE_CONSUMED");

    passed &= Check(
        observation.udpDatagramsReceived == 0,
        "SHUTDOWN_NO_UDP_DATAGRAM_AFTER_ACCESS_DESTRUCTION");

    passed &= Check(
        observation.context &&
            observation.context->pipelineStage ==
                PipelineStage::ACCESS_TX &&
            observation.context->pipelineResult ==
                PipelineResult::FAIL &&
            observation.context->reason ==
                "access_adapter_shutdown",
        "SHUTDOWN_PACKET_CONTEXT_FAIL_CLOSED");

    passed &= Check(
        observation.completion &&
            observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status ==
                TxCompletionStatus::Failure &&
            observation.completionResult.reason ==
                "access_adapter_shutdown",
        "SHUTDOWN_COMPLETION_FAILURE_EXACTLY_ONCE");

    std::cout
        << "SHUTDOWN OBSERVED_UDP_RX="
        << observation.udpDatagramsReceived
        << " COMPLETION_CALLS="
        << observation.completionCalls
        << " COMPLETION_REASON="
        << observation.completionResult.reason
        << " CONTEXT_REASON="
        << (observation.context
                ? observation.context->reason
                : "NO_CONTEXT")
        << '\n';

    return passed;
}

bool CheckDenmDuplicateControlScenario(
    const ScenarioObservation& observation)
{
    bool passed = true;

    passed &= Check(
        observation.udpDatagramsReceived == 2,
        "DENM_DUPLICATE_CONTROL_EXACTLY_TWO_UDP_DATAGRAMS");

    passed &= Check(
        observation.bridgeEmptyAfterRequest,
        "DENM_DUPLICATE_CONTROL_TX_BRIDGE_CONSUMED");

    passed &= Check(
        observation.context &&
            observation.context->pipelineStage == PipelineStage::TX_COMPLETE &&
            observation.context->pipelineResult == PipelineResult::OK,
        "DENM_DUPLICATE_CONTROL_PRIMARY_TX_COMPLETE");

    passed &= Check(
        observation.completion &&
            observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status ==
                TxCompletionStatus::Success &&
            observation.completionResult.reason == "TX_COMPLETE",
        "DENM_DUPLICATE_CONTROL_COMPLETION_EXACTLY_ONCE");

    std::cout
        << "DENM_DUPLICATE_CONTROL UDP_RX="
        << observation.udpDatagramsReceived
        << " COMPLETION_CALLS="
        << observation.completionCalls
        << std::endl;

    return passed;
}

bool CheckDenmDuplicateCancellationScenario(
    const ScenarioObservation& observation)
{
    bool passed = true;

    passed &= Check(
        observation.primaryTxCompletedBeforeShutdown,
        "DENM_DUPLICATE_PRIMARY_COMPLETED_BEFORE_SHUTDOWN");

    passed &= Check(
        observation.accessDestroyedAfterPrimaryTx,
        "DENM_DUPLICATE_ACCESS_DESTROYED_AT_50US");

    passed &= Check(
        observation.udpDatagramsReceived == 1,
        "DENM_DUPLICATE_CANCELLED_NO_SECOND_UDP_DATAGRAM");

    passed &= Check(
        observation.context &&
            observation.context->pipelineStage == PipelineStage::TX_COMPLETE &&
            observation.context->pipelineResult == PipelineResult::OK &&
            observation.context->reason == "SendTo OK",
        "DENM_DUPLICATE_CANCELLED_PRIMARY_CONTEXT_REMAINS_SUCCESS");

    passed &= Check(
        observation.completion &&
            observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status ==
                TxCompletionStatus::Success &&
            observation.completionResult.reason == "TX_COMPLETE",
        "DENM_DUPLICATE_CANCELLED_COMPLETION_EXACTLY_ONCE");

    std::cout
        << "DENM_DUPLICATE_CANCELLED UDP_RX="
        << observation.udpDatagramsReceived
        << " COMPLETION_CALLS="
        << observation.completionCalls
        << std::endl;

    return passed;
}

} // namespace

int main()
{
    std::cout
        << "===== ACCESS_TX GEONETWORKING HEADER FAIL-CLOSED =====\n";

    const std::vector<ScenarioSpec> scenarios{
        // Positive controls: all three supported packet types, both modes.
        {"VALID_BEACON_UNSECURED", PacketKind::Beacon, false,
         Mutation::None, 0x00, 1, 1, true, "", 971001},
        {"VALID_SHB_UNSECURED_NONZERO_TRAFFIC_CLASS", PacketKind::Shb, false,
         Mutation::None, 0xc5, 1, 1, true, "", 971002},
        {"VALID_GBC_UNSECURED_HOP_LIMIT_4_NONZERO_TRAFFIC_CLASS",
         PacketKind::GbcCircle, false, Mutation::None,
         0xc5, 4, 4, true, "", 971003},
        {"VALID_BEACON_SECURED", PacketKind::Beacon, true,
         Mutation::None, 0x00, 1, 1, true, "", 971004},
        {"VALID_SHB_SECURED_NONZERO_TRAFFIC_CLASS", PacketKind::Shb, true,
         Mutation::None, 0xc5, 1, 1, true, "", 971005},
        {"VALID_GBC_SECURED_HOP_LIMIT_4_NONZERO_TRAFFIC_CLASS",
         PacketKind::GbcCircle, true, Mutation::None,
         0xc5, 4, 4, true, "", 971006},

        // Common Header failures.
        {"INVALID_COMMON_RESERVED_UNSECURED", PacketKind::Shb, false,
         Mutation::CommonReserved1, 0x00, 1, 1, false,
         "geonet_common_header_validation_failed", 971101},
        {"INVALID_COMMON_NEXT_HEADER_SECURED", PacketKind::Shb, true,
         Mutation::CommonNextHeader, 0x00, 1, 1, false,
         "geonet_common_header_validation_failed", 971102},
        {"INVALID_SHB_DECLARED_PAYLOAD_LENGTH_SECURED", PacketKind::Shb, true,
         Mutation::CommonPayloadLengthPlusOne, 0x00, 1, 1, false,
         "geonet_common_header_validation_failed", 971103},
        {"INVALID_GBC_DECLARED_PAYLOAD_LENGTH_UNSECURED", PacketKind::GbcCircle, false,
         Mutation::CommonPayloadLengthPlusOne, 0x00, 10, 10, false,
         "geonet_common_header_validation_failed", 971104},
        {"INVALID_GBC_BASIC_HOP_ABOVE_MAXIMUM_SECURED", PacketKind::GbcCircle, true,
         Mutation::BasicHopLimitAboveMaximum, 0x00, 4, 5, false,
         "geonet_common_header_validation_failed", 971105},

        // Extended Header and source-position failures.
        {"INVALID_BEACON_SOURCE_POSITION_UNSECURED", PacketKind::Beacon, false,
         Mutation::InvalidSourcePosition, 0x00, 1, 1, false,
         "geonet_beacon_header_validation_failed", 971201},
        {"INVALID_BEACON_TRAILING_BYTES_SECURED", PacketKind::Beacon, true,
         Mutation::TrailingGeoNetworkingByte, 0x00, 1, 1, false,
         "geonet_beacon_header_validation_failed", 971202},
        {"INVALID_SHB_SOURCE_POSITION_UNSECURED", PacketKind::Shb, false,
         Mutation::InvalidSourcePosition, 0x00, 1, 1, false,
         "geonet_shb_header_validation_failed", 971203},
        {"INVALID_SHB_TRAILING_BYTES_SECURED", PacketKind::Shb, true,
         Mutation::TrailingGeoNetworkingByte, 0x00, 1, 1, false,
         "geonet_shb_header_validation_failed", 971204},
        {"INVALID_GBC_RESERVED1_UNSECURED", PacketKind::GbcCircle, false,
         Mutation::GbcReserved1, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971205},
        {"INVALID_GBC_RESERVED2_SECURED", PacketKind::GbcCircle, true,
         Mutation::GbcReserved2, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971206},
        {"INVALID_GBC_CIRCLE_RADIUS_UNSECURED", PacketKind::GbcCircle, false,
         Mutation::GbcCircleRadiusZero, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971207},
        {"INVALID_GBC_CIRCLE_DISTANCE_B_UNSECURED", PacketKind::GbcCircle, false,
         Mutation::GbcCircleDistanceBNonzero, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971209},
        {"INVALID_GBC_CIRCLE_ANGLE_SECURED", PacketKind::GbcCircle, true,
         Mutation::GbcCircleAngleNonzero, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971210},
        {"INVALID_GBC_SOURCE_POSITION_SECURED", PacketKind::GbcCircle, true,
         Mutation::InvalidSourcePosition, 0x00, 10, 10, false,
         "geonet_gbc_header_validation_failed", 971208},

        // Unsupported but parseable GeoNetworking header type.
        {"UNSUPPORTED_HEADER_TYPE_UNSECURED", PacketKind::Shb, false,
         Mutation::UnsupportedHeaderType, 0x00, 1, 1, false,
         "unsupported_geonet_header_type", 971301},
        {"UNSUPPORTED_HEADER_TYPE_SECURED", PacketKind::Shb, true,
         Mutation::UnsupportedHeaderType, 0x00, 1, 1, false,
         "unsupported_geonet_header_type", 971302},

        // Basic Header and SecuredMessage V3 envelope failures. These are
        // real Access/socket scenarios, not source-text-only assertions.
        {"INVALID_BASIC_VERSION_UNSECURED", PacketKind::Shb, false,
         Mutation::BasicHeaderVersion, 0x00, 1, 1, false,
         "basic_header_validation_failed", 971401},
        {"INVALID_BASIC_RESERVED_UNSECURED", PacketKind::Shb, false,
         Mutation::BasicHeaderReserved, 0x00, 1, 1, false,
         "basic_header_validation_failed", 971402},
        {"INVALID_BASIC_NEXT_HEADER_SECURED", PacketKind::Shb, true,
         Mutation::BasicHeaderNextHeader, 0x00, 1, 1, false,
         "basic_header_validation_failed", 971403},
        {"INVALID_BASIC_ZERO_HOP_LIMIT_UNSECURED", PacketKind::Shb, false,
         Mutation::BasicHeaderZeroHopLimit, 0x00, 1, 1, false,
         "basic_header_validation_failed", 971404},
        {"INVALID_V3_ENVELOPE_TRAILING_BYTE", PacketKind::Shb, true,
         Mutation::SecuredEnvelopeTrailingByte, 0x00, 1, 1, false,
         "secured_message_validation_failed", 971405},
        {"INVALID_V3_ENVELOPE_TRUNCATED", PacketKind::Shb, true,
         Mutation::SecuredEnvelopeTruncated, 0x00, 1, 1, false,
         "secured_message_validation_failed", 971406},
    };

    bool passed = true;
    for (const ScenarioSpec& scenario : scenarios)
    {
        std::cout << "\n===== CASE " << scenario.name
                  << " kind=" << PacketKindName(scenario.kind)
                  << " secured=" << (scenario.secured ? "YES" : "NO")
                  << " =====\n";

        const ScenarioObservation observation = RunScenario(scenario);
        passed &= scenario.expectValid
            ? CheckAcceptedScenario(scenario, observation)
            : CheckRejectedScenario(scenario, observation);
    }

    std::cout
        << "\\n===== CASE SHUTDOWN_BEFORE_SIMULATOR_RUN =====\\n";

    const ScenarioSpec shutdownScenario{
        "SHUTDOWN_BEFORE_SIMULATOR_RUN",
        PacketKind::Shb,
        false,
        Mutation::None,
        0x00,
        1,
        1,
        true,
        "",
        971007
    };

    const ScenarioObservation shutdownObservation =
        RunScenario(shutdownScenario, true);

    passed &= CheckShutdownScenario(shutdownObservation);

    const char* runDuplicateLifecycleTests =
        std::getenv("V2X_RUN_DUPLICATE_LIFECYCLE_TESTS");

    if (runDuplicateLifecycleTests != nullptr &&
        runDuplicateLifecycleTests[0] == '1' &&
        runDuplicateLifecycleTests[1] == '\0')
    {
        std::cout
            << "\n===== DENM DUPLICATE HOOK CONTROL =====\n";

        const ScenarioSpec denmDuplicateScenario{
            "DENM_DUPLICATE_HOOK_CONTROL",
            PacketKind::Shb,
            true,
            Mutation::None,
            0x00,
            1,
            1,
            true,
            "",
            971008
        };

        if (::setenv("V2X_DENM_DUPLICATE", "1", 1) != 0)
        {
            std::cout << "FAIL DENM_DUPLICATE_ENV_SETUP\n";
            passed = false;
        }
        else
        {
            const ScenarioObservation duplicateControl =
                RunScenario(denmDuplicateScenario);

            passed &= CheckDenmDuplicateControlScenario(
                duplicateControl);

            std::cout
                << "\n===== DENM DUPLICATE CANCEL AT 50 US =====\n";

            const ScenarioObservation duplicateCancellation =
                RunScenario(
                    denmDuplicateScenario,
                    false,
                    true);

            passed &= CheckDenmDuplicateCancellationScenario(
                duplicateCancellation);

            if (::unsetenv("V2X_DENM_DUPLICATE") != 0)
            {
                std::cout << "FAIL DENM_DUPLICATE_ENV_CLEANUP\n";
                passed = false;
            }
        }
    }
    else
    {
        std::cout
            << "DENM_DUPLICATE_LIFECYCLE_TESTS=SKIPPED "
            << "(set V2X_RUN_DUPLICATE_LIFECYCLE_TESTS=1 "
            << "to enable)\n";
    }

    if (!passed)
    {
        std::cout
            << "ACCESS_TX_GEONET_HEADERS_FAIL_CLOSED=FAIL\n";
        return 1;
    }

    std::cout
        << "ACCESS_TX_GEONET_HEADERS_FAIL_CLOSED=PASS\n";
    return 0;
}
