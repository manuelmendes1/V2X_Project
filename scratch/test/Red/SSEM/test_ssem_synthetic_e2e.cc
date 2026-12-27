// Synthetic SREM -> SSEM end-to-end harness (task 12.2.15).
//
// Station 4711 (vehicle) signs an SREM AID 140 request with a vehicle-srem
// credential and sends it over a real ns-3 802.11p channel to station 1
// (RSU). The RSU verifies and decodes the SREM through SremRxPipeline,
// feeds the SsemRequestRegistry via SsemSremAdapter, emits an explicit
// `processing` SSEM through SsemSyntheticController + SsemController +
// SsemService, then applies an explicit `granted` directive and emits the
// correlated `granted` SSEM. Both SSEMs use AID 637, SSP 01, BTP 2008, SHB
// and a vehicle-ssem credential, cross the channel, and are verified and
// decoded by the vehicle through SsemRxPipeline.

#include "vanetza_integration/context/its_station/network/its_station_network_builder.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/core/packet_id_tag/packet_id_tag.h"
#include "vanetza_integration/srem/replay/srem_replay_context.h"
#include "vanetza_integration/srem/rx/srem_rx_pipeline.h"
#include "vanetza_integration/srem/service/srem_service.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/ssem/adapter/ssem_srem_adapter.h"
#include "vanetza_integration/ssem/controller/ssem_controller.h"
#include "vanetza_integration/ssem/controller/ssem_synthetic_controller.h"
#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/replay/ssem_replay_context.h"
#include "vanetza_integration/ssem/rx/ssem_rx_pipeline.h"
#include "vanetza_integration/ssem/service/ssem_service.h"
#include "vanetza_integration/ssem/transport/ssem_transport_gateway.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/ssem/types/ssem_request.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_dcc_adapter.h"
#include "vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/net/mac_address.hpp>
#include <vanetza/security/delegating_security_entity.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include "ns3/core-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/propagation-module.h"
#include "ns3/wifi-module.h"

namespace fs = std::filesystem;

namespace
{
using namespace ns3;

constexpr std::uint32_t kVehicleStationId = 4711;
constexpr std::uint32_t kRsuStationId = 1;
constexpr std::uint16_t kRegion = 1;
constexpr std::uint16_t kIntersectionId = 42;
constexpr std::uint8_t kRequestId = 7;
constexpr std::uint8_t kRequestSequence = 5;
constexpr std::uint16_t kRequestDurationMs = 8000;
constexpr std::uint16_t kRequestRole = 10;
constexpr std::uint8_t kInboundLane = 2;
constexpr std::uint8_t kOutboundLane = 10;
constexpr std::uint64_t kSremPacketId = 140001;
constexpr std::uint64_t kProcessingSsemPacketId = 637001;
constexpr std::uint64_t kGrantedSsemPacketId = 637002;

const std::vector<std::uint8_t> kSremAuthorizedSsp{
    0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};
const std::vector<std::uint8_t> kSsemAuthorizedSsp{0x01};

class SingleCredentialProvider final : public ActiveCredentialProvider
{
public:
    explicit SingleCredentialProvider(VehicleCredential credential)
        : m_credential(std::move(credential))
    {
    }

    const VehicleCredential* GetActiveCredential() const override
    {
        return &m_credential;
    }

private:
    VehicleCredential m_credential;
};

struct Station
{
    std::uint32_t stationId{0};
    ItsStationNetworkResources network;
    std::unique_ptr<vanetza::ManualRuntime> runtime;
    std::unique_ptr<vanetza::StoredPositionProvider> position;
    std::unique_ptr<SingleCredentialProvider> credentials;
    std::unique_ptr<FileCredentialMaterialResolver> material;
    std::unique_ptr<DenmV3SignService> signer;
    std::unique_ptr<V2xV3VerifyService> verifier;
    std::unique_ptr<vanetza::security::DelegatingSecurityEntity> security;
    std::unique_ptr<vanetza::geonet::MIB> mib;
    std::unique_ptr<vanetza::geonet::Router> router;
    std::unique_ptr<Ns3AccessAdapter> access;
    std::unique_ptr<Ns3DccAdapter> dcc;
    std::unique_ptr<VanetzaBtpAdapter> btp;
};

class CaptureStatusConsumer final : public ISsemStatusConsumer
{
public:
    bool OnSsem(
        const SsemMessage& message,
        const SsemReceiveMetadata& metadata) override
    {
        ++calls;
        lastMessage = message;
        lastMetadata = metadata;
        return accept;
    }

    bool accept{true};
    unsigned calls{0};
    SsemMessage lastMessage{};
    SsemReceiveMetadata lastMetadata{};
};

struct Evidence
{
    bool sremSigned{false};
    bool sremSecurityVerified{false};
    bool sremSspAuthorized{false};
    bool sremTransportOk{false};
    bool sremPipelineAccepted{false};
    bool sremFieldsOk{false};

    bool processingDecision{false};
    bool firstResponseLatencyOk{false};
    bool processingSigned{false};
    bool processingSecurityVerified{false};
    bool processingSspAuthorized{false};
    bool processingTransportOk{false};
    bool processingDelivered{false};

    bool grantedDecision{false};
    bool grantedSigned{false};
    bool grantedSecurityVerified{false};
    bool grantedSspAuthorized{false};
    bool grantedTransportOk{false};
    bool grantedDelivered{false};
    bool grantedDurationOk{false};

    std::string failure;

