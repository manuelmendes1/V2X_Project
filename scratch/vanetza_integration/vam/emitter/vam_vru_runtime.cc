#include "vanetza_integration/vam/emitter/vam_vru_runtime.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>

#include <ns3/log.h>
#include <ns3/simulator.h>

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/geonet/address.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/net/cohesive_packet.hpp>
#include <vanetza/net/mac_address.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/net/packet.hpp>
#include <vanetza/security/delegating_security_entity.hpp>
#include <vanetza/units/angle.hpp>

#include "vanetza_integration/context/its_station/address/its_station_address_builder.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/vam/time/vam_logical_clock.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/station_registry/station_endpoint_registry.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/core/packet_id_tag/packet_id_tag.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/rx/rx_context/geonet_rx_permissions.h"
#include "vanetza_integration/sumo_adapter/sumo_geodetic_transform.h"
#include "vanetza_integration/vam/rx/vam_rx_pipeline.h"
#include "vanetza_integration/vam/service/vam_service.h"
#include "vanetza_integration/vam/transport/vam_transport_gateway.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_dcc_adapter.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

#include "ns3/mac48-address.h"
#include "ns3/mobility-model.h"
#include "ns3/packet-socket-address.h"

namespace ns3
{

namespace
{

class VamVruPositionProvider final : public vanetza::PositionProvider
{
public:
    VamVruPositionProvider(
        Ptr<Node> node,
        vanetza::Clock::time_point itsStartTime)
        : m_node(std::move(node)),
          m_itsStartTime(itsStartTime)
    {
    }

    const vanetza::PositionFix& position_fix() override
    {
        const auto nowUs = Simulator::Now().GetMicroSeconds();

        ItsTimestamp timestamp{};
        std::string timeError;

        if (nowUs < 0 ||
            !ItsTimeConverter::Resolve(
                m_itsStartTime,
                nowUs,
                timestamp,
                timeError))
        {
            throw std::runtime_error(
                "Cannot resolve VAM VRU position timestamp: " +
                timeError);
        }

        m_fix.timestamp = vanetza::Clock::time_point{
            std::chrono::microseconds(timestamp.microsecondsIts)};

        const auto mobility =
            m_node->GetObject<MobilityModel>();

        if (mobility == nullptr)
        {
            throw std::runtime_error(
                "VAM VRU node has no mobility model");
        }

        const auto position = mobility->GetPosition();

        Wgs84Position geodetic{};
        std::string error;

        if (!SumoGeodeticTransform::ResolveWgs84(
                std::nullopt,
                SimulationContext::sumoProjection,
                SumoProjectedPosition{position.x, position.y},
                geodetic,
                error))
        {
            throw std::runtime_error(
                "Cannot provide VAM VRU WGS84 position: " + error);
        }

        m_fix.latitude =
            vanetza::units::GeoAngle::from_value(geodetic.latitudeDeg);
        m_fix.longitude =
            vanetza::units::GeoAngle::from_value(geodetic.longitudeDeg);
        m_fix.confidence = vanetza::PositionConfidence();

        return m_fix;
    }

private:
    Ptr<Node> m_node;
    vanetza::Clock::time_point m_itsStartTime;
    vanetza::PositionFix m_fix;
};

class SingleCredentialProvider final
    : public ActiveCredentialProvider
{
public:
    explicit SingleCredentialProvider(
        const VehicleCredential& credential)
        : m_credential(credential)
    {
    }

    const VehicleCredential* GetActiveCredential() const override
    {
        return &m_credential;
    }

private:
    VehicleCredential m_credential;
};

std::int64_t ReceivedAtUnixMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch())
        .count();
}

} // namespace

VamVruRuntime::VamVruRuntime(
    VamVruEmitterEndpoint& endpoint,
    std::string credentialId,
    std::string credentialCertFile,
    std::string credentialKeyFile,
    std::string pkiRunDirectory)
    : m_endpoint(endpoint),
      m_credentialId(std::move(credentialId)),
      m_credentialCertFile(std::move(credentialCertFile)),
      m_credentialKeyFile(std::move(credentialKeyFile)),
      m_pkiRunDirectory(std::move(pkiRunDirectory))
{
}

VamVruRuntime::~VamVruRuntime()
{
    Shutdown();
}

