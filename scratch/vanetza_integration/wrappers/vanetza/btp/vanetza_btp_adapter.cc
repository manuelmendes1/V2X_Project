#include <vanetza/geonet/packet.hpp>
#include <vanetza/geonet/transport_interface.hpp>
#include <vanetza/geonet/data_indication.hpp>
#include "vanetza_btp_adapter.h"

#include "vanetza_integration/core/v2x_log.h"

#include <vanetza/btp/data_request.hpp>
#include <vanetza/btp/data_interface.hpp>
#include <vanetza/btp/header.hpp>
#include <vanetza/btp/header_conversion.hpp>
#include <vanetza/btp/port_dispatcher.hpp>

#include <vanetza/net/chunk_packet.hpp>
#include <vanetza/net/cohesive_packet.hpp>
#include <vanetza/net/osi_layer.hpp>

#include <vanetza/common/byte_buffer.hpp>
#include <vanetza/common/its_aid.hpp>

#include <vanetza/geonet/data_confirm.hpp>
#include <vanetza/geonet/areas.hpp>
#include <vanetza/geonet/data_request.hpp>
#include <vanetza/geonet/interface.hpp>
#include <vanetza/geonet/lifetime.hpp>
#include <vanetza/units/time.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/geonet/traffic_class.hpp>

#include <boost/variant/get.hpp>

#include "ns3/log.h"

#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ns3 {

namespace {

const char* ResultCodeToString(
    vanetza::geonet::DataConfirm::ResultCode rc)
{
    using RC = vanetza::geonet::DataConfirm::ResultCode;

    switch (rc)
    {
        case RC::Accepted:
            return "Accepted";

        case RC::Rejected_Max_SDU_Size:
            return "Rejected_Max_SDU_Size";

        case RC::Rejected_Max_Lifetime:
            return "Rejected_Max_Lifetime";

        case RC::Rejected_Min_Repetition_Interval:
            return "Rejected_Min_Repetition_Interval";

        case RC::Rejected_Unsupported_Traffic_Class:
            return "Rejected_Unsupported_Traffic_Class";

        case RC::Rejected_Max_Geo_Area_Size:
            return "Rejected_Max_Geo_Area_Size";

        case RC::Rejected_Unspecified:
            return "Rejected_Unspecified";
    }

    return "UNKNOWN";
}

} // anonymous namespace


//=============================================================================
// Internal BTP RX indication handler
//
// This class is intentionally private to VanetzaBtpAdapter.
//
// It is the Vanetza-facing part of the BTP RX boundary.
// No Vanetza BTP type is exposed to the application.
//=============================================================================