    std::uint64_t sremPacketId{0};
    std::uint64_t sremReceivedAtSimUs{0};
    std::uint64_t firstResponseAtSimUs{0};
    std::map<std::string, std::uint64_t> txPacketId;
    std::map<std::string, std::uint64_t> rxPacketId;
    std::map<std::string, std::string> txFingerprint;
    std::map<std::string, std::string> rxFingerprint;
    std::map<std::string, std::string> txContent;
    std::map<std::string, std::string> rxContent;
};

vanetza::Clock::time_point CurrentItsTime()
{
    return vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
}

std::string CurrentItsStartTimeText()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
    if (gmtime_r(&time, &utc) == nullptr)
    {
        throw std::runtime_error("Unable to obtain UTC clock");
    }
    std::ostringstream out;
    out << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S");
    return out.str();
}

std::uint64_t Fnv1a64(const std::vector<std::uint8_t>& bytes)
{
    std::uint64_t hash = 14695981039346656037ULL;
    for (const std::uint8_t byte : bytes)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string Fingerprint(const std::vector<std::uint8_t>& bytes)
{
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0')
        << Fnv1a64(bytes);
    return out.str();
}

std::string HexBytes(const std::vector<std::uint8_t>& bytes)
{
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const std::uint8_t byte : bytes)
    {
        out << std::setw(2) << static_cast<unsigned>(byte);
    }
    return out.str();
}

std::string StatusName(SsemResponseStatus status)
{
    switch (status)
    {
        case SsemResponseStatus::Requested:
            return "requested";
        case SsemResponseStatus::Processing:
            return "processing";
        case SsemResponseStatus::WatchOtherTraffic:
            return "watchOtherTraffic";
        case SsemResponseStatus::Granted:
            return "granted";
        case SsemResponseStatus::Rejected:
            return "rejected";
        case SsemResponseStatus::MaxPresence:
            return "maxPresence";
        case SsemResponseStatus::ReserviceLocked:
            return "reserviceLocked";
        case SsemResponseStatus::Unknown:
            return "unknown";
    }
    return "unknown";
}

const SsemStatusPackage* FirstPackage(const SsemMessage& message)
{
    if (message.statuses.empty() ||
        message.statuses.front().packages.empty())
    {
        return nullptr;
    }
    return &message.statuses.front().packages.front();
}

std::string ContentSummary(const SsemMessage& message)
{
    const auto* package = FirstPackage(message);
    if (package == nullptr || !package->requester)
    {
        return "invalid";
    }

    std::ostringstream out;
    out << "station=" << message.stationId
        << " intersection=" << message.statuses.front().intersection.id
        << " request_id="
        << static_cast<unsigned>(package->requester->requestId)
        << " requester=" << package->requester->stationId
        << " sequence="
        << static_cast<unsigned>(package->requester->sequenceNumber)
        << " inbound=" << static_cast<unsigned>(package->inbound.lane)
        << " outbound=";
    if (package->outbound)
    {
        out << static_cast<unsigned>(package->outbound->lane);
    }
    else
    {
        out << "none";
    }
    out << " duration=";
    if (package->durationMs)
    {
        out << *package->durationMs;
    }
    else
    {
        out << "none";
    }
    return out.str();
}

std::string EvidenceFields(
    const SsemMessage& message,
    const std::string& statusNameOverride = {})
{
    const auto* package = FirstPackage(message);
    if (package == nullptr || !package->requester)
    {
        return "invalid";
    }

    std::ostringstream out;
    out << "status="
        << (statusNameOverride.empty()
                ? StatusName(package->status)
                : statusNameOverride)
        << " station=" << message.stationId
        << " intersection=" << message.statuses.front().intersection.id
        << " request_id="
        << static_cast<unsigned>(package->requester->requestId)
        << " requester=" << package->requester->stationId
        << " sequence="
        << static_cast<unsigned>(package->requester->sequenceNumber)
        << " inbound=" << static_cast<unsigned>(package->inbound.lane)
        << " outbound=";
    if (package->outbound)
    {
        out << static_cast<unsigned>(package->outbound->lane);
    }
    else
    {
        out << "none";
    }
    out << " duration=";
    if (package->durationMs)
    {
        out << *package->durationMs;
    }
    else
    {
        out << "none";
    }
    return out.str();
}

void PrintSsemEvidence(
    const char* tag,
    std::uint64_t packetId,
    const std::vector<std::uint8_t>& payload,
    const std::string& sspHex,
    const std::string& transport,
    const SsemMessage& message)
{
    std::cout << "[SSEM_SYNTHETIC_E2E_" << tag << "]"
              << " packet_id=" << packetId
              << " payload_fnv1a64=" << Fingerprint(payload)
              << " aid=" << kSsemItsAid
              << " ssp=" << sspHex
              << " port=" << kSsemBtpPort
              << " transport=" << transport
              << " " << EvidenceFields(message)
              << '\n';
}

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

void ConfigureMib(vanetza::geonet::MIB& mib, std::uint32_t stationId)
{
    const vanetza::MacAddress localMac{
        0x02, 0x00, 0x00, 0x00, 0x00,
        static_cast<std::uint8_t>(stationId & 0xff)};
    mib.itsGnLocalGnAddr = vanetza::geonet::Address(localMac);
    mib.itsGnSecurity = true;
    mib.itsGnSnDecapResultHandling =
        vanetza::geonet::SecurityDecapHandling::Strict;
    mib.itsGnMaxSduSize = 1400;
    mib.itsGnMaxPacketLifetime.encode(
        vanetza::units::Duration::from_value(10.0));
    mib.itsGnDefaultPacketLifetime.encode(
        vanetza::units::Duration::from_value(1.0));
    mib.vanetzaDisableBeaconing = true;
}