bool
VamVruRuntime::Initialize()
{
    if (m_initialized)
    {
        return true;
    }

    const ItsStationState& station = m_endpoint.StationState();

    if (!station.networkInitialized ||
        station.node == nullptr ||
        station.socket == nullptr)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR station network is not initialized");
        return false;
    }

    if (m_credentialCertFile.empty() ||
        m_credentialKeyFile.empty())
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR missing VAM credential material");
        return false;
    }

    if (SimulationContext::itsStartTime.empty())
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR explicit --itsStartTime required");
        return false;
    }

    vanetza::Clock::time_point itsStartTime;
    std::string parseError;

    if (!ItsStartTimeParser::ParseUtc(
            SimulationContext::itsStartTime,
            itsStartTime,
            parseError))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR invalid UTC ITS start time: "
            << SimulationContext::itsStartTime
            << " reason=" << parseError);
        return false;
    }

    const std::string pkiRunDirectory =
        SimulationContext::ResolvePkiRunDirectory(
            m_pkiRunDirectory,
            "ns3-runtime",
            "trust-store/trusted-root.cert");

    try
    {
        m_runtime =
            std::make_unique<vanetza::ManualRuntime>(itsStartTime);

        m_position = std::make_unique<VamVruPositionProvider>(
            station.node,
            itsStartTime);

        m_credential = std::make_unique<VehicleCredential>(
            m_credentialId,
            m_endpoint.PersonId(),
            0,
            m_credentialCertFile,
            m_credentialKeyFile);

        m_credentialProvider =
            std::make_unique<SingleCredentialProvider>(*m_credential);

        m_materialResolver =
            std::make_unique<FileCredentialMaterialResolver>();

        auto signService =
            std::make_unique<DenmV3SignService>(
                *m_runtime,
                *m_position,
                m_endpoint.StationId(),
                *m_credentialProvider,
                *m_materialResolver,
                pkiRunDirectory);

        auto verifyService =
            std::make_unique<V2xV3VerifyService>(
                *m_runtime,
                *m_position,
                "",
                "",
                "",
                pkiRunDirectory,
                "",
                "",
                "",
                SimulationContext::vamRevocationDirectory
            );

        m_securityEntity =
            std::make_unique<vanetza::security::DelegatingSecurityEntity>(
                std::move(signService),
                std::move(verifyService));
    }
    catch (const std::exception& error)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR security initialization failed: "
            << error.what());
        Shutdown();
        return false;
    }

    m_mib = std::make_unique<vanetza::geonet::MIB>();
    m_mib->vanetzaDisableBeaconing = false;
    m_mib->itsGnSecurity = true;
    m_mib->itsGnSnDecapResultHandling =
        vanetza::geonet::SecurityDecapHandling::Strict;

    vanetza::geonet::Address localAddress;

    if (!ItsStationAddressBuilder::Build(
            station.identity,
            localAddress))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR failed to construct VRU GN_ADDR");
        Shutdown();
        return false;
    }

    m_mib->itsGnLocalGnAddr = localAddress;

    m_router =
        std::make_unique<vanetza::geonet::Router>(*m_runtime, *m_mib);
    m_router->set_security_entity(m_securityEntity.get());
    m_router->set_address(localAddress);

    m_router->packet_dropped =
        [](vanetza::geonet::Router::PacketDropReason reason)
        {
            NS_LOG_UNCOND(
                "[VAM_VRU_ROUTER_DROP] reason="
                << static_cast<int>(reason));
        };

    m_router->forwarding_stopped =
        [](vanetza::geonet::Router::ForwardingStopReason reason)
        {
            NS_LOG_UNCOND(
                "[VAM_VRU_ROUTER_FORWARD_STOP] reason="
                << static_cast<int>(reason));
        };

    m_access = std::make_unique<Ns3AccessAdapter>(
        m_endpoint.StationState(),
        *m_mib,
        *m_router);

    m_dccAdapter = std::make_unique<Ns3DccAdapter>(
        *m_access,
        *m_runtime,
        itsStartTime,
        m_endpoint.LogicalId(),
        station.node->GetId(),
        m_endpoint.StationId(),
        "vru");

    m_router->set_access_interface(m_dccAdapter.get());

    try
    {
        m_router->update_position(m_position->position_fix());
    }
    catch (const std::exception& error)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] ERROR initial position unavailable: "
            << error.what());
        Shutdown();
        return false;
    }

    m_btpAdapter =
        std::make_unique<VanetzaBtpAdapter>(*m_router, *m_mib);

    m_btpAdapter->SetRxHandler(
        kVamBtpPort,
        [this](const VanetzaBtpAdapter::RxData& rx)
        {
            HandleVamIndication(rx);
        });

    station.socket->SetRecvCallback(
        MakeCallback(&VamVruRuntime::OnSocketReceive, this));

    m_initialized = true;
    m_dccAdapter->SynchronizeRuntimeScheduler();

    NS_LOG_UNCOND(
        "[VAM_VRU_RUNTIME] READY"
        << " logical_id=" << m_endpoint.LogicalId()
        << " station_id=" << m_endpoint.StationId()
        << " credential=" << m_credentialId
        << " node_id=" << station.node->GetId()
        << " link_mac=" << m_endpoint.GetLinkMac()
        << " pki_run=" << pkiRunDirectory
        << " signer=ETSI_V3_VAM");

    return true;
}

