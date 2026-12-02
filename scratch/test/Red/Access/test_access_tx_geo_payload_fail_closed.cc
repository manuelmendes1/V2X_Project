#include <cstdint>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include <vanetza/access/data_request.hpp>
#include <vanetza/common/archives.hpp>
#include <vanetza/common/byte_buffer.hpp>
#include <vanetza/common/byte_buffer_convertible.hpp>
#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/geonet/address.hpp>
#include <vanetza/geonet/basic_header.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/geonet/serialization_buffer.hpp>
#include <vanetza/net/chunk_packet.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/units/time.hpp>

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

struct UdpReceiverCounter
{
    std::uint32_t received{0};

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
    std::uint32_t udpDatagramsReceived{0};
    unsigned completionCalls{0};
    TxCompletionResult completionResult{};
    bool bridgeEmptyAfterRequest{false};
    bool envelopeRoundTrip{false};
    std::shared_ptr<PacketContext> context;
    std::shared_ptr<TxCompletion> completion;
};

bool Check(bool condition, const std::string& name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

void ConfigureMib(vanetza::geonet::MIB& mib)
{
    const vanetza::MacAddress localMac{
        0x02, 0x00, 0x00, 0x00, 0x00, 0x11};
    mib.itsGnLocalGnAddr = vanetza::geonet::Address(localMac);
    mib.itsGnSecurity = true;
    mib.itsGnMaxSduSize = 1400;
    mib.itsGnMaxPacketLifetime.encode(
        vanetza::units::Duration::from_value(10.0));
    mib.itsGnDefaultPacketLifetime.encode(
        vanetza::units::Duration::from_value(1.0));
    mib.vanetzaDisableBeaconing = true;
}

vanetza::ByteBuffer MakeV3Envelope(const vanetza::ByteBuffer& innerPayload)
{
    auto message =
        vanetza::security::v3::SecuredMessage::with_signed_data();
    message.set_payload(innerPayload);

    // This is a structural fixture only. It is deliberately not a
    // cryptographically valid signature and is never used for verification.
    message.set_dummy_signature();
    message.set_its_aid(kTestItsAid);
    message.set_generation_time(1);
    message.set_signer_identifier_self();
    return message.encode();
}

bool IsStructurallyValidV3Envelope(const vanetza::ByteBuffer& encoded)
{
    if (encoded.empty())
    {
        return false;
    }

    const std::string serialized(encoded.begin(), encoded.end());
    std::istringstream input(serialized, std::ios::in | std::ios::binary);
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

std::unique_ptr<vanetza::ChunkPacket> MakeAccessPacket(
    const vanetza::ByteBuffer& innerPayload,
    bool& envelopeRoundTrip)
{
    vanetza::geonet::MIB mib;
    ConfigureMib(mib);

    vanetza::geonet::BasicHeader basic(mib);
    basic.next_header = vanetza::geonet::NextHeaderBasic::Secured;

    vanetza::ByteBuffer networkBytes;
    vanetza::geonet::serialize_into_buffer(basic, networkBytes);

    const vanetza::ByteBuffer securedEnvelope = MakeV3Envelope(innerPayload);
    envelopeRoundTrip = IsStructurallyValidV3Envelope(securedEnvelope);
    networkBytes.insert(
        networkBytes.end(), securedEnvelope.begin(), securedEnvelope.end());

    auto packet = std::make_unique<vanetza::ChunkPacket>();
    (*packet)[vanetza::OsiLayer::Network] =
        vanetza::ByteBufferConvertible(std::move(networkBytes));
    return packet;
}

ScenarioObservation RunScenario(
    const vanetza::ByteBuffer& innerPayload,
    std::uint64_t packetId,
    const std::string& scenarioName)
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
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
            mobility.Install(node);
        };

        const ItsStationNetworkResources sender =
            ItsStationNetworkBuilder::Build(
                channel, ipv4, noReceiveCallback, senderConfig);

        ItsStationNetworkConfig receiverConfig{};
        receiverConfig.initialPosition = Vector(2.0, 0.0, 0.0);
        receiverConfig.phyAuditRole = PhyAuditRole::Rsu;
        receiverConfig.mobilityInstaller = [](Ptr<Node> node)
        {
            MobilityHelper mobility;
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
            mobility.Install(node);
        };
        const Callback<void, Ptr<Socket>> receiveCallback =
            MakeCallback(&UdpReceiverCounter::Receive, &receiverCounter);
        const ItsStationNetworkResources receiver =
            ItsStationNetworkBuilder::Build(
                channel, ipv4, receiveCallback, receiverConfig);

        {
            vanetza::ManualRuntime runtime(vanetza::Clock::time_point{});
            vanetza::geonet::MIB mib;
            ConfigureMib(mib);

            vanetza::geonet::Router router(runtime, mib);
            router.set_address(mib.itsGnLocalGnAddr);

            Ns3AccessAdapter access(
                sender.node, sender.socket, mib, router);

            observation.context = std::make_shared<PacketContext>();
            observation.context->packetId = packetId;
            observation.context->senderNodeId = sender.node->GetId();
            observation.context->senderStationId = 9018;
            observation.context->simulationStep = 1;

            observation.completion = std::make_shared<TxCompletion>(
                [&observation](const TxCompletionResult& result)
                {
                    ++observation.completionCalls;
                    observation.completionResult = result;
                });

            bool envelopeRoundTrip = false;
            std::unique_ptr<vanetza::ChunkPacket> packet =
                MakeAccessPacket(innerPayload, envelopeRoundTrip);
            observation.envelopeRoundTrip = envelopeRoundTrip;

            std::cout << scenarioName
                      << " V3_ENVELOPE_ROUNDTRIP="
                      << (envelopeRoundTrip ? "PASS" : "FAIL") << '\n';

            vanetza::access::DataRequest accessRequest{};
            TxBridgeContext::Push(
                observation.context, observation.completion);
            access.request(accessRequest, std::move(packet));

            const TxBridgeBinding afterRequest =
                TxBridgeContext::CurrentBinding();
            observation.bridgeEmptyAfterRequest =
                !afterRequest.context && !afterRequest.completion;

            Simulator::Stop(Seconds(1.0));
            Simulator::Run();
        }

        observation.udpDatagramsReceived = receiverCounter.received;
    }

    Simulator::Destroy();
    TxBridgeContext::Pop();
    return observation;
}