Station BuildStation(
    Ptr<YansWifiChannel> channel,
    Ipv4AddressHelper& ipv4,
    const std::string& signRun,
    const std::string& signTicketDirectory,
    const std::string& credentialId,
    const std::string& verifyRun,
    std::uint32_t stationId,
    const Callback<void, Ptr<Socket>>& rxCallback,
    const std::string& label)
{
    ItsStationNetworkConfig config{};
    config.initialPosition = Vector(0.0, 0.0, 0.0);
    config.phyAuditRole = PhyAuditRole::Rsu;
    config.mobilityInstaller = [](Ptr<Node> node)
    {
        MobilityHelper mobility;
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(node);
    };

    Station station;
    station.stationId = stationId;
    station.network = ItsStationNetworkBuilder::Build(
        channel, ipv4, rxCallback, config);

    const auto itsStart = CurrentItsTime();
    station.runtime = std::make_unique<vanetza::ManualRuntime>(itsStart);

    vanetza::PositionFix fix{};
    fix.timestamp = itsStart;
    fix.latitude = vanetza::units::GeoAngle::from_value(38.7223);
    fix.longitude = vanetza::units::GeoAngle::from_value(-9.1393);
    fix.confidence.semi_major = vanetza::units::Length::from_value(5.0);
    fix.confidence.semi_minor = vanetza::units::Length::from_value(5.0);
    fix.confidence.orientation =
        vanetza::units::TrueNorth::from_value(0.0);
    station.position = std::make_unique<vanetza::StoredPositionProvider>();
    station.position->position_fix(fix);

    const fs::path run(signRun);
    VehicleCredential credential(
        credentialId,
        "veh0",
        0,
        (run / signTicketDirectory / "veh0-ticket-000.cert").string(),
        (run / signTicketDirectory / "veh0-ticket-000.pem").string());
    station.credentials =
        std::make_unique<SingleCredentialProvider>(std::move(credential));
    station.material =
        std::make_unique<FileCredentialMaterialResolver>();

    auto signer = std::make_unique<DenmV3SignService>(
        *station.runtime,
        *station.position,
        stationId,
        *station.credentials,
        *station.material,
        signRun);

    auto verifier = std::make_unique<V2xV3VerifyService>(
        *station.runtime,
        *station.position,
        verifyRun,
        "",
        "",
        "",
        (fs::path(verifyRun) / "revocation").string(),
        "",
        "",
        "");

    station.security =
        std::make_unique<vanetza::security::DelegatingSecurityEntity>(
            std::move(signer),
            std::move(verifier));

    station.mib = std::make_unique<vanetza::geonet::MIB>();
    ConfigureMib(*station.mib, stationId);

    station.router =
        std::make_unique<vanetza::geonet::Router>(
            *station.runtime, *station.mib);
    station.router->set_address(station.mib->itsGnLocalGnAddr);
    station.router->set_security_entity(station.security.get());
    station.router->update_position(station.position->position_fix());

    station.access = std::make_unique<Ns3AccessAdapter>(
        station.network.node,
        station.network.socket,
        *station.mib,
        *station.router);

    station.dcc = std::make_unique<Ns3DccAdapter>(
        *station.access,
        *station.runtime,
        itsStart,
        label,
        station.network.node->GetId(),
        stationId,
        label);

    station.router->set_access_interface(station.dcc.get());

    station.btp = std::make_unique<VanetzaBtpAdapter>(
        *station.router, *station.mib);
    return station;
}

bool ResolveItsTimestamp(std::int64_t& output)
{
    output = -1;
    ItsTimestamp timestamp{};
    std::string error;
    const auto nowUs = Simulator::Now().GetMicroSeconds();
    if (!SimulationContext::itsEpoch.has_value() || nowUs < 0 ||
        !ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch,
            nowUs,
            timestamp,
            error))
    {
        return false;
    }
    output = timestamp.millisecondsIts;
    return true;
}

SsemUtcTime UtcFromItsMicroseconds(std::int64_t absoluteItsMicroseconds)
{
    ItsUtcTimeReference reference{};
    std::string error;
    if (!ItsStartTimeParser::ConvertToUtc(
            vanetza::Clock::time_point{
                std::chrono::microseconds(absoluteItsMicroseconds)},
            reference,
            error))
    {
        throw std::runtime_error(
            "Unable to convert ITS time to UTC: " + error);
    }
    return SsemUtcTime{
        reference.minuteOfYear,
        reference.dSecond};
}

SsemUtcTime CurrentSsemUtcAt(const std::chrono::microseconds& now)
{
    if (!SimulationContext::itsEpoch.has_value())
    {
        return SsemUtcTime{0, 0};
    }
    const auto epochUs =
        SimulationContext::itsEpoch->time_since_epoch().count();
    return UtcFromItsMicroseconds(
        static_cast<std::int64_t>(epochUs + now.count()));
}

SremMessage MakeSremRequest()
{
    const auto nowUs = Simulator::Now().GetMicroSeconds();
    const auto epochUs =
        SimulationContext::itsEpoch->time_since_epoch().count();
    const SsemUtcTime utc = UtcFromItsMicroseconds(
        static_cast<std::int64_t>(epochUs + nowUs));

    SremMessage message{};
    message.timestamp = SremUtcTime{utc.minuteOfYear, utc.dSecond};
    message.sequenceNumber = kRequestSequence;
    message.requestor.stationId = kVehicleStationId;
    message.requestor.role = kRequestRole;

    SremRequestPackage package{};
    package.intersection.region = kRegion;
    package.intersection.id = kIntersectionId;
    package.requestId = kRequestId;
    package.requestType = SremRequestType::PriorityRequest;
    package.inbound.lane = kInboundLane;
    package.outbound = SremLaneAccess{kOutboundLane};
    package.durationMs = kRequestDurationMs;
    message.requests = std::vector<SremRequestPackage>{package};
    return message;
}