class VanetzaBtpAdapter::RxIndicationHandler
    : public vanetza::btp::IndicationInterface
{
public:

    explicit RxIndicationHandler(VanetzaBtpAdapter& owner)
        : m_owner(owner)
    {
    }

    void indicate(
        const vanetza::btp::DataIndication& ind,
        std::unique_ptr<vanetza::UpPacket> packet) override
    {
        const uint16_t destinationPort =
            ind.destination_port.get();

        NS_LOG_UNCOND(
            "[BTP_HANDLER] indicate() called port="
            << destinationPort);

        const auto handlerIt =
            m_owner.m_handlers.find(destinationPort);

        if (handlerIt == m_owner.m_handlers.end())
        {
            NS_LOG_UNCOND(
                "[BTP_HANDLER] ERROR: RX handler not installed "
                "for port="
                << destinationPort);
            return;
        }

        RxHandler handler =
            handlerIt->second;

        if (!packet)
        {
            NS_LOG_UNCOND(
                "[BTP_HANDLER] ERROR: UpPacket is null");
            return;
        }

        //----------------------------------------------------------------------
        // Create application-neutral RX result.
        //----------------------------------------------------------------------
        VanetzaBtpAdapter::RxData data;

        data.destinationPort =
            ind.destination_port.get();

        data.upperProtocol =
            m_owner.m_currentGeoNetUpperProtocol;
        data.transportType =
            m_owner.m_currentGeoNetTransportType;

        //----------------------------------------------------------------------
        // Extract application payload from Vanetza UpPacket.
        //----------------------------------------------------------------------
        vanetza::ByteBuffer payload;

        if (auto* chunk =
                boost::get<vanetza::ChunkPacket>(&*packet))
        {
            chunk->layer(
                vanetza::OsiLayer::Application).convert(payload);
        }
        else if (auto* cohesive =
                     boost::get<vanetza::CohesivePacket>(&*packet))
        {
            auto net =
                (*cohesive)[vanetza::OsiLayer::Network];

            auto tr =
                (*cohesive)[vanetza::OsiLayer::Transport];

            auto ses =
                (*cohesive)[vanetza::OsiLayer::Session];

            auto pre =
                (*cohesive)[vanetza::OsiLayer::Presentation];

            auto app =
                (*cohesive)[vanetza::OsiLayer::Application];

            NS_LOG_UNCOND(
                "[BTP_HANDLER] Network bytes    = "
                << std::distance(net.begin(), net.end()));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] size(Network)="
                << cohesive->size(vanetza::OsiLayer::Network));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] Transport bytes  = "
                << std::distance(tr.begin(), tr.end()));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] size(Transport)="
                << cohesive->size(vanetza::OsiLayer::Transport));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] Session bytes    = "
                << std::distance(ses.begin(), ses.end()));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] size(Session)="
                << cohesive->size(vanetza::OsiLayer::Session));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] Presentation bytes = "
                << std::distance(pre.begin(), pre.end()));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] size(Presentation)="
                << cohesive->size(vanetza::OsiLayer::Presentation));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] Application bytes = "
                << std::distance(app.begin(), app.end()));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] size(Application)="
                << cohesive->size(vanetza::OsiLayer::Application));

            NS_LOG_UNCOND(
                "[BTP_HANDLER] total="
                << cohesive->size());

            //------------------------------------------------------------------
            // Preserve the existing application payload extraction behavior.
            //
            // In the current Vanetza RX path, after BTP processing the CAM
            // payload is carried in the Session layer.
            //------------------------------------------------------------------
            payload.assign(
                ses.begin(),
                ses.end());
        }
        else
        {
            NS_LOG_UNCOND(
                "[BTP_HANDLER] ERROR: Unknown packet type in UpPacket");
            return;
        }

        //----------------------------------------------------------------------
        // Validate extracted payload.
        //----------------------------------------------------------------------
        if (payload.empty())
        {
            NS_LOG_UNCOND(
                "[BTP_HANDLER] WARNING: Extracted payload is empty");
            return;
        }

        data.payload.assign(
            payload.begin(),
            payload.end());

        NS_LOG_UNCOND(
            "[BTP_HANDLER] Payload extracted, size="
            << data.payload.size());

        //----------------------------------------------------------------------
        // GeoNetworking source position.
        //----------------------------------------------------------------------
        data.hasSourcePosition = true;

        data.latitude =
            ind.source_position.latitude.value() * 1e-7;

        data.longitude =
            ind.source_position.longitude.value() * 1e-7;

        //----------------------------------------------------------------------
        // GeoNetworking transport information.
        //----------------------------------------------------------------------
        data.hasTrafficClass = true;

        data.trafficClass =
            ind.traffic_class.raw();

        //----------------------------------------------------------------------
        // ITS-AID.
        //----------------------------------------------------------------------
        data.hasItsAid = false;

        if (ind.its_aid)
        {
            data.hasItsAid = true;
            data.itsAid = ind.its_aid.value();
        }

        //----------------------------------------------------------------------
        // Permissions.
        //----------------------------------------------------------------------
        data.hasPermissions = false;
        data.permissionsSize = 0;
        data.receivedPermissions.clear();

        if (ind.permissions)
        {
            data.hasPermissions = true;
            data.permissionsSize =
                ind.permissions->size();
            data.receivedPermissions.assign(
                ind.permissions->begin(),
                ind.permissions->end());
        }

        //----------------------------------------------------------------------
        // Remaining lifetime.
        //----------------------------------------------------------------------
        data.hasLifetime = false;

        if (ind.remaining_packet_lifetime)
        {
            data.hasLifetime = true;

            auto duration =
                ind.remaining_packet_lifetime->decode();

            data.lifetimeMs =
                duration.value() * 1000.0;
        }

        //----------------------------------------------------------------------
        // GeoNetworking sender MID.
        //
        // Vanetza representation stays inside this boundary.
        // The application receives only std::array<uint8_t, 6>.
        //----------------------------------------------------------------------
        const auto& sourceMid =
            ind.source_position.gn_addr.mid();

        for (std::size_t i = 0; i < 6; ++i)
        {
            data.sourceMid[i] =
                sourceMid.octets[i];
        }

        data.hasSourceMid = true;

        //----------------------------------------------------------------------
        // Deliver neutral RX data to the application/runtime.
        //----------------------------------------------------------------------
        handler(data);
    }

