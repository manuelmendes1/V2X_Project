#include "vanetza_integration/cpm/types/cpm_message.h"
#include "vanetza_runtime.h"
#include "vanetza_integration/context/station_registry/station_endpoint_registry.h"

#include "vanetza_integration/spatem/rx/spatem_rx_pipeline.h"
#include "vanetza_integration/cpm/rx/cpm_rx_pipeline.h"
#include "vanetza_integration/cpm/transport/cpm_transport_policy.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/vam/rx/vam_rx_pipeline.h"
#include "vanetza_integration/vam/types/vam_message.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/srem/rx/srem_rx_pipeline.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"
#include "vanetza_integration/ssem/transport/ssem_transport_gateway.h"
#include "vanetza_integration/ssem/correlation/srem_ssem_status_builder.h"
#include "vanetza_integration/ssem/logging/ssem_log_fields.h"
#include "vanetza_integration/ssem/service/ssem_service.h"
#include "vanetza_integration/ssem/rx/ssem_rx_pipeline.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"
#include "vanetza_integration/vam/time/vam_logical_clock.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/core/packet_id_tag/packet_id_tag.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/vehicle_state.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/denm/rx/denm_rx_pipeline.h"
#include "vanetza_integration/rx/rx_pipeline.h"
#include "vanetza_integration/rx/rx_context_builder/rx_context_builder.h"
#include "vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.h"
#include "vanetza_integration/rx/rx_context/geonet_rx_permissions.h"

#include "ns3/inet-socket-address.h"
#include "ns3/log.h"
#include "ns3/mac48-address.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE("VanetzaRuntime");

namespace
{

class SremRuntimeConsumer final : public ISremRequestConsumer
{
public:
    using Responder =
        std::function<bool(const SremMessage&)>;

    explicit SremRuntimeConsumer(Responder responder = {})
        : m_responder(std::move(responder))
    {
    }

    bool OnSrem(const SremMessage& message,
                const SremReceiveMetadata& metadata) override
    {
        NS_LOG_UNCOND(
            "[SREM_RX] delivered"
            << " station=" << message.requestor.stationId
            << " senderNode=" << metadata.senderNodeId
            << " requests="
            << (message.requests ? message.requests->size() : 0));

        if (m_responder)
        {
            return m_responder(message);
        }

        return true;
    }

private:
    Responder m_responder;
};

class SsemRuntimeConsumer final : public ISsemStatusConsumer
{
public:
    bool OnSsem(const SsemMessage& message,
                const SsemReceiveMetadata& metadata) override
    {
        NS_LOG_UNCOND(
            "[SSEM_RX] delivered"
            << " station=" << message.stationId
            << " senderNode=" << metadata.senderNodeId
            << " statuses=" << message.statuses.size()
            << " aid=" << metadata.itsAid
            << " port=" << metadata.btpDestinationPort);
        return true;
    }
};

void
CopyReceivedGeoNetPermissions(
    PacketContext& target,
    const VanetzaGeoNetAdapter::BtpRxData& source)
{
    detail::CopyRawGeoNetPermissions(source, target.geonet);
}

} // namespace


//=============================================================================
// Hex dump helper
//=============================================================================

static std::string
HexDump(const std::vector<uint8_t>& data, std::size_t maxBytes = 48)
{
    std::ostringstream oss;

    oss << std::hex
        << std::setfill('0');

    const std::size_t limit =
        std::min(maxBytes, data.size());

    for (std::size_t i = 0; i < limit; ++i)
    {
        oss << std::setw(2)
            << static_cast<unsigned>(data[i]);

        if (i % 2 == 1)
        {
            oss << ' ';
        }
    }

    if (limit < data.size())
    {
        oss << "...";
    }

    return oss.str();
}


//=============================================================================
// Constructor
//=============================================================================

VanetzaRuntime::VanetzaRuntime(VehicleState& vehicle)
    : m_vehicle(vehicle),
      m_initialized(false)
{
}


//=============================================================================
// Destructor
//=============================================================================

VanetzaRuntime::~VanetzaRuntime()
{
    Shutdown();
}


//=============================================================================
// DENM credential rotation
//=============================================================================

bool
VanetzaRuntime::RotateDenmCredential()
{
    if (!m_initialized || !m_geonet)
    {
        return false;
    }

    auto& security =
        m_vehicle.security;

    if (security.credentialPool.Empty())
    {
        return false;
    }

    const std::size_t currentIndex =
        security.credentialPool.GetActiveCredentialIndex();

    const std::size_t nextIndex =
        currentIndex + 1;

    const VehicleCredential* nextCredential =
        security.credentialPool.GetCredential(nextIndex);

    if (nextCredential == nullptr)
    {
        return false;
    }

    // Credential ownership is bound to the vehicle logical identity.
    // Rotation must never activate material provisioned for another vehicle.
    if (nextCredential->vehicleId !=
        m_vehicle.identity.vehId)
    {
        return false;
    }

    // Select the new active credential in the vehicle security context.
    // This also refreshes the CAM/OpenSSL material associated with it.
    if (!security.SetActiveDenmCredential(nextIndex))
    {
        return false;
    }

    // The GeoNetworking wrapper owns the actual Vanetza DENM signer, but
    // does not own credential-selection policy. Reload only the signer from
    // the credential already selected by the runtime.
    if (!m_geonet->ReloadDenmCredential())
    {
        // Restore the complete previous security state when signer reload
        // or credential validation fails.
        security.SetActiveDenmCredential(currentIndex);
        return false;
    }

    return true;
}