bool CheckFailClosedScenario(
    const ScenarioObservation& observation,
    const std::string& expectedReason,
    const std::string& scenarioName)
{
    bool passed = true;

    passed &= Check(
        observation.envelopeRoundTrip,
        scenarioName + "_V3_ENVELOPE_STRUCTURALLY_VALID");
    passed &= Check(
        observation.udpDatagramsReceived == 0,
        scenarioName + "_NO_UDP_DATAGRAM");
    passed &= Check(
        observation.bridgeEmptyAfterRequest,
        scenarioName + "_TX_BRIDGE_CONSUMED");
    passed &= Check(
        observation.context &&
            observation.context->pipelineStage == PipelineStage::ACCESS_TX &&
            observation.context->pipelineResult == PipelineResult::FAIL &&
            observation.context->reason == expectedReason,
        scenarioName + "_PACKET_CONTEXT_FAIL_CLOSED");
    passed &= Check(
        observation.completion && observation.completion->IsCompleted() &&
            observation.completionCalls == 1 &&
            observation.completionResult.status == TxCompletionStatus::Failure &&
            observation.completionResult.reason == expectedReason,
        scenarioName + "_COMPLETION_FAILURE_EXACTLY_ONCE");

    std::cout << scenarioName
              << " OBSERVED_UDP_RX=" << observation.udpDatagramsReceived
              << " COMPLETION_CALLS=" << observation.completionCalls;
    if (observation.completion)
    {
        std::cout << " COMPLETION_REASON="
                  << observation.completionResult.reason;
    }
    if (observation.context)
    {
        std::cout << " CONTEXT_REASON=" << observation.context->reason;
    }
    std::cout << '\n';

    return passed;
}

} // namespace

int main()
{
    std::cout << "===== ACCESS_TX SECURED GEONETWORKING PAYLOAD FAIL-CLOSED =====\n";

    // Case 1: the SecuredMessage envelope is structurally valid but its
    // embedded GeoNetworking payload is empty. Extraction must fail closed.
    const vanetza::ByteBuffer emptyPayload;
    const ScenarioObservation extractionFailure = RunScenario(
        emptyPayload, 970001, "EMPTY_GEO_PAYLOAD");

    // Case 2: extraction succeeds, but two bytes cannot encode a CommonHeader.
    const vanetza::ByteBuffer shortPayload{0x01, 0x02};
    const ScenarioObservation commonHeaderFailure = RunScenario(
        shortPayload, 970002, "SHORT_GEO_PAYLOAD");

    bool passed = true;
    passed &= CheckFailClosedScenario(
        extractionFailure,
        "secured_geo_payload_extraction_failed",
        "EMPTY_GEO_PAYLOAD");
    passed &= CheckFailClosedScenario(
        commonHeaderFailure,
        "secured_geo_payload_common_parse_failed",
        "SHORT_GEO_PAYLOAD");

    if (!passed)
    {
        std::cout << "ACCESS_TX_GEO_PAYLOAD_FAIL_CLOSED=FAIL\n";
        return 1;
    }

    std::cout << "ACCESS_TX_GEO_PAYLOAD_FAIL_CLOSED=PASS\n";
    return 0;
}