void FeedFrame(Station& station, Ptr<Packet> packet, const Address& from)
{
    if (!packet || packet->GetSize() == 0)
    {
        return;
    }

    std::vector<std::uint8_t> buffer(packet->GetSize());
    packet->CopyData(buffer.data(), buffer.size());

    Mac48Address senderMac("00:00:00:00:00:00");
    if (PacketSocketAddress::IsMatchingType(from))
    {
        const auto source = PacketSocketAddress::ConvertFrom(from);
        const Address physical = source.GetPhysicalAddress();
        if (Mac48Address::IsMatchingType(physical))
        {
            senderMac = Mac48Address::ConvertFrom(physical);
        }
    }

    std::uint8_t macBytes[vanetza::MacAddress::length_bytes] = {};
    senderMac.CopyTo(macBytes);
    vanetza::MacAddress sender;
    for (std::size_t i = 0; i < vanetza::MacAddress::length_bytes; ++i)
    {
        sender.octets[i] = macBytes[i];
    }

    PacketContext context{};
    context.senderNodeId = 0;
    context.receiverNodeId = station.network.node->GetId();
    context.receiverStationId = station.stationId;
    context.simulationStep =
        static_cast<std::int64_t>(SimulationContext::simulationStep);
    context.simulationTime = Simulator::Now().GetSeconds();
    context.timestamp = Simulator::Now().GetMicroSeconds();
    ResolveItsTimestamp(context.itsTimestampMs);
    context.payload.type = PayloadType::RAW;
    context.payload.bytes = buffer;

    PacketIdTag rxTag;
    if (packet->PeekPacketTag(rxTag))
    {
        context.packetId = rxTag.GetPacketId();
    }

    auto up = std::make_unique<vanetza::UpPacket>(
        vanetza::CohesivePacket(buffer, vanetza::OsiLayer::Network));

    RxBridgeContext::Scope scope(&context);
    try
    {
        station.router->indicate(
            std::move(up),
            sender,
            vanetza::cBroadcastMacAddress);
        station.dcc->SynchronizeRuntimeScheduler();
    }
    catch (const std::exception& error)
    {
        std::cerr << "SSEM_SYNTHETIC_E2E_ROUTER_ERROR="
                  << error.what() << '\n';
    }
}

void AttachTransportContext(
    PacketContext& context,
    const VanetzaBtpAdapter::RxData& rx)
{
    context.btpDestinationPort = rx.destinationPort;
    context.geonet.hasItsAid = rx.hasItsAid;
    context.geonet.itsAid = rx.itsAid;
}

} // namespace