//=============================================================================
// Initialize
//=============================================================================

bool
VanetzaRuntime::Initialize()
{
    if (m_initialized)
    {
        return true;
    }

    m_txEnabled = !SimulationContext::vehicleRxOnly;
    SetSsemResponderEnabled(
        SimulationContext::sremSsemResponderEnabled);

    //=========================================================================
    // Identity preconditions
    //
    // VehicleIdentity is authoritative and must already be initialized
    // by VehicleIdentityInitializer before this function is called.
    //=========================================================================

    if (!m_vehicle.node)
    {
        NS_LOG_UNCOND(
            "[VRT_INIT] ERROR: "
            "VanetzaRuntime requires a valid ns-3 Node");

        return false;
    }

    if (m_vehicle.identity.vehId.empty())
    {
        NS_LOG_UNCOND(
            "[VRT_INIT] ERROR: "
            "VanetzaRuntime requires a valid vehicle ID");

        return false;
    }

    if (m_vehicle.identity.stationId == 0)
    {
        NS_LOG_UNCOND(
            "[VRT_INIT] ERROR: "
            "VanetzaRuntime requires a valid stationId");

        return false;
    }

    if (m_vehicle.identity.nodeId !=
        m_vehicle.node->GetId())
    {
        NS_LOG_UNCOND(
            "[VRT_INIT] ERROR: nodeId mismatch: "
            "identity="
            << m_vehicle.identity.nodeId
            << " node="
            << m_vehicle.node->GetId());

        return false;
    }

    //=========================================================================
    // Initialization logging
    //=========================================================================

    NS_LOG_UNCOND(
        "[VRT_INIT] ===========================================");

    NS_LOG_UNCOND(
        "[VRT_INIT] Initializing VanetzaRuntime");

    NS_LOG_UNCOND(
        "[VRT_INIT] Vehicle    : "
        << m_vehicle.identity.vehId);

    NS_LOG_UNCOND(
        "[VRT_INIT] Node       : "
        << m_vehicle.identity.nodeId);

    NS_LOG_UNCOND(
        "[VRT_INIT] Station ID : "
        << m_vehicle.identity.stationId);

    //=========================================================================
    // Vanetza GeoNetworking boundary
    //=========================================================================
    //
    // All direct Vanetza runtime/protocol objects are owned by
    // VanetzaGeoNetAdapter.
    //
    // VanetzaRuntime remains responsible only for orchestration and for
    // connecting the neutral BTP RX result to PacketContext / RxPipeline.
    //=========================================================================

    m_geonet =
        std::make_unique<VanetzaGeoNetAdapter>(
            m_vehicle);

    if (!m_geonet->Initialize())
    {
        NS_LOG_UNCOND(
            "[VRT_INIT] ERROR: VanetzaGeoNetAdapter initialization failed");

        m_geonet.reset();

        return false;
    }

    NS_LOG_UNCOND(
        "[VRT_INIT] VanetzaGeoNetAdapter initialized");

    //=========================================================================
    // BTP RX boundary
    //=========================================================================
    //
    // The callback is deliberately neutral: no Vanetza type crosses into
    // this runtime layer.
    //=========================================================================

    m_geonet->SetBtpRxHandler(
        2001,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            NS_LOG_UNCOND(
                "[BTP_HANDLER] indicate() translated "
                "to application RxData"
                << " port="
                << rx.destinationPort
                << " payload="
                << rx.payload.size());

            PacketContext* ctx =
                RxBridgeContext::Current();

            if (!ctx)
            {
                NS_LOG_UNCOND(
                    "[BTP_HANDLER] ERROR: "
                    "RxBridgeContext is null");

                return;
            }

            //=================================================================
            // BTP information
            //=================================================================

            ctx->btpDestinationPort = rx.destinationPort;

            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;

            ctx->reason =
                "BTP dst_port=" +
                std::to_string(
                    rx.destinationPort);

            //=================================================================
            // GeoNetworking source position
            //=================================================================

            ctx->geonet.hasSourcePosition =
                rx.hasSourcePosition;

            if (rx.hasSourcePosition)
            {
                ctx->geonet.latitude =
                    rx.latitude;

                ctx->geonet.longitude =
                    rx.longitude;
            }

            //=================================================================
            // GeoNetworking transport
            //=================================================================



            //=================================================================
            // Traffic class
            //=================================================================

            ctx->geonet.hasTrafficClass =
                rx.hasTrafficClass;

            if (rx.hasTrafficClass)
            {
                ctx->geonet.trafficClass =
                    rx.trafficClass;
            }

            //=================================================================
            // ITS-AID
            //=================================================================

            ctx->geonet.hasItsAid =
                rx.hasItsAid;

            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid =
                    rx.itsAid;
            }

            //=================================================================
            // Permissions
            //=================================================================

            CopyReceivedGeoNetPermissions(*ctx, rx);

            //=================================================================
            // Lifetime
            //=================================================================

            ctx->geonet.hasLifetime =
                rx.hasLifetime;

            if (rx.hasLifetime)
            {
                ctx->geonet.lifetimeMs =
                    rx.lifetimeMs;
            }

            //=================================================================
            // GeoNetworking sender MID
            //=================================================================

            ctx->geonet.hasSenderMid =
                rx.hasSourceMid;

            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid =
                    rx.sourceMid;
            }

            //=================================================================
            // Preserve the existing single PacketContext.
            //=================================================================

            RxPipeline::ProcessDirect(
                *ctx,
                rx.payload);
        });

    //=========================================================================
    // DENM BTP RX boundary
    //=========================================================================
    //
    // Stage 8.7.1:
    // prove that BTP port 2002 reaches a dedicated DENM handler without
    // replacing the CAM handler registered on port 2001.
    //
    // DENM decode/replay/reception are intentionally NOT invoked yet.
    //=========================================================================

    m_geonet->SetBtpRxHandler(
    2002,
    [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
    {
        PacketContext* ctx =
            RxBridgeContext::Current();

        if (!ctx)
        {
            NS_LOG_UNCOND(
                "[DENM_RX] ERROR: RxBridgeContext is null");
            return;
        }

        ctx->btpDestinationPort = rx.destinationPort;

        ctx->geonet.upperProtocol = rx.upperProtocol;
        ctx->geonet.transportType = rx.transportType;

        CopyReceivedGeoNetPermissions(*ctx, rx);

        ctx->geonet.hasItsAid =
            rx.hasItsAid;

        if (rx.hasItsAid)
        {
            ctx->geonet.itsAid =
                rx.itsAid;
        }

        ctx->geonet.hasSenderMid =
            rx.hasSourceMid;

        if (rx.hasSourceMid)
        {
            ctx->geonet.senderMid =
                rx.sourceMid;
        }

        V2XWriteLog(
            *ctx,
            V2XLogLevel::INFO,
            "DENM",
            "DENM_RX_DISPATCH",
            "port=" +
                std::to_string(
                    rx.destinationPort) +
            " payload=" +
                std::to_string(
                    rx.payload.size()) +
            " aid=" +
                std::to_string(
                    rx.hasItsAid
                        ? rx.itsAid
                        : 0));

        DenmRxPipeline::Process(
            *ctx,
            rx.payload);
    });

    //=========================================================================

    //=========================================================================
    // CPM BTP RX boundary
    //
    // Etapa 10.9: dispatch dedicado para o perfil CPM R2.
    // A verificação criptográfica permanece uma responsabilidade separada.
    //=========================================================================

    m_geonet->SetBtpRxHandler(
        kCpmBtpPort,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            PacketContext* ctx =
                RxBridgeContext::Current();

            if (!ctx)
            {
                NS_LOG_UNCOND(
                    "[CPM_RX] ERROR: RxBridgeContext is null");
                return;
            }

            ctx->btpDestinationPort = rx.destinationPort;

            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;

            CopyReceivedGeoNetPermissions(*ctx, rx);

            ctx->geonet.hasItsAid =
                rx.hasItsAid;

            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid =
                    rx.itsAid;
            }

            ctx->geonet.hasSenderMid =
                rx.hasSourceMid;

            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid =
                    rx.sourceMid;
            }

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "CPM",
                "CPM_RX_DISPATCH",
                "port=" +
                    std::to_string(rx.destinationPort) +
                " payload=" +
                    std::to_string(rx.payload.size()) +
                " aid=" +
                    std::to_string(
                        rx.hasItsAid ? rx.itsAid : 0) +
                " packet_id=" +
                    std::to_string(ctx->packetId));

            // This is local reception metadata, not the CPM reference time
            // and not the ns-3 simulation timestamp.
            const auto receivedAtUnixMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();

            CpmMessage message{};

            const bool processed =
                CpmRxPipeline::Process(
                    *ctx,
                    rx.payload,
                    message,
                    receivedAtUnixMs,
                    m_vehicle.security.cpmReplay,
                    m_vehicle.cpmReception);

            NS_LOG_UNCOND(
                "[CPM_RX] BTP handler "
                << (processed ? "accepted" : "rejected")
                << " receiver="
                << m_vehicle.identity.vehId
                << " station="
                << (processed ? message.station.stationId : 0)
                << " objects="
                << (processed ? message.perceivedObjects.size() : 0));
        });

    // SPATEM BTP RX boundary
    // =========================================================================
    //
    // Stage 9.8:
    // BTP port 2004 is the SPATEM application boundary.
    // The specialized SPATEM RX pipeline owns decode and delivery.
    //=========================================================================

    m_geonet->SetBtpRxHandler(
        2004,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            PacketContext* ctx =
                RxBridgeContext::Current();

            if (!ctx)
            {
                NS_LOG_UNCOND(
                    "[SPATEM_RX] ERROR: RxBridgeContext is null");
                return;
            }

            ctx->btpDestinationPort = rx.destinationPort;

            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;

            CopyReceivedGeoNetPermissions(*ctx, rx);

            ctx->geonet.hasItsAid =
                rx.hasItsAid;

            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid =
                    rx.itsAid;
            }

            ctx->geonet.hasSenderMid =
                rx.hasSourceMid;

            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid =
                    rx.sourceMid;
            }

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "SPATEM",
                "SPATEM_RX_DISPATCH",
                "port=" +
                    std::to_string(
                        rx.destinationPort) +
                " payload=" +
                    std::to_string(
                        rx.payload.size()) +
                " aid=" +
                    std::to_string(
                        rx.hasItsAid
                            ? rx.itsAid
                            : 0));

            SpatemMessage message{};

            // SPATEM intersection timestamps are generated in the SUMO
            // logical time domain. Resolve RX time in that same domain
            // before evaluating UTC freshness.
            //
            // Keep ctx->timestamp unchanged: it remains the authoritative
            // ns-3 reception timestamp for audit and trace purposes.
            std::uint64_t spatemLogicalSumoTimeUs = 0;
            std::string spatemLogicalClockError;
            ItsTimestamp spatemReceiverTimestamp{};
            std::string spatemItsTimeError;

            bool spatemItsTimeResolved =
                SimulationContext::itsEpoch.has_value();

            if (!spatemItsTimeResolved)
            {
                spatemItsTimeError = "ITS epoch is not configured";
            }

            if (spatemItsTimeResolved &&
                !VamLogicalClock::Instance().ResolveSumoTimeUs(
                    Simulator::Now().GetMicroSeconds(),
                    spatemLogicalSumoTimeUs,
                    spatemLogicalClockError))
            {
                spatemItsTimeResolved = false;
                spatemItsTimeError =
                    "logical SUMO clock unavailable: "
                    + spatemLogicalClockError;
            }

            if (spatemItsTimeResolved &&
                spatemLogicalSumoTimeUs > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max()))
            {
                spatemItsTimeResolved = false;
                spatemItsTimeError =
                    "logical SUMO time exceeds int64 range";
            }

            if (spatemItsTimeResolved &&
                !ItsTimeConverter::Resolve(
                    *SimulationContext::itsEpoch,
                    static_cast<std::int64_t>(spatemLogicalSumoTimeUs),
                    spatemReceiverTimestamp,
                    spatemItsTimeError))
            {
                spatemItsTimeResolved = false;
            }

            if (spatemItsTimeResolved)
            {
                ctx->itsTimestampMs =
                    spatemReceiverTimestamp.millisecondsIts;
            }
            else
            {
                // Fail closed: SPATEM freshness must reject an unavailable
                // logical ITS timestamp.
                ctx->itsTimestampMs = -1;

                NS_LOG_UNCOND(
                    "[SPATEM_RX] logical ITS time unavailable; "
                    "freshness evaluation will fail closed: "
                    << spatemItsTimeError);
            }

            const bool processed =
                SpatemRxPipeline::Process(
                    *ctx,
                    rx.payload,
                    message,
                    m_vehicle.security.spatemReplay);

            NS_LOG_UNCOND(
                "[SPATEM_RX] BTP handler "
                << (processed ? "delivered" : "rejected")
                << " receiver="
                << m_vehicle.identity.vehId
                << " port="
                << rx.destinationPort
                << " payload="
                << rx.payload.size()
                << " aid="
                << (rx.hasItsAid ? rx.itsAid : 0));
        });

    //=========================================================================
    // SREM BTP RX boundary — Etapa 12.1
    //
    // SREM uses the direct SHB profile on BTP destination port 2007.
    //=========================================================================
    m_geonet->SetBtpRxHandler(
        kSremBtpPort,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            PacketContext* ctx = RxBridgeContext::Current();
            if (!ctx)
            {
                NS_LOG_UNCOND(
                    "[SREM_RX] ERROR: RxBridgeContext is null");
                return;
            }

            ctx->btpDestinationPort = rx.destinationPort;
            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;
            CopyReceivedGeoNetPermissions(*ctx, rx);
            ctx->geonet.hasItsAid = rx.hasItsAid;
            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid = rx.itsAid;
            }
            ctx->geonet.hasSenderMid = rx.hasSourceMid;
            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid = rx.sourceMid;
            }

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "SREM",
                "SREM_RX_DISPATCH",
                "port=" + std::to_string(rx.destinationPort) +
                " payload=" + std::to_string(rx.payload.size()) +
                " aid=" + std::to_string(rx.hasItsAid ? rx.itsAid : 0));

            SremMessage message{};
            SremReceiveMetadata metadata{};

            // The responder captures this runtime, so the consumer must be
            // local: a static instance would bind the first runtime in a
            // multi-node scenario.
            SremRuntimeConsumer consumer(
                [this](const SremMessage& request)
                {
                    return RespondWithSsem(request);
                });
            SremRxPipeline::Process(
                *ctx,
                rx.payload,
                message,
                metadata,
                m_vehicle.sremReplay,
                consumer);
        });

    //=========================================================================
    // SSEM BTP RX boundary — Etapa 12.2
    //
    // SSEM uses the direct SHB profile on BTP destination port 2008.
    // Security envelope verification happens before this boundary; the
    // handler decodes the payload and publishes it to the status consumer.
    //=========================================================================
    m_geonet->SetBtpRxHandler(
        kSsemBtpPort,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            PacketContext* ctx = RxBridgeContext::Current();
            if (!ctx)
            {
                NS_LOG_UNCOND("[SSEM_RX] ERROR: RxBridgeContext is null");
                return;
            }

            ctx->btpDestinationPort = rx.destinationPort;
            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;
            CopyReceivedGeoNetPermissions(*ctx, rx);
            ctx->geonet.hasItsAid = rx.hasItsAid;
            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid = rx.itsAid;
            }
            ctx->geonet.hasSenderMid = rx.hasSourceMid;
            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid = rx.sourceMid;
            }

            // Publish the SSEM payload identity before the dispatch log so
            // the structured PacketContext line reports PAYLOAD_TYPE=SSEM
            // and the observed BTP payload size.
            ctx->payload.Clear();
            ctx->payload.type = PayloadType::SSEM;
            ctx->payload.bytes = rx.payload;

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "SSEM",
                "SSEM_RX_DISPATCH",
                "port=" + std::to_string(rx.destinationPort) +
                " payload=" + std::to_string(rx.payload.size()) +
                " aid=" + std::to_string(rx.hasItsAid ? rx.itsAid : 0));

            // Decode and validation are delegated to SsemRxPipeline, which
            // runs VERIFY -> DECODE -> SSP -> semantic -> freshness ->
            // replay -> DELIVER. The pipeline invokes
            // VanetzaSsemCodec::Decode and preserves the ssem_decode_failed
            // fallback when the codec reports an empty error.
            SsemMessage message{};
            SsemReceiveMetadata metadata{};
            SsemRuntimeConsumer consumer;
            SsemRxPipeline::Process(
                *ctx,
                rx.payload,
                message,
                metadata,
                m_ssemReplay,
                consumer);
        });

    //=========================================================================
    // VAM BTP RX boundary — Etapa 11.7
    //
    // Register the dedicated VRU Awareness port without replacing the
    // existing CAM, DENM, CPM or SPATEM handlers. Decode, security policy,
    // replay and LDM delivery belong to their later VAM RX stages.
    //=========================================================================
    m_geonet->SetBtpRxHandler(
        kVamBtpPort,
        [this](const VanetzaGeoNetAdapter::BtpRxData& rx)
        {
            PacketContext* ctx =
                RxBridgeContext::Current();

            if (!ctx)
            {
                NS_LOG_UNCOND(
                    "[VAM_RX] ERROR: RxBridgeContext is null");
                return;
            }

            ctx->btpDestinationPort = rx.destinationPort;

            ctx->geonet.upperProtocol = rx.upperProtocol;
            ctx->geonet.transportType = rx.transportType;

            ctx->geonet.hasSourcePosition =
                rx.hasSourcePosition;
            if (rx.hasSourcePosition)
            {
                ctx->geonet.latitude = rx.latitude;
                ctx->geonet.longitude = rx.longitude;
            }

            ctx->geonet.hasTrafficClass =
                rx.hasTrafficClass;
            if (rx.hasTrafficClass)
            {
                ctx->geonet.trafficClass = rx.trafficClass;
            }

            ctx->geonet.hasItsAid =
                rx.hasItsAid;
            if (rx.hasItsAid)
            {
                ctx->geonet.itsAid = rx.itsAid;
            }

            CopyReceivedGeoNetPermissions(*ctx, rx);

            ctx->geonet.hasLifetime =
                rx.hasLifetime;
            if (rx.hasLifetime)
            {
                ctx->geonet.lifetimeMs = rx.lifetimeMs;
            }

            ctx->geonet.hasSenderMid =
                rx.hasSourceMid;
            if (rx.hasSourceMid)
            {
                ctx->geonet.senderMid = rx.sourceMid;
            }

            V2XWriteLog(
                *ctx,
                V2XLogLevel::INFO,
                "VAM",
                "VAM_RX_DISPATCH",
                "port=" + std::to_string(rx.destinationPort) +
                    " payload=" + std::to_string(rx.payload.size()) +
                    " aid=" +
                    std::to_string(rx.hasItsAid ? rx.itsAid : 0));

            // Run the complete VAM application pipeline. The router has
            // already produced the cryptographic verification result in
            // this PacketContext; the pipeline fails closed without it.
            vanetza_integration::vam::VamMessage message{};

            // VAM freshness uses the logical SUMO clock.
            // Keep ns-3 audit timestamps unchanged.
            std::uint64_t vamLogicalSumoTimeUs = 0;
            std::string vamLogicalClockError;
            ItsTimestamp vamReceiverTimestamp{};
            std::string vamItsTimeError;

            bool vamItsTimeResolved =
                SimulationContext::itsEpoch.has_value();

            if (!vamItsTimeResolved)
            {
                vamItsTimeError = "ITS epoch is not configured";
            }

            if (vamItsTimeResolved &&
                !VamLogicalClock::Instance().ResolveSumoTimeUs(
                    Simulator::Now().GetMicroSeconds(),
                    vamLogicalSumoTimeUs,
                    vamLogicalClockError))
            {
                vamItsTimeResolved = false;
                vamItsTimeError =
                    "logical SUMO clock unavailable: "
                    + vamLogicalClockError;
            }

            if (vamItsTimeResolved &&
                vamLogicalSumoTimeUs > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max()))
            {
                vamItsTimeResolved = false;
                vamItsTimeError = "logical SUMO time exceeds int64 range";
            }

            if (vamItsTimeResolved &&
                !ItsTimeConverter::Resolve(
                    *SimulationContext::itsEpoch,
                    static_cast<std::int64_t>(vamLogicalSumoTimeUs),
                    vamReceiverTimestamp,
                    vamItsTimeError))
            {
                vamItsTimeResolved = false;
            }

            if (vamItsTimeResolved)
            {
                ctx->itsTimestampMs =
                    vamReceiverTimestamp.millisecondsIts;
            }
            else
            {
                // Fail closed: the VAM pipeline rejects unavailable ITS time.
                ctx->itsTimestampMs = -1;
                NS_LOG_UNCOND(
                    "[VAM_RX] logical ITS time unavailable; "
                    "freshness evaluation will fail closed: "
                    << vamItsTimeError);
            }

            const auto receivedAtUnixMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count();

            const bool accepted =
                VamRxPipeline::Process(
                    *ctx,
                    rx.payload,
                    message,
                    receivedAtUnixMs,
                    m_vehicle.vamReplay,
                    m_vehicle.vamReception);

            V2XWriteLog(
                *ctx,
                accepted ? V2XLogLevel::INFO : V2XLogLevel::WARN,
                "VAM",
                "VAM_RX_PIPELINE_RESULT",
                accepted
                    ? "delivered"
                    : "rejected: " + ctx->reason);

            NS_LOG_UNCOND(
                "[VAM_RX] pipeline "
                << (accepted ? "accepted" : "rejected")
                << " receiver=" << m_vehicle.identity.vehId
                << " port=" << rx.destinationPort
                << " payload=" << rx.payload.size()
                << " station="
                << (accepted
                        ? message.originatingStation.stationId.value
                        : 0)
                << " reason=" << ctx->reason);
        });

    //=========================================================================
    // Final initialization state
    //=========================================================================

    NS_LOG_UNCOND(
        "[VRT_INIT] GeoNet adapter : "
        << (m_geonet ? "OK" : "NULL"));

    NS_LOG_UNCOND(
        "[VRT_INIT] Identity authority: "
        "VehicleIdentity");

    NS_LOG_UNCOND(
        "[VRT_INIT] GN_ADDR authority: "
        "VanetzaRuntime");

    NS_LOG_UNCOND(
        "[VRT_INIT] VehicleRegistry role: "
        "reverse indexes only");

    NS_LOG_UNCOND(
        "[VRT_INIT] VanetzaRuntime initialization completed");

    NS_LOG_UNCOND(
        "[VRT_INIT] ===========================================");

    m_initialized = true;

    return true;
}