void
VamVruRuntime::Shutdown()
{
    ItsStationState& station = m_endpoint.StationState();

    if (station.socket != nullptr)
    {
        station.socket->SetRecvCallback(
            Callback<void, Ptr<Socket>>());
    }

    m_btpAdapter.reset();
    m_dccAdapter.reset();
    m_access.reset();
    m_router.reset();
    m_securityEntity.reset();
    m_position.reset();
    m_mib.reset();
    m_runtime.reset();
    m_materialResolver.reset();
    m_credentialProvider.reset();
    m_credential.reset();
    m_initialized = false;
}

bool
VamVruRuntime::IsInitialized() const
{
    return m_initialized;
}

bool
VamVruRuntime::Send(
    const std::shared_ptr<PacketContext>& context,
    const vanetza_integration::vam::VamInput& input,
    bool includeLowFrequencyContainer,
    uint8_t trafficClass,
    std::shared_ptr<TxCompletion> completion)
{
    if (!m_initialized || !m_btpAdapter || !m_dccAdapter)
    {
        return false;
    }

    m_dccAdapter->SynchronizeRuntimeForTransmit();

    try
    {
        m_router->update_position(m_position->position_fix());
    }
    catch (const std::exception& error)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RUNTIME] TX position unavailable: "
            << error.what());
        return false;
    }

    if (completion)
    {
        VamTransportGateway gateway(
            [this](
                PacketContext& packetContext,
                const BtpTxRequest& request,
                const std::vector<uint8_t>& payload,
                std::shared_ptr<TxCompletion>)
            {
                const bool sent =
                    m_btpAdapter->SendBtpB(
                        packetContext,
                        request,
                        payload);

                m_dccAdapter->SynchronizeRuntimeScheduler();
                return sent;
            });

        return VamService::Send(
            context,
            input,
            includeLowFrequencyContainer,
            gateway,
            trafficClass,
            std::move(completion));
    }

    VamTransportGateway gateway(
        [this](
            PacketContext& packetContext,
            const BtpTxRequest& request,
            const std::vector<uint8_t>& payload)
        {
            const bool sent =
                m_btpAdapter->SendBtpB(
                    packetContext,
                    request,
                    payload);

            m_dccAdapter->SynchronizeRuntimeScheduler();
            return sent;
        });

    return VamService::Send(
        context,
        input,
        includeLowFrequencyContainer,
        gateway,
        trafficClass,
        {});
}

bool
VamVruRuntime::TryReceiveVam(
    vanetza_integration::vam::VamMessage& message)
{
    return m_reception.TryPop(message);
}

void
VamVruRuntime::OnSocketReceive(Ptr<Socket> socket)
{
    Ptr<Packet> packet;
    Address from;

    while ((packet = socket->RecvFrom(from)) != nullptr)
    {
        ReceivePacket(packet, from);
    }
}