int main(int argc, char** argv)
{
    bool passed = true;
    Evidence evidence;

    try
    {
        if (argc != 3)
        {
            std::cerr
                << "usage: test_ssem_synthetic_e2e "
                << "<vehicle-srem-run> <vehicle-ssem-run>\n";
            return 2;
        }

        const std::string sremRun = argv[1];
        const std::string ssemRun = argv[2];

        std::string itsError;
        if (!SimulationContext::ConfigureItsTime(
                CurrentItsStartTimeText(), itsError))
        {
            throw std::runtime_error(
                "Unable to configure ITS time: " + itsError);
        }

        SsemTimingPolicy timing = MakeSsemFixtureTimingPolicy();
        SsemRequestRegistry registry(timing);
        SsemSyntheticController policy;
        SsemController controller(
            registry,
            policy,
            timing,
            kRsuStationId,
            [](const std::chrono::microseconds& now)
            {
                return CurrentSsemUtcAt(now);
            });
        SsemSremAdapter sremAdapter(registry);

        SremReplayContext rsuSremReplay{};
        SsemReplayContext vehicleSsemReplay{};
        CaptureStatusConsumer vehicleConsumer;

        YansWifiChannelHelper channelHelper;
        channelHelper.SetPropagationDelay(
            "ns3::ConstantSpeedPropagationDelayModel");
        channelHelper.AddPropagationLoss(
            "ns3::LogDistancePropagationLossModel",
            "Exponent", DoubleValue(2.7),
            "ReferenceDistance", DoubleValue(1.0));
        Ptr<YansWifiChannel> channel = channelHelper.Create();

        Ipv4AddressHelper ipv4Requester;
        ipv4Requester.SetBase("10.0.0.0", "255.255.255.0");
        Ipv4AddressHelper ipv4Responder;
        ipv4Responder.SetBase("10.1.0.0", "255.255.255.0");

        Station* requester = nullptr;
        Station* responder = nullptr;

        const Callback<void, Ptr<Socket>> requesterRx =
            [&requester](Ptr<Socket> socket)
        {
            if (requester == nullptr || socket == nullptr)
            {
                return;
            }
            Ptr<Packet> packet;
            Address from;
            while ((packet = socket->RecvFrom(from)))
            {
                FeedFrame(*requester, packet, from);
            }
        };

        const Callback<void, Ptr<Socket>> responderRx =
            [&responder](Ptr<Socket> socket)
        {
            if (responder == nullptr || socket == nullptr)
            {
                return;
            }
            Ptr<Packet> packet;
            Address from;
            while ((packet = socket->RecvFrom(from)))
            {
                FeedFrame(*responder, packet, from);
            }
        };

        Station requesterStation = BuildStation(
            channel, ipv4Requester,
            sremRun, "issued-tickets/srem-only", "srem-ticket-000",
            ssemRun, kVehicleStationId, requesterRx,
            "ssem-e2e-vehicle");
        Station responderStation = BuildStation(
            channel, ipv4Responder,
            ssemRun, "issued-tickets/rsu", "ssem-ticket-000",
            sremRun, kRsuStationId, responderRx, "ssem-e2e-rsu");

        requester = &requesterStation;
        responder = &responderStation;

        std::vector<std::shared_ptr<PacketContext>> txContexts;
        std::vector<std::shared_ptr<TxCompletion>> completions;

        auto* registryPtr = &registry;

        const SsemRequestKey requestKey{
            kRegion,
            kIntersectionId,
            kVehicleStationId,
            kRequestId};

        auto sendSsemEvidence =
            [&](const std::string& expectedStatus,
                std::uint64_t packetId,
                const SsemMessage& message) -> bool
        {
            const std::string statusName =
                FirstPackage(message) != nullptr
                    ? StatusName(FirstPackage(message)->status)
                    : std::string{"unknown"};
            if (statusName != expectedStatus)
            {
                evidence.failure =
                    "unexpected_tx_status:" + statusName;
                return false;
            }

            auto context = std::make_shared<PacketContext>();
            context->senderNodeId = responderStation.network.node->GetId();
            context->senderStationId = kRsuStationId;
            context->packetId = packetId;
            context->simulationStep =
                static_cast<std::int64_t>(
                    SimulationContext::simulationStep);
            context->simulationTime = Simulator::Now().GetSeconds();
            context->timestamp = Simulator::Now().GetMicroSeconds();

            auto completion = std::make_shared<TxCompletion>(
                [](const TxCompletionResult&) {});
            completions.push_back(completion);

            std::vector<std::uint8_t> submittedPayload;
            SsemTransportGateway gateway(
                [&responderStation, &submittedPayload](
                    PacketContext& txContext,
                    const BtpTxRequest& txRequest,
                    const std::vector<std::uint8_t>& payload,
                    std::shared_ptr<TxCompletion> handle) -> bool
                {
                    (void)handle;
                    submittedPayload = payload;
                    return responderStation.btp->SendBtpB(
                        txContext, txRequest, payload);
                });

            responderStation.dcc->SynchronizeRuntimeForTransmit();
            responderStation.router->update_position(
                responderStation.position->position_fix());
            responderStation.dcc->SynchronizeRuntimeScheduler();

            const bool sent = SsemService::Send(
                context, message, gateway, "", completion);
            txContexts.push_back(context);
            if (!sent)
            {
                evidence.failure = "ssem_send_failed:" + context->reason;
                return false;
            }

            const std::vector<std::uint8_t>& encoded = submittedPayload;
            evidence.txPacketId[statusName] = packetId;
            evidence.txFingerprint[statusName] = Fingerprint(encoded);
            evidence.txContent[statusName] = ContentSummary(message);
            PrintSsemEvidence(
                "TX",
                packetId,
                encoded,
                HexBytes(kSsemAuthorizedSsp),
                "SHB",
                message);
            return true;
        };

        auto sendProcessingAndScheduleGranted = [&]()
        {
            const auto now = std::chrono::microseconds(
                Simulator::Now().GetMicroSeconds());
            evidence.firstResponseAtSimUs =
                static_cast<std::uint64_t>(now.count());
            evidence.firstResponseLatencyOk =
                evidence.firstResponseAtSimUs >=
                    evidence.sremReceivedAtSimUs &&
                evidence.firstResponseAtSimUs -
                        evidence.sremReceivedAtSimUs <
                    100000U;
            const auto decision = controller.Poll(now);
            const SsemStatusPackage* package =
                decision.message.has_value()
                    ? FirstPackage(*decision.message)
                    : nullptr;
            evidence.processingDecision =
                decision.action ==
                    SsemGenerationDecision::Action::Send &&
                decision.message.has_value() &&
                package != nullptr &&
                package->status == SsemResponseStatus::Processing &&
                package->requester.has_value() &&
                package->requester->stationId == kVehicleStationId &&
                package->requester->requestId == kRequestId &&
                package->requester->sequenceNumber == kRequestSequence &&
                package->inbound.lane == kInboundLane &&
                package->outbound.has_value() &&
                package->outbound->lane == kOutboundLane &&
                package->requester->role.has_value() &&
                *package->requester->role == kRequestRole &&
                decision.message->statuses.front().intersection.region ==
                    kRegion &&
                decision.message->statuses.front().intersection.id ==
                    kIntersectionId;
            if (!evidence.processingDecision)
            {
                evidence.failure =
                    "processing_decision_invalid:" + decision.reason;
                return;
            }

            evidence.processingSigned = sendSsemEvidence(
                "processing",
                kProcessingSsemPacketId,
                *decision.message);
            if (!evidence.processingSigned)
            {
                return;
            }

            Simulator::Schedule(MilliSeconds(150), [&]()
            {
                policy.SetDirective(
                    requestKey, SsemResponseStatus::Granted);
                const auto grantedNow = std::chrono::microseconds(
                    Simulator::Now().GetMicroSeconds());
                const auto grantedDecision =
                    controller.Poll(grantedNow);
                const SsemStatusPackage* grantedPackage =
                    grantedDecision.message.has_value()
                        ? FirstPackage(*grantedDecision.message)
                        : nullptr;
                evidence.grantedDecision =
                    grantedDecision.action ==
                        SsemGenerationDecision::Action::Send &&
                    grantedDecision.message.has_value() &&
                    grantedPackage != nullptr &&
                    grantedPackage->status ==
                        SsemResponseStatus::Granted &&
                    grantedPackage->durationMs.has_value() &&
                    *grantedPackage->durationMs == kRequestDurationMs &&
                    grantedPackage->requester.has_value() &&
                    grantedPackage->requester->stationId ==
                        kVehicleStationId &&
                    grantedPackage->requester->requestId == kRequestId &&
                    grantedPackage->requester->sequenceNumber ==
                        kRequestSequence &&
                    grantedPackage->inbound.lane == kInboundLane &&
                    grantedPackage->outbound.has_value() &&
                    grantedPackage->outbound->lane == kOutboundLane;
                evidence.grantedDurationOk =
                    grantedPackage != nullptr &&
                    grantedPackage->durationMs.has_value() &&
                    *grantedPackage->durationMs == kRequestDurationMs;
                if (!evidence.grantedDecision)
                {
                    evidence.failure =
                        "granted_decision_invalid:" +
                        grantedDecision.reason;
                    return;
                }

                evidence.grantedSigned = sendSsemEvidence(
                    "granted",
                    kGrantedSsemPacketId,
                    *grantedDecision.message);
            });
        };

        responderStation.btp->SetRxHandler(
            kSremBtpPort,
            [&](const VanetzaBtpAdapter::RxData& rx)
            {
                if (!rx.hasItsAid || rx.itsAid != kSremItsAid)
                {
                    return;
                }
                PacketContext* ctx = RxBridgeContext::Current();
                if (ctx == nullptr)
                {
                    return;
                }
                AttachTransportContext(*ctx, rx);
                evidence.sremPacketId = ctx->packetId;
                evidence.sremSecurityVerified =
                    ctx->verificationPerformed &&
                    ctx->verificationSucceeded &&
                    ctx->verifiedItsAid == kSremItsAid;
                evidence.sremSspAuthorized =
                    ctx->verifiedSsp == kSremAuthorizedSsp;
                evidence.sremTransportOk =
                    rx.destinationPort == kSremBtpPort &&
                    rx.transportType == "SHB";

                std::cout
                    << "[SSEM_SYNTHETIC_E2E_SECURITY] direction=SREM"
                    << " packet_id=" << ctx->packetId
                    << " payload_fnv1a64=" << Fingerprint(rx.payload)
                    << " aid=" << ctx->verifiedItsAid
                    << " ssp=" << HexBytes(ctx->verifiedSsp)
                    << " port=" << rx.destinationPort
                    << " transport=" << rx.transportType
                    << " cryptographic="
                    << (evidence.sremSecurityVerified ? "PASS" : "FAIL")
                    << " cert_id=" << ctx->verifiedCertificateIdHex
                    << '\n';

                SremMessage decoded{};
                SremReceiveMetadata metadata{};
                const bool accepted = SremRxPipeline::Process(
                    *ctx,
                    rx.payload,
                    decoded,
                    metadata,
                    rsuSremReplay,
                    sremAdapter);
                evidence.sremPipelineAccepted = accepted;
                if (!accepted)
                {
                    evidence.failure =
                        "srem_pipeline_rejected:" + ctx->reason;
                    std::cerr << "SSEM_SYNTHETIC_E2E_FAIL="
                              << evidence.failure << '\n';
                    return;
                }

                if (decoded.requests && !decoded.requests->empty())
                {
                    const auto& package = decoded.requests->front();
                    evidence.sremFieldsOk =
                        decoded.requestor.stationId ==
                            kVehicleStationId &&
                        decoded.requestor.role == kRequestRole &&
                        decoded.sequenceNumber.has_value() &&
                        *decoded.sequenceNumber == kRequestSequence &&
                        package.intersection.region == kRegion &&
                        package.intersection.id == kIntersectionId &&
                        package.requestId == kRequestId &&
                        package.requestType ==
                            SremRequestType::PriorityRequest &&
                        package.inbound.lane == kInboundLane &&
                        package.outbound.has_value() &&
                        package.outbound->lane == kOutboundLane &&
                        package.durationMs.has_value() &&
                        *package.durationMs == kRequestDurationMs;
                }

                if (!evidence.sremFieldsOk ||
                    registryPtr->Snapshot().size() != 1U)
                {
                    evidence.failure =
                        "srem_fields_or_registry_invalid";
                    std::cerr << "SSEM_SYNTHETIC_E2E_FAIL="
                              << evidence.failure << '\n';
                    return;
                }

                evidence.sremReceivedAtSimUs =
                    static_cast<std::uint64_t>(
                        Simulator::Now().GetMicroSeconds());
                Simulator::Schedule(
                    MilliSeconds(50),
                    sendProcessingAndScheduleGranted);
            });

        requesterStation.btp->SetRxHandler(
            kSsemBtpPort,
            [&](const VanetzaBtpAdapter::RxData& rx)
            {
                if (!rx.hasItsAid || rx.itsAid != kSsemItsAid)
                {
                    return;
                }
                PacketContext* ctx = RxBridgeContext::Current();
                if (ctx == nullptr)
                {
                    return;
                }
                AttachTransportContext(*ctx, rx);

                SsemMessage decoded{};
                SsemReceiveMetadata metadata{};
                const bool accepted = SsemRxPipeline::Process(
                    *ctx,
                    rx.payload,
                    decoded,
                    metadata,
                    vehicleSsemReplay,
                    vehicleConsumer);
                if (!accepted)
                {
                    evidence.failure =
                        "ssem_rx_rejected:" + ctx->reason;
                    std::cerr << "SSEM_SYNTHETIC_E2E_FAIL="
                              << evidence.failure << '\n';
                    return;
                }

                const auto* package = FirstPackage(decoded);
                if (package == nullptr || !package->requester)
                {
                    evidence.failure = "ssem_rx_empty_package";
                    return;
                }

                const std::string statusName =
                    StatusName(package->status);
                const bool verified =
                    ctx->verificationPerformed &&
                    ctx->verificationSucceeded &&
                    ctx->verifiedItsAid == kSsemItsAid;
                const bool sspOk =
                    ctx->verifiedSsp == kSsemAuthorizedSsp;
                const bool transportOk =
                    rx.destinationPort == kSsemBtpPort &&
                    rx.transportType == "SHB";

                PrintSsemEvidence(
                    "RX",
                    ctx->packetId,
                    rx.payload,
                    HexBytes(ctx->verifiedSsp),
                    rx.transportType,
                    decoded);

                std::cout
                    << "[SSEM_SYNTHETIC_E2E_SECURITY] direction=SSEM"
                    << " packet_id=" << ctx->packetId
                    << " payload_fnv1a64=" << Fingerprint(rx.payload)
                    << " aid=" << ctx->verifiedItsAid
                    << " ssp=" << HexBytes(ctx->verifiedSsp)
                    << " port=" << rx.destinationPort
                    << " transport=" << rx.transportType
                    << " cryptographic="
                    << (verified ? "PASS" : "FAIL")
                    << " cert_id=" << ctx->verifiedCertificateIdHex
                    << '\n';

                evidence.rxPacketId[statusName] = ctx->packetId;
                evidence.rxFingerprint[statusName] =
                    Fingerprint(rx.payload);
                evidence.rxContent[statusName] = ContentSummary(decoded);

                if (statusName == "processing")
                {
                    evidence.processingDelivered = true;
                    evidence.processingSecurityVerified = verified;
                    evidence.processingSspAuthorized = sspOk;
                    evidence.processingTransportOk = transportOk;
                }
                else if (statusName == "granted")
                {
                    evidence.grantedDelivered = true;
                    evidence.grantedSecurityVerified = verified;
                    evidence.grantedSspAuthorized = sspOk;
                    evidence.grantedTransportOk = transportOk;
                }
            });

        auto sremCompletion = std::make_shared<TxCompletion>(
            [](const TxCompletionResult&) {});
        completions.push_back(sremCompletion);

        SremTransportGateway sremGateway(
            [&requesterStation](
                PacketContext& context,
                const BtpTxRequest& txRequest,
                const std::vector<std::uint8_t>& payload,
                std::shared_ptr<TxCompletion> handle) -> bool
            {
                (void)handle;
                return requesterStation.btp->SendBtpB(
                    context, txRequest, payload);
            });

        Simulator::Schedule(Seconds(1.0), [&]()
        {
            const SremMessage request = MakeSremRequest();
            if (!IsValidSremMessage(request))
            {
                evidence.failure = "srem_message_invalid";
                return;
            }

            auto context = std::make_shared<PacketContext>();
            context->senderNodeId = requesterStation.network.node->GetId();
            context->senderStationId = kVehicleStationId;
            context->packetId = kSremPacketId;
            context->simulationStep =
                static_cast<std::int64_t>(
                    SimulationContext::simulationStep);
            context->simulationTime = Simulator::Now().GetSeconds();
            context->timestamp = Simulator::Now().GetMicroSeconds();

            requesterStation.dcc->SynchronizeRuntimeForTransmit();
            requesterStation.router->update_position(
                requesterStation.position->position_fix());
            requesterStation.dcc->SynchronizeRuntimeScheduler();

            evidence.sremSigned = SremService::Send(
                context,
                request,
                sremGateway,
                "",
                sremCompletion);
            txContexts.push_back(context);
            if (!evidence.sremSigned)
            {
                evidence.failure =
                    "srem_send_failed:" + context->reason;
                std::cerr << "SSEM_SYNTHETIC_E2E_FAIL="
                          << evidence.failure << '\n';
                return;
            }

            std::cout
                << "[SSEM_SYNTHETIC_E2E_TX] direction=SREM"
                << " packet_id=" << context->packetId
                << " payload_fnv1a64="
                << Fingerprint(context->payload.bytes)
                << " aid=140 port=2007 transport=SHB"
                << " station=" << request.requestor.stationId
                << " intersection="
                << request.requests->front().intersection.id
                << " request_id="
                << static_cast<unsigned>(
                       request.requests->front().requestId)
                << " sequence="
                << static_cast<unsigned>(
                       request.sequenceNumber.value_or(0))
                << '\n';
        });

        Simulator::Stop(Seconds(4.5));
        Simulator::Run();
        Simulator::Destroy();
        TxBridgeContext::Pop();

        const bool processingEquivalent =
            evidence.txPacketId.count("processing") == 1U &&
            evidence.rxPacketId.count("processing") == 1U &&
            evidence.txPacketId["processing"] ==
                evidence.rxPacketId["processing"] &&
            evidence.txPacketId["processing"] != 0 &&
            evidence.txFingerprint["processing"] ==
                evidence.rxFingerprint["processing"] &&
            evidence.txContent["processing"] ==
                evidence.rxContent["processing"];

        const bool grantedEquivalent =
            evidence.txPacketId.count("granted") == 1U &&
            evidence.rxPacketId.count("granted") == 1U &&
            evidence.txPacketId["granted"] ==
                evidence.rxPacketId["granted"] &&
            evidence.txPacketId["granted"] != 0 &&
            evidence.txFingerprint["granted"] ==
                evidence.rxFingerprint["granted"] &&
            evidence.txContent["granted"] ==
                evidence.rxContent["granted"];

        const bool distinctStates =
            evidence.txPacketId.count("processing") == 1U &&
            evidence.txPacketId.count("granted") == 1U &&
            evidence.txPacketId["processing"] !=
                evidence.txPacketId["granted"] &&
            evidence.txFingerprint["processing"] !=
                evidence.txFingerprint["granted"];

        passed &= Check(
            "SREM_SIGNED_AID_140_PORT_2007_SHB",
            evidence.sremSigned);
        passed &= Check(
            "SREM_RX_SECURITY_VERIFIED_AID_140",
            evidence.sremSecurityVerified);
        passed &= Check(
            "SREM_RX_SSP_AUTHORIZED",
            evidence.sremSspAuthorized);
        passed &= Check(
            "SREM_RX_TRANSPORT_BTP_2007_SHB",
            evidence.sremTransportOk);
        passed &= Check(
            "SREM_RX_PIPELINE_ADMITTED_TO_REGISTRY",
            evidence.sremPipelineAccepted);
        passed &= Check(
            "SREM_DECODED_FIELDS_CORRELATED",
            evidence.sremFieldsOk);
        passed &= Check(
            "SSEM_FIRST_RESPONSE_PROCESSING",
            evidence.processingDecision);
        passed &= Check(
            "SSEM_FIRST_RESPONSE_UNDER_100MS",
            evidence.firstResponseLatencyOk);
        passed &= Check(
            "SSEM_PROCESSING_SIGNED_AID_637",
            evidence.processingSigned);
        passed &= Check(
            "SSEM_PROCESSING_RX_SECURITY_VERIFIED_AID_637",
            evidence.processingSecurityVerified);
        passed &= Check(
            "SSEM_PROCESSING_RX_SSP_01",
            evidence.processingSspAuthorized);
        passed &= Check(
            "SSEM_PROCESSING_RX_TRANSPORT_BTP_2008_SHB",
            evidence.processingTransportOk);
        passed &= Check(
            "SSEM_PROCESSING_DELIVERED",
            evidence.processingDelivered);
        passed &= Check(
            "SSEM_EXPLICIT_DIRECTIVE_GRANTED",
            evidence.grantedDecision);
        passed &= Check(
            "SSEM_GRANTED_SIGNED_AID_637",
            evidence.grantedSigned);
        passed &= Check(
            "SSEM_GRANTED_RX_SECURITY_VERIFIED_AID_637",
            evidence.grantedSecurityVerified);
        passed &= Check(
            "SSEM_GRANTED_RX_SSP_01",
            evidence.grantedSspAuthorized);
        passed &= Check(
            "SSEM_GRANTED_RX_TRANSPORT_BTP_2008_SHB",
            evidence.grantedTransportOk);
        passed &= Check(
            "SSEM_GRANTED_DELIVERED",
            evidence.grantedDelivered);
        passed &= Check(
            "SSEM_GRANTED_DURATION_8000",
            evidence.grantedDurationOk);
        passed &= Check(
            "SSEM_TX_RX_PACKET_ID_FINGERPRINT_CONTENT_PROCESSING",
            processingEquivalent);
        passed &= Check(
            "SSEM_TX_RX_PACKET_ID_FINGERPRINT_CONTENT_GRANTED",
            grantedEquivalent);
        passed &= Check(
            "SSEM_STATES_ARE_DISTINCT_PACKET_ID_AND_UPER",
            distinctStates);

        const bool semantics =
            evidence.sremFieldsOk &&
            evidence.processingDecision &&
            evidence.processingDelivered &&
            evidence.grantedDecision &&
            evidence.grantedDelivered &&
            evidence.grantedDurationOk &&
            processingEquivalent &&
            grantedEquivalent &&
            distinctStates;

        const bool security =
            evidence.sremSecurityVerified &&
            evidence.sremSspAuthorized &&
            evidence.sremTransportOk &&
            evidence.sremPipelineAccepted &&
            evidence.processingSecurityVerified &&
            evidence.processingSspAuthorized &&
            evidence.processingTransportOk &&
            evidence.grantedSecurityVerified &&
            evidence.grantedSspAuthorized &&
            evidence.grantedTransportOk;

        if (evidence.firstResponseLatencyOk)
        {
            std::cout << "SSEM_FIRST_RESPONSE_LATENCY_US="
                      << evidence.firstResponseAtSimUs -
                             evidence.sremReceivedAtSimUs
                      << '\n';
        }
        std::cout
            << "SSEM_SYNTHETIC_E2E_SEMANTICS="
            << (semantics ? "PASS" : "FAIL") << '\n'
            << "SSEM_SYNTHETIC_E2E_SECURITY="
            << (security ? "PASS" : "FAIL") << '\n';

        if (!evidence.failure.empty())
        {
            std::cerr
                << "SSEM_SYNTHETIC_E2E_FAIL="
                << evidence.failure << '\n';
        }

        passed = passed && semantics && security &&
                 evidence.failure.empty();
    }
    catch (const std::exception& error)
    {
        TxBridgeContext::Pop();
        Simulator::Destroy();
        std::cerr << "SSEM_SYNTHETIC_E2E_FAIL="
                  << error.what() << '\n';
        return 1;
    }

    std::cout << "SSEM_SYNTHETIC_E2E="
              << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}