//=============================================================================
// Shutdown
//=============================================================================

void
VanetzaRuntime::Shutdown()
{
    if (!m_initialized)
    {
        return;
    }

    m_geonet.reset();

    m_initialized = false;
}


//=============================================================================
// Accessors
//=============================================================================

bool
VanetzaRuntime::IsInitialized() const
{
    return m_initialized;
}


VehicleState&
VanetzaRuntime::Vehicle()
{
    return m_vehicle;
}


bool
VanetzaRuntime::PrepareTx()
{
    if (!m_txEnabled)
    {
        NS_LOG_UNCOND("[VRT_TX] rejected: vehicle RX-only mode");
        return false;
    }

    if (!m_initialized || !m_geonet)
    {
        NS_LOG_UNCOND(
            "[VRT_TX] ERROR: GeoNetworking adapter not initialized");

        return false;
    }

    return m_geonet->SynchronizeTimeAndPosition();
}


//=============================================================================
// BTP TX
//=============================================================================

bool
VanetzaRuntime::SendBtpB(
    PacketContext& context,
    const BtpTxRequest& request,
    const std::vector<uint8_t>& payload)
{
    if (!m_txEnabled)
    {
        NS_LOG_UNCOND("[VRT_TX] rejected: vehicle RX-only mode");
        return false;
    }

    if (!m_initialized || !m_geonet)
    {
        NS_LOG_UNCOND(
            "[VRT_TX] ERROR: GeoNetworking adapter not initialized");

        return false;
    }

    return m_geonet->SendBtpB(
        context,
        request,
        payload);
}