void
VamVruRuntime::ReceivePacket(
    Ptr<Packet> packet,
    const Address& from)
{
    const ItsStationState& station = m_endpoint.StationState();

    if (!m_initialized ||
        !m_router ||
        station.node == nullptr ||
        packet == nullptr ||
        packet->GetSize() == 0)
    {
        return;
    }

    if (!PacketSocketAddress::IsMatchingType(from))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: unsupported bearer source address");
        return;
    }

    const PacketSocketAddress sourceAddress =
        PacketSocketAddress::ConvertFrom(from);
    const Address physical = sourceAddress.GetPhysicalAddress();

    if (!Mac48Address::IsMatchingType(physical))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: source is not a Mac48Address");
        return;
    }

    const Mac48Address sourceMac =
        Mac48Address::ConvertFrom(physical);

    const StationEndpointIdentity* sender =
        StationEndpointRegistry::Instance().GetByMac(sourceMac);

    if (sender == nullptr)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] SENDER_NOT_FOUND source_mac=" << sourceMac);
        return;
    }

    const auto now = Simulator::Now();

    if (!SimulationContext::itsEpoch.has_value())
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: ITS epoch is not configured");
        return;
    }

    std::uint64_t logicalSumoTimeUs = 0;
    std::string logicalClockError;

    if (!VamLogicalClock::Instance().ResolveSumoTimeUs(
            now.GetMicroSeconds(),
            logicalSumoTimeUs,
            logicalClockError))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: logical SUMO time unavailable: "
            << logicalClockError);
        return;
    }

    if (logicalSumoTimeUs > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: logical SUMO time exceeds int64 range");
        return;
    }

    ItsTimestamp itsTimestamp{};
    std::string itsError;

    if (!ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch,
            static_cast<std::int64_t>(logicalSumoTimeUs),
            itsTimestamp,
            itsError))
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] Dropped: ITS time unavailable: " << itsError);
        return;
    }

    const std::uint32_t size = packet->GetSize();

    std::vector<std::uint8_t> buffer(size);
    packet->CopyData(buffer.data(), buffer.size());

    PacketContext context{};
    context.simulationStep =
        static_cast<std::int64_t>(SimulationContext::simulationStep);
    context.simulationTime = now.GetSeconds();
    context.timestamp =
        static_cast<std::uint64_t>(now.GetMicroSeconds());
    context.itsTimestampMs = itsTimestamp.millisecondsIts;

    context.senderVehId = sender->vehicleId;
    context.senderNodeId = sender->nodeId;
    context.senderStationId = sender->stationId;

    context.receiverVehId = station.identity.logicalId;
    context.receiverNodeId = station.node->GetId();
    context.receiverStationId = station.identity.stationId;

    context.geonet.senderLinkMac = sender->linkMac;
    context.geonet.hasSenderLinkMac = sender->linkMacInitialized;

    PacketIdTag tag;

    if (packet->PeekPacketTag(tag) && tag.GetPacketId() != 0)
    {
        context.packetId = tag.GetPacketId();
    }
    else
    {
        context.packetId =
            PacketIdManager::Instance().NextPacketId();
    }

    context.vehiclePacketId = 0;
    context.sequenceId = 0;

    context.AdvancePipeline(PipelineStage::RAW_RX);
    context.payload.type = PayloadType::RAW;
    context.payload.bytes = buffer;
    context.payload.signatureSize = 0;
    context.reason = "VAM_VRU_RX_FRAME_RECEIVED";

    context.AdvancePipeline(PipelineStage::ACCESS_RX);
    context.MarkSuccess();
    context.reason = "VAM_VRU_ACCESS_RX";

    NS_LOG_UNCOND(
        "[VAM_VRU_RX] frame size="
        << size
        << " receiver=" << m_endpoint.LogicalId()
        << " source_mac=" << sourceMac
        << " sender_station=" << sender->stationId);

    if (!m_dccAdapter || !m_position)
    {
        return;
    }

    try
    {
        m_dccAdapter->SynchronizeRuntimeForTransmit();
        m_router->update_position(m_position->position_fix());
    }
    catch (const std::exception& error)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] ERROR position/time synchronization failed: "
            << error.what());
        return;
    }

    vanetza::ByteBuffer bytes(buffer.begin(), buffer.end());

    auto networkPacket =
        std::make_unique<vanetza::UpPacket>(
            vanetza::CohesivePacket(
                std::move(bytes),
                vanetza::OsiLayer::Network));

    uint8_t macBytes[vanetza::MacAddress::length_bytes] = {};
    sender->linkMac.CopyTo(macBytes);

    vanetza::MacAddress vanetzaSender;

    for (std::size_t i = 0;
         i < vanetza::MacAddress::length_bytes;
         ++i)
    {
        vanetzaSender.octets[i] = macBytes[i];
    }

    RxBridgeContext::Scope rxBridgeScope(&context);

    m_router->indicate(
        std::move(networkPacket),
        vanetzaSender,
        vanetza::cBroadcastMacAddress);

    m_dccAdapter->SynchronizeRuntimeScheduler();
}

void
VamVruRuntime::HandleVamIndication(
    const VanetzaBtpAdapter::RxData& rx)
{
    PacketContext* context = RxBridgeContext::Current();

    if (context == nullptr)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_RX] ERROR: RxBridgeContext is null");
        return;
    }

    context->btpDestinationPort = rx.destinationPort;
    context->geonet.upperProtocol = rx.upperProtocol;
    context->geonet.transportType = rx.transportType;

    detail::CopyRawGeoNetPermissions(rx, context->geonet);

    context->geonet.hasItsAid = rx.hasItsAid;

    if (rx.hasItsAid)
    {
        context->geonet.itsAid = rx.itsAid;
    }

    context->geonet.hasSenderMid = rx.hasSourceMid;

    if (rx.hasSourceMid)
    {
        context->geonet.senderMid = rx.sourceMid;
    }

    vanetza_integration::vam::VamMessage message{};

    const bool accepted =
        VamRxPipeline::Process(
            *context,
            rx.payload,
            message,
            ReceivedAtUnixMs(),
            m_replay,
            m_reception);

    V2XWriteLog(
        *context,
        accepted ? V2XLogLevel::INFO : V2XLogLevel::WARN,
        "VAM",
        "VAM_VRU_RX_PIPELINE_RESULT",
        accepted
            ? "delivered"
            : "rejected: " + context->reason);

    NS_LOG_UNCOND(
        "[VAM_VRU_RX] pipeline "
        << (accepted ? "accepted" : "rejected")
        << " receiver=" << m_endpoint.LogicalId()
        << " station="
        << (accepted
                ? message.originatingStation.stationId.value
                : 0)
        << " reason=" << context->reason);
}

} // namespace ns3