private:

    VanetzaBtpAdapter& m_owner;
};


namespace
{

const char*
GeoNetUpperProtocolName(vanetza::geonet::UpperProtocol protocol)
{
    switch (protocol)
    {
        case vanetza::geonet::UpperProtocol::Unknown:
            return "UNKNOWN";
        case vanetza::geonet::UpperProtocol::BTP_A:
            return "BTP_A";
        case vanetza::geonet::UpperProtocol::BTP_B:
            return "BTP_B";
        case vanetza::geonet::UpperProtocol::IPv6:
            return "IPv6";
    }

    return "UNKNOWN";
}

const char*
GeoNetTransportTypeName(vanetza::geonet::TransportType transport)
{
    switch (transport)
    {
        case vanetza::geonet::TransportType::GUC:
            return "GUC";
        case vanetza::geonet::TransportType::GAC:
            return "GAC";
        case vanetza::geonet::TransportType::GBC:
            return "GBC";
        case vanetza::geonet::TransportType::TSB:
            return "TSB";
        case vanetza::geonet::TransportType::SHB:
            return "SHB";
    }

    return "UNKNOWN";
}

} // namespace

class VanetzaBtpAdapter::GeoNetTransportBridge final
    : public vanetza::geonet::TransportInterface
{
public:
    GeoNetTransportBridge(
        VanetzaBtpAdapter& owner,
        vanetza::btp::PortDispatcher& dispatcher)
        : m_owner(owner),
          m_dispatcher(dispatcher)
    {
    }

    void indicate(
        const vanetza::geonet::DataIndication& indication,
        std::unique_ptr<vanetza::UpPacket> packet) override
    {
        // The BTP dispatcher invokes its application handler synchronously.
        // Restore previous values even if dispatch throws or is nested.
        struct RestoreMetadata
        {
            std::string& upperProtocol;
            std::string& transportType;
            std::string previousUpperProtocol;
            std::string previousTransportType;

            ~RestoreMetadata()
            {
                upperProtocol = std::move(previousUpperProtocol);
                transportType = std::move(previousTransportType);
            }
        } restore{
            m_owner.m_currentGeoNetUpperProtocol,
            m_owner.m_currentGeoNetTransportType,
            m_owner.m_currentGeoNetUpperProtocol,
            m_owner.m_currentGeoNetTransportType
        };

        m_owner.m_currentGeoNetUpperProtocol =
            GeoNetUpperProtocolName(indication.upper_protocol);
        m_owner.m_currentGeoNetTransportType =
            GeoNetTransportTypeName(indication.transport_type);

        m_dispatcher.indicate(indication, std::move(packet));
    }

private:
    VanetzaBtpAdapter& m_owner;
    vanetza::btp::PortDispatcher& m_dispatcher;
};

//=============================================================================
// Constructor
//
// The BTP PortDispatcher belongs entirely to this wrapper.
//=============================================================================

VanetzaBtpAdapter::VanetzaBtpAdapter(
    vanetza::geonet::Router& router,
    const vanetza::geonet::MIB& mib)
    : m_router(router),
      m_mib(mib),
      m_dispatcher(
          std::make_unique<vanetza::btp::PortDispatcher>()),
      m_rxHandler(
          std::make_unique<RxIndicationHandler>(*this)),
      m_geonetTransportBridge(
          std::make_unique<GeoNetTransportBridge>(*this, *m_dispatcher))
{
    //-------------------------------------------------------------------------
    // Undispatched BTP diagnostics.
    //-------------------------------------------------------------------------
    m_dispatcher->hook_undispatched =
        [](const vanetza::geonet::DataIndication&,
           const vanetza::btp::DataIndication* btp)
    {
        if (btp)
        {
            NS_LOG_UNCOND(
                "[BTP_UNDISPATCHED] No handler for port="
                << btp->destination_port
                << " src_port="
                << (btp->source_port
                        ? std::to_string(
                              btp->source_port->get())
                        : "null"));
        }
        else
        {
            NS_LOG_UNCOND(
                "[BTP_UNDISPATCHED] "
                "BTP header parsing FAILED "
                "(parse_btp_header returned none)");
        }
    };

    NS_LOG_UNCOND(
        "[BTP_RX] hook_undispatched installed");

    //-------------------------------------------------------------------------
    // Install this adapter as the BTP-B transport handler of GeoNetworking.
    //-------------------------------------------------------------------------
    m_router.set_transport_handler(
        vanetza::geonet::UpperProtocol::BTP_B,
        m_geonetTransportBridge.get());

    NS_LOG_UNCOND(
        "[BTP_RX] Router transport handler = BTP_B");
}