bool
VanetzaRuntime::SendBtpB(
    PacketContext& context,
    uint16_t destinationPort,
    const std::vector<uint8_t>& payload)
{
    if (!m_txEnabled)
    {
        NS_LOG_UNCOND("[VRT_TX] rejected: vehicle RX-only mode");
        return false;
    }

    if (!m_initialized || !m_geonet)
    {
        NS_LOG_UNCOND(
            "[VRT_TX] ERROR: GeoNetworking adapter not initialized");

        return false;
    }

    return m_geonet->SendBtpB(
        context,
        destinationPort,
        payload);
}


//=============================================================================
// SSEM responder (SREM -> SSEM)
//=============================================================================

void
VanetzaRuntime::SetSsemResponderEnabled(bool enabled)
{
    m_ssemResponderEnabled = enabled;
}

bool
VanetzaRuntime::SsemResponderEnabled() const
{
    return m_ssemResponderEnabled;
}

bool
VanetzaRuntime::RespondWithSsem(const SremMessage& request)
{
    if (!m_ssemResponderEnabled)
    {
        return true;
    }

    if (!m_initialized || !m_geonet || !m_txEnabled)
    {
        NS_LOG_UNCOND(
            "[SSEM_RESPONSE] rejected: runtime unavailable or RX-only");
        return false;
    }

    if (m_vehicle.identity.stationId == 0)
    {
        NS_LOG_UNCOND("[SSEM_RESPONSE] rejected: responder station id zero");
        return false;
    }

    const std::uint16_t statusSequence = m_ssemStatusSequence++;

    SsemMessage answer;
    std::string error;
    if (!SremSsemStatusBuilder::BuildGranted(
            request,
            m_vehicle.identity.stationId,
            statusSequence,
            answer,
            error))
    {
        NS_LOG_UNCOND(
            "[SSEM_RESPONSE] build_failed reason=" << error);
        return false;
    }

    auto context = std::make_shared<PacketContext>();
    context->senderStationId = m_vehicle.identity.stationId;
    context->senderVehId = m_vehicle.identity.vehId;
    context->senderNodeId = m_vehicle.identity.nodeId;
    context->receiverStationId = request.requestor.stationId;

    SsemTransportGateway gateway(
        [this](PacketContext& ctx,
               const BtpTxRequest& txRequest,
               const std::vector<uint8_t>& payload)
        {
            return SendBtpB(ctx, txRequest, payload);
        });

    const bool sent = SsemService::Send(
        context,
        answer,
        gateway,
        "ssem_response_to_srem");

    const std::string responseFields =
        "status_sequence=" + std::to_string(statusSequence) +
        " requester=" +
        std::to_string(request.requestor.stationId) +
        " " + SsemMessageLogFields(answer);

    V2XWriteLog(
        *context,
        sent ? V2XLogLevel::INFO : V2XLogLevel::WARN,
        "SSEM",
        sent ? "SSEM_RESPONSE_SENT" : "SSEM_RESPONSE_FAILED",
        responseFields);

    NS_LOG_UNCOND(
        "[SSEM_RESPONSE] "
        << (sent ? "SENT" : "FAILED")
        << " station=" << m_vehicle.identity.stationId
        << " requester=" << request.requestor.stationId
        << " status_sequence=" << statusSequence
        << " statuses=" << answer.statuses.size()
        << " " << responseFields);

    return sent;
}


//=============================================================================
// Receive path
//=============================================================================

void
VanetzaRuntime::ReceivePacket(
    Ptr<Packet> packet,
    const Address& from)
{
    //-------------------------------------------------------------------------
    // Runtime validation
    //-------------------------------------------------------------------------

    if (!m_initialized || !m_geonet)
    {
        NS_LOG_UNCOND(
            "[VRT_RX] Dropped: runtime not initialized");

        return;
    }

    if (!packet || packet->GetSize() == 0)
    {
        NS_LOG_UNCOND(
            "[VRT_RX] Dropped: null or empty packet");

        return;
    }

    //-------------------------------------------------------------------------
    // Resolve the sender from the bearer source address.
    //
    // Native GeoNetworking carries the PDU directly in an 802.11p frame, so
    // PacketSocket supplies the sender MAC. The IPv4 lookup remains for the
    // legacy UDP bearer used by older focused tests.
    //-------------------------------------------------------------------------

    const StationEndpointIdentity* sender = nullptr;
    Ipv4Address sourceIp = Ipv4Address::GetAny();
    Mac48Address sourceMac("00:00:00:00:00:00");
    bool hasSourceIp = false;
    bool hasSourceMac = false;

    if (InetSocketAddress::IsMatchingType(from))
    {
        const InetSocketAddress source =
            InetSocketAddress::ConvertFrom(from);

        sourceIp = source.GetIpv4();
        hasSourceIp = true;
        sender =
            StationEndpointRegistry::Instance().GetByIpv4(sourceIp);
    }
    else if (PacketSocketAddress::IsMatchingType(from))
    {
        const PacketSocketAddress source =
            PacketSocketAddress::ConvertFrom(from);

        const Address physical = source.GetPhysicalAddress();

        NS_ABORT_MSG_IF(
            !Mac48Address::IsMatchingType(physical),
            "[VRT_RX] PacketSocket source is not a Mac48Address");

        sourceMac = Mac48Address::ConvertFrom(physical);
        hasSourceMac = true;
        sender =
            StationEndpointRegistry::Instance().GetByMac(sourceMac);
    }
    else
    {
        NS_ABORT_MSG(
            "[VRT_RX] Unsupported source address type: " << from);
    }

    if (sender == nullptr)
    {
        NS_LOG_UNCOND(
            "[VRT_RX] SENDER_NOT_FOUND "
            "source_ip="
            << (hasSourceIp ? sourceIp : Ipv4Address::GetAny())
            << " source_mac="
            << (hasSourceMac
                    ? sourceMac
                    : Mac48Address("00:00:00:00:00:00")));

        return;
    }

    NS_ABORT_MSG_IF(
        !sender->linkMacInitialized,
        "[VRT_RX] Sender Link MAC not initialized: "
            << sender->logicalId);

    //-------------------------------------------------------------------------
    // Receive information
    //-------------------------------------------------------------------------

    const uint32_t size =
        packet->GetSize();

    NS_LOG_UNCOND(
        "[VRT_RX] ReceivePacket called, size="
        << size
        << " receiver_veh="
        << m_vehicle.identity.vehId
        << " receiver_node="
        << m_vehicle.identity.nodeId
        << " source_ip="
        << (hasSourceIp ? sourceIp : Ipv4Address::GetAny())
        << " source_mac="
        << (hasSourceMac
                ? sourceMac
                : Mac48Address("00:00:00:00:00:00"))
        << " sender_role="
        << StationEndpointKindName(sender->kind)
        << " sender_id="
        << sender->logicalId
        << " sender_veh="
        << sender->vehicleId
        << " sender_node="
        << sender->nodeId
        << " sender_station="
        << sender->stationId
        << " sender_link_mac="
        << sender->linkMac);

    //-------------------------------------------------------------------------
    // Extract complete received frame
    //-------------------------------------------------------------------------

    std::vector<uint8_t> buffer(size);

    packet->CopyData(
        buffer.data(),
        buffer.size());

    NS_LOG_UNCOND(
        "[VRT_RX] First bytes: "
        << HexDump(buffer, 48));

    const std::string rxClassification = m_geonet ? m_geonet->ClassifyRxGeoNetworking(buffer) : "GEONET_ADAPTER_UNAVAILABLE";

    NS_LOG_UNCOND("[VRT_RX] GN classification=" << rxClassification << " size=" << buffer.size());

    if (rxClassification == "BEACON") {
        NS_LOG_UNCOND("[VRT_RX] GN auxiliary BEACON detected; " "no BTP/CAM payload expected");
        return;
    }

    if (!buffer.empty() &&
        (buffer[0] & 0xF0) != 0x10)
    {
        NS_LOG_UNCOND(
            "[VRT_RX] WARNING: First nibble is 0x"
            << std::hex
            << static_cast<int>(buffer[0] >> 4)
            << ", expected 0x1 for GeoNet version 1");
    }

    //-------------------------------------------------------------------------
    // Build the SINGLE RX PacketContext.
    //
    // This context is created at the receive boundary and is preserved
    // through Router -> GeoNetworking -> BTP adapter -> RxPipeline.
    //-------------------------------------------------------------------------

    PacketContext ctx =
        RxContextBuilder::Build(
            0,
            m_vehicle);

        if (ctx.itsTimestampMs < 0)
        {
            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "RX",
                "ITS_TIME_UNAVAILABLE",
                ctx.reason);
            return;
        }

    //-------------------------------------------------------------------------
    // Establish sender identity already known at RX boundary.
    //-------------------------------------------------------------------------

    ctx.senderVehId =
        sender->vehicleId;

    ctx.senderNodeId =
        sender->nodeId;

    ctx.senderStationId =
        sender->stationId;

    //-------------------------------------------------------------------------
    // Sender Link MAC.
    //
    // This is the ns-3 Link MAC and is independent from GN_ADDR.MID.
    //-------------------------------------------------------------------------

    ctx.geonet.senderLinkMac =
        sender->linkMac;

    ctx.geonet.hasSenderLinkMac =
        sender->linkMacInitialized;

    ctx.receiverVehId =
        m_vehicle.identity.vehId;

    ctx.receiverNodeId =
        m_vehicle.identity.nodeId;

    ctx.receiverStationId =
        m_vehicle.identity.stationId;

    //-------------------------------------------------------------------------
    // Recover the simulation-only packet ID from PacketIdTag.
    //
    // Packets without a valid tag receive a local fallback ID.
    // vehiclePacketId and sequenceId remain unset on RX because they are
    // internal TX metadata and are not reconstructed from the ASN.1 payload.
    //-------------------------------------------------------------------------


    PacketIdTag rxTag;

    const bool hasPacketIdTag =
        packet->PeekPacketTag(rxTag);

    const auto taggedPacketId =
        hasPacketIdTag ? rxTag.GetPacketId() : 0;

    auto& packetIds =
        PacketIdManager::Instance();

    if (taggedPacketId != 0)
    {
        ctx.packetId = taggedPacketId;

        NS_LOG_UNCOND(
            "[RX_PACKET_ID_TAG] packet_id="
            << ctx.packetId);
    }
    else
    {
        // Fallback: this ID identifies the local RX context only.
        ctx.packetId = packetIds.NextPacketId();

        NS_LOG_UNCOND(
            "[RX_PACKET_ID_TAG_MISSING] reason="
            << (hasPacketIdTag ? "zero_id" : "not_present")
            << " fallback_packet_id="
            << ctx.packetId);
    }

    ctx.vehiclePacketId = 0;
    ctx.sequenceId = 0;

    //-------------------------------------------------------------------------
    // 1/9 RAW_RX
    //-------------------------------------------------------------------------

    ctx.AdvancePipeline(
        PipelineStage::RAW_RX);

    ctx.payload.type =
        PayloadType::RAW;

    ctx.payload.bytes =
        buffer;

    ctx.payload.signatureSize =
        0;

    ctx.reason =
        "RX_FRAME_RECEIVED";

    V2XWriteLog(
        ctx,
        V2XLogLevel::TRACE,
        "RX",
        "RAW_RX",
        "size=" +
            std::to_string(buffer.size()));

    //-------------------------------------------------------------------------
    // 2/9 ACCESS_RX
    //-------------------------------------------------------------------------

    ctx.AdvancePipeline(
        PipelineStage::ACCESS_RX);

    ctx.reason =
        "ACCESS_FRAME_RECEIVED";

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "ACCESS",
        "ACCESS_RX_BEGIN",
        "received_frame_bytes=" +
            std::to_string(buffer.size()));

    ctx.MarkSuccess();

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "ACCESS",
        "ACCESS_RX_OK",
        "bytes=" +
            std::to_string(buffer.size()));

    //-------------------------------------------------------------------------
    // GeoNetworking / Vanetza boundary.
    //
    // PacketContext has already passed through RAW_RX and ACCESS_RX.
    // The adapter owns the Vanetza Router and preserves the existing
    // synchronous Router -> BTP -> RxPipeline path.
    //-------------------------------------------------------------------------

    if (!m_geonet)
    {
        NS_LOG_UNCOND(
            "[VRT_RX] ERROR: GeoNetworking adapter not initialized");

        return;
    }

    if (!m_geonet->Receive(
            ctx,
            buffer,
            sender->linkMac))
    {
        NS_LOG_UNCOND(
            "[VRT_RX] GeoNetworking adapter rejected packet");
    }
}


bool
VanetzaRuntime::TryReceiveCpm(CpmMessage& message)
{
    return m_vehicle.cpmReception.TryPop(message);
}

bool
VanetzaRuntime::TryReceiveVam(
    vanetza_integration::vam::VamMessage& message)
{
    return m_vehicle.vamReception.TryPop(message);
}

} // namespace ns3