//=============================================================================
// Destructor
//=============================================================================

VanetzaBtpAdapter::~VanetzaBtpAdapter() = default;


//=============================================================================
// Install application RX handler for one destination port.
//=============================================================================

void
VanetzaBtpAdapter::SetRxHandler(
    uint16_t destinationPort,
    RxHandler handler)
{
    if (!handler)
    {
        NS_LOG_UNCOND(
            "[BTP_RX] ERROR: null RX handler for port="
            << destinationPort);
        return;
    }

    m_handlers[destinationPort] =
        std::move(handler);

    m_dispatcher->set_non_interactive_handler(
        vanetza::btp::port_type(destinationPort),
        m_rxHandler.get());

    NS_LOG_UNCOND(
        "[BTP_RX] Non-interactive handler installed port="
        << destinationPort);
}


//=============================================================================
// BTP TX
//=============================================================================

bool
VanetzaBtpAdapter::SendBtpB(
    PacketContext& context,
    const BtpTxRequest& txRequest,
    const std::vector<uint8_t>& payload)
{
    context.AdvancePipeline(PipelineStage::BTP_TX);

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "BTP",
        "BTP_TX_BEGIN",
        "port=" + std::to_string(txRequest.destinationPort) +
        " payload=" + std::to_string(payload.size()));

    //----------------------------------------------------------------------
    // Validate neutral request at the boundary.
    //----------------------------------------------------------------------

    if (txRequest.destinationPort == 0 ||
        txRequest.itsAid == 0)
    {
        context.MarkFailure();
        context.reason = "invalid_btp_tx_request";

        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "BTP",
            "BTP_TX_FAIL",
            "invalid destination port or ITS-AID");

        return false;
    }

    if (txRequest.communicationProfile !=
        BtpCommunicationProfile::ITS_G5)
    {
        context.MarkFailure();
        context.reason = "unsupported_communication_profile";

        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "BTP",
            "BTP_TX_FAIL",
            "unsupported communication profile");

        return false;
    }

    if (txRequest.transport == BtpTransportType::SHB)
    {
        if (txRequest.destinationArea.has_value())
        {
            context.MarkFailure();
            context.reason = "SHB_with_destination_area";

            V2XWriteLog(
                context,
                V2XLogLevel::ERROR,
                "BTP",
                "BTP_TX_FAIL",
                "SHB request must not contain destination area");

            return false;
        }
    }
    else if (txRequest.transport == BtpTransportType::GBC)
    {
        if (!txRequest.destinationArea.has_value())
        {
            context.MarkFailure();
            context.reason = "GBC_without_destination_area";

            V2XWriteLog(
                context,
                V2XLogLevel::ERROR,
                "BTP",
                "BTP_TX_FAIL",
                "GBC request requires destination area");

            return false;
        }

        const auto& area =
            *txRequest.destinationArea;

        if (!std::isfinite(area.latitudeDeg) ||
            !std::isfinite(area.longitudeDeg) ||
            !std::isfinite(area.radiusMeters) ||
            area.latitudeDeg < -90.0 ||
            area.latitudeDeg > 90.0 ||
            area.longitudeDeg < -180.0 ||
            area.longitudeDeg > 180.0 ||
            area.radiusMeters <= 0.0)
        {
            context.MarkFailure();
            context.reason = "invalid_gbc_area";

            V2XWriteLog(
                context,
                V2XLogLevel::ERROR,
                "BTP",
                "BTP_TX_FAIL",
                "invalid GBC destination area");

            return false;
        }
    }

    //----------------------------------------------------------------------
    // BTP-B request
    //----------------------------------------------------------------------

    vanetza::btp::DataRequestB request;

    request.destination_port =
        vanetza::uint16be_t(
            txRequest.destinationPort);

    request.destination_port_info =
        vanetza::uint16be_t(
            txRequest.destinationPortInfo);

    request.gn.communication_profile =
        vanetza::geonet::CommunicationProfile::ITS_G5;

    request.gn.its_aid =
        txRequest.itsAid;

    request.gn.traffic_class =
        vanetza::geonet::TrafficClass(
            txRequest.trafficClass);

    // Apply optional GeoNetworking packet lifetime override.
    // Vanetza encodes lifetime in its standardized GN representation.
    if (txRequest.maximumLifetimeMs.has_value())
    {
        const auto maxLifetime =
            m_mib.itsGnMaxPacketLifetime.decode();

        auto requestedLifetime =
            vanetza::units::Duration::from_value(
                static_cast<double>(
                    *txRequest.maximumLifetimeMs) / 1000.0);

        // Do not request a lifetime above the local GeoNetworking MIB.
        if (requestedLifetime > maxLifetime)
        {
            requestedLifetime = maxLifetime;
        }

        vanetza::geonet::Lifetime encodedLifetime;
        encodedLifetime.encode(requestedLifetime);
        request.gn.maximum_lifetime = encodedLifetime;
    }

    // Leave Vanetza's configured MIB default untouched when no
    // explicit hop-limit override was supplied.
    if (txRequest.maximumHopLimit.has_value())
    {
        request.gn.maximum_hop_limit =
            *txRequest.maximumHopLimit;
    }

    //----------------------------------------------------------------------
    // Select GeoNetworking transport.
    //
    // This decision is based on the transport request, never on the BTP
    // destination port.
    //----------------------------------------------------------------------

    if (txRequest.transport == BtpTransportType::SHB)
    {
        request.gn.transport_type =
            vanetza::geonet::TransportType::SHB;

        request.gn.destination =
            std::nullptr_t{};

        context.MarkSuccess();

        V2XWriteLog(
            context,
            V2XLogLevel::DEBUG,
            "BTP",
            "BTP_TX_OK",
            "port=" +
                std::to_string(txRequest.destinationPort) +
            " transport=SHB aid=" +
                std::to_string(txRequest.itsAid));
    }
    else
    {
        const auto& area =
            *txRequest.destinationArea;

        request.gn.transport_type =
            vanetza::geonet::TransportType::GBC;

        vanetza::geonet::Area destination;

        destination.position =
            vanetza::geonet::GeodeticPosition(
                vanetza::units::GeoAngle::from_value(
                    area.latitudeDeg),
                vanetza::units::GeoAngle::from_value(
                    area.longitudeDeg));

        vanetza::geonet::Circle circle;

        circle.r =
            vanetza::units::Length::from_value(
                area.radiusMeters);

        destination.shape = circle;

        destination.angle =
            vanetza::units::Angle::from_value(0.0);

        request.gn.destination =
            destination;

        context.MarkSuccess();

        V2XWriteLog(
            context,
            V2XLogLevel::DEBUG,
            "BTP",
            "BTP_TX_OK",
            "port=" +
                std::to_string(txRequest.destinationPort) +
            " transport=GBC aid=" +
                std::to_string(txRequest.itsAid));
    }

    //----------------------------------------------------------------------
    // GEONET_TX
    //----------------------------------------------------------------------

    context.AdvancePipeline(PipelineStage::GEONET_TX);

    const char* transportName =
        txRequest.transport == BtpTransportType::SHB
            ? "SHB"
            : "GBC";

    const char* aidName =
        txRequest.itsAid == vanetza::aid::CA
            ? "CA"
            : (txRequest.itsAid == vanetza::aid::DEN
                   ? "DEN"
                   : "OTHER");

    V2XWriteLog(
        context,
        V2XLogLevel::DEBUG,
        "GEONET",
        "GEONET_TX_BEGIN",
        std::string("transport=") +
            transportName +
            " profile=ITS_G5 aid=" +
            aidName);

    //----------------------------------------------------------------------
    // Build the appropriate GeoNetworking request.
    //----------------------------------------------------------------------

    vanetza::btp::HeaderB btpHeader;

    btpHeader.destination_port =
        request.destination_port;

    btpHeader.destination_port_info =
        request.destination_port_info;

    vanetza::ByteBuffer appPayload(
        payload.begin(),
        payload.end());

    auto packet =
        std::make_unique<vanetza::DownPacket>();

    packet->layer(
        vanetza::OsiLayer::Transport) =
        btpHeader;

    packet->layer(
        vanetza::OsiLayer::Application) =
        std::move(appPayload);

    // Router.request() may synchronously advance the shared PacketContext
    // through DCC and Access. Keep an independent context for GeoNetworking
    // confirmation logging.
    PacketContext geonetLogContext = context;

    vanetza::geonet::DataConfirm confirm =
        [&]() -> vanetza::geonet::DataConfirm
    {
        if (txRequest.transport == BtpTransportType::SHB)
        {
            vanetza::geonet::ShbDataRequest gnRequest(m_mib);

            vanetza::geonet::copy_request_parameters(
                request,
                gnRequest);

            gnRequest.upper_protocol =
                vanetza::geonet::UpperProtocol::BTP_B;

            return m_router.request(
                gnRequest,
                std::move(packet));
        }

        vanetza::geonet::GbcDataRequest gnRequest(m_mib);

        vanetza::geonet::copy_request_parameters(
            request,
            gnRequest);

        gnRequest.upper_protocol =
            vanetza::geonet::UpperProtocol::BTP_B;

        return m_router.request(
            gnRequest,
            std::move(packet));
    }();

    //----------------------------------------------------------------------
    // Router confirmation
    //
    // Router.request() may synchronously hand the packet to DCC and Access.
    // Access can therefore advance the shared PacketContext (and even report
    // a terminal failure) before this call returns. Router acceptance is not
    // permission to overwrite a downstream stage/result.
    //----------------------------------------------------------------------

    const std::string confirmationReason =
        ResultCodeToString(confirm.result_code);

    if (!confirm.accepted())
    {
        // Router rejection may only update a still-pending GeoNetworking
        // result. Never overwrite a synchronous downstream failure or drop.
        if (context.pipelineStage == PipelineStage::GEONET_TX &&
            context.pipelineResult == PipelineResult::BEGIN)
        {
            context.MarkFailure();
            context.reason = confirmationReason;
        }

        // Log the Router confirmation independently of downstream mutations.
        geonetLogContext.AdvancePipeline(PipelineStage::GEONET_TX);
        geonetLogContext.MarkFailure();
        geonetLogContext.reason = confirmationReason;

        V2XWriteLog(
            geonetLogContext,
            V2XLogLevel::ERROR,
            "GEONET",
            "GEONET_TX_FAIL",
            "result=" + confirmationReason);

        V2XWriteLog(
            context,
            V2XLogLevel::ERROR,
            "BTP",
            "BTP_TX_FAIL",
            "port=" +
                std::to_string(
                    txRequest.destinationPort));

        return false;
    }

    // A Router acceptance only completes GeoNetworking if that stage is
    // still pending. Synchronous downstream outcomes remain authoritative.
    if (context.pipelineStage == PipelineStage::GEONET_TX &&
        context.pipelineResult == PipelineResult::BEGIN)
    {
        context.MarkSuccess();
        context.reason = confirmationReason;
    }

    // GEONET_TX_OK describes Router acceptance, not terminal TX completion.
    // Its log context must therefore remain GEONET_TX / OK even if Access
    // already advanced the live context to a later stage.
    geonetLogContext.AdvancePipeline(PipelineStage::GEONET_TX);
    geonetLogContext.MarkSuccess();
    geonetLogContext.reason = confirmationReason;

    V2XWriteLog(
        geonetLogContext,
        V2XLogLevel::DEBUG,
        "GEONET",
        "GEONET_TX_OK",
        std::string("transport=") +
            transportName +
            " profile=ITS_G5 aid=" +
            aidName);

    return true;
}


//=============================================================================
// Compatibility wrapper for existing CAM callers.
//=============================================================================

bool
VanetzaBtpAdapter::SendBtpB(
    PacketContext& context,
    uint16_t destinationPort,
    const std::vector<uint8_t>& payload)
{
    BtpTxRequest request;

    request.destinationPort =
        destinationPort;

    request.destinationPortInfo = 0;

    request.transport =
        BtpTransportType::SHB;

    request.communicationProfile =
        BtpCommunicationProfile::ITS_G5;

    request.itsAid =
        vanetza::aid::CA;

    request.trafficClass = 0;

    return SendBtpB(
        context,
        request,
        payload);
}

} // namespace ns3
