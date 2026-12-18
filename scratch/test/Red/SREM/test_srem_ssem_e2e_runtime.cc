// Synthetic SREM <-> SSEM end-to-end harness.
//
// Station A signs SREM (AID 140) with a vehicle-srem credential and sends
// it over a real ns-3 802.11p channel. Station B verifies AID 140, decodes
// the request, builds a correlated SSEM status and signs it (AID 637) with
// a vehicle-ssem credential. Station A verifies AID 637, decodes the SSEM
// and correlates it back to the original SREM request.

#include "vanetza_integration/context/its_station/network/its_station_network_builder.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/srem/service/srem_service.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/ssem/correlation/srem_ssem_status_builder.h"
#include "vanetza_integration/ssem/transport/ssem_transport_policy.h"
#include "vanetza_integration/ssem/types/ssem_message.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_dcc_adapter.h"
#include "vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h"
#include "vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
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

constexpr std::uint32_t kRequesterStationId = 4711;
constexpr std::uint32_t kResponderStationId = 1;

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

struct Evidence
{
    bool sremSigned{false};
    bool sremVerified{false};
    bool sremDecoded{false};
    bool ssemBuilt{false};
    bool ssemSigned{false};
    bool ssemVerified{false};
    bool ssemDecoded{false};
    bool correlated{false};
    std::string reason;
    std::string failure;
    std::uint64_t sremPacketId{0};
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

bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

Station BuildStation(
    Ptr<YansWifiChannel> channel,
    Ipv4AddressHelper& ipv4,
    const std::string& signRun,
    const std::string& ticketPrefix,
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
    const std::string ticketDir =
        ticketPrefix == "ssem" ? "issued-tickets/rsu"
                               : "issued-tickets/srem-only";
    VehicleCredential credential(
        ticketPrefix + "-ticket-000",
        "veh0",
        0,
        (run / ticketDir / "veh0-ticket-000.cert").string(),
        (run / ticketDir / "veh0-ticket-000.pem").string());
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

    uint8_t macBytes[vanetza::MacAddress::length_bytes] = {};
    senderMac.CopyTo(macBytes);
    vanetza::MacAddress sender;
    for (std::size_t i = 0; i < vanetza::MacAddress::length_bytes; ++i)
    {
        sender.octets[i] = macBytes[i];
    }

    PacketContext context{};
    context.payload.type = PayloadType::RAW;
    context.payload.bytes = buffer;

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
        std::cerr << "SREM_SSEM_E2E_ROUTER_ERROR=" << error.what() << '\n';
    }
}

SremMessage MakeRequest(SremRequestManager& manager)
{
    SremRequestCommand command{};
    command.requestorStationId = kRequesterStationId;
    command.role = 10;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = {2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 5000;
    command.timestamp = {10000, 30000};

    const auto decision = manager.Submit(command);
    if (decision.action != SremGenerationDecision::Action::Send ||
        !decision.message)
    {
        throw std::runtime_error("SREM request manager did not generate a request");
    }
    return *decision.message;
}

SremStatusView MakeStatusView(const SsemMessage& message)
{
    SremStatusView view{};
    if (message.statuses.empty() ||
        message.statuses[0].packages.empty())
    {
        return view;
    }

    const auto& status = message.statuses[0];
    const auto& package = status.packages[0];
    view.region = status.intersection.region;
    view.intersectionId = status.intersection.id;
    view.statusSequence = status.sequenceNumber;
    view.status = static_cast<std::uint16_t>(package.status);
    view.inbound = {package.inbound.lane};
    if (package.outbound)
    {
        view.outbound = SremLaneAccess{package.outbound->lane};
    }
    if (package.estimatedArrival)
    {
        view.timestamp = SremUtcTime{
            package.estimatedArrival->minuteOfYear,
            package.estimatedArrival->dSecond};
    }
    view.durationMs = package.durationMs;

    if (package.requester)
    {
        view.requesterStationId = package.requester->stationId;
        view.requestId = package.requester->requestId;
        view.requestSequence = package.requester->sequenceNumber;
        view.role = package.requester->role;
    }
    return view;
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
                << "usage: test_srem_ssem_e2e_runtime "
                << "<vehicle-srem-run> <vehicle-ssem-run>\n";
            return 2;
        }

        const std::string sremRun = argv[1];
        const std::string ssemRun = argv[2];

        SimulationContext::ConfigureItsTime(
            CurrentItsStartTimeText(), evidence.failure);

        SremRequestManager manager;
        const SremMessage request = MakeRequest(manager);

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
            [&requester, &evidence](Ptr<Socket> socket)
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
            sremRun, "srem", ssemRun,
            kRequesterStationId, requesterRx, "srem-e2e-requester");
        Station responderStation = BuildStation(
            channel, ipv4Responder,
            ssemRun, "ssem", sremRun,
            kResponderStationId, responderRx, "srem-e2e-responder");

        requester = &requesterStation;
        responder = &responderStation;

        requesterStation.btp->SetRxHandler(
            kSsemBtpPort,
            [&evidence, &manager](const VanetzaBtpAdapter::RxData& rx)
            {
                if (rx.itsAid != kSsemItsAid)
                {
                    return;
                }
                PacketContext* ctx = RxBridgeContext::Current();
                evidence.ssemVerified =
                    ctx != nullptr &&
                    ctx->verificationPerformed &&
                    ctx->verificationSucceeded &&
                    ctx->verifiedItsAid == kSsemItsAid;
                const auto decoded = VanetzaSsemCodec::Decode(rx.payload);
                if (!decoded.success || !decoded.message)
                {
                    return;
                }
                evidence.ssemDecoded = true;
                const auto result =
                    manager.OnStatus(MakeStatusView(*decoded.message));
                evidence.correlated = result.matched;
                evidence.reason = result.reason;
            });

        responderStation.btp->SetRxHandler(
            kSremBtpPort,
            [&evidence, &request, &responderStation](
                const VanetzaBtpAdapter::RxData& rx)
            {
                if (rx.itsAid != 140)
                {
                    return;
                }
                PacketContext* ctx = RxBridgeContext::Current();
                evidence.sremVerified =
                    ctx != nullptr &&
                    ctx->verificationPerformed &&
                    ctx->verificationSucceeded &&
                    ctx->verifiedItsAid == 140;
                const auto decoded = VanetzaSremCodec::Decode(rx.payload);
                if (!decoded.success || !decoded.message)
                {
                    return;
                }
                evidence.sremDecoded = true;

                SsemMessage answer;
                std::string error;
                if (!SremSsemStatusBuilder::BuildGranted(
                        *decoded.message,
                        kResponderStationId,
                        2,
                        answer,
                        error))
                {
                    evidence.failure = "ssem_build_failed:" + error;
                    return;
                }
                evidence.ssemBuilt = true;

                const auto encoded = VanetzaSsemCodec::Encode(answer);
                if (!encoded.success || encoded.bytes.empty())
                {
                    evidence.failure = "ssem_encode_failed:" + encoded.error;
                    return;
                }

                PacketContext context{};
                context.senderNodeId =
                    responderStation.network.node->GetId();
                context.senderStationId = kResponderStationId;
                evidence.ssemSigned = responderStation.btp->SendBtpB(
                    context, MakeSsemBtpRequest(), encoded.bytes);
            });

        auto completion = std::make_shared<TxCompletion>(
            [](const TxCompletionResult&) {});

        SremTransportGateway gateway(
            [&requesterStation](
                PacketContext& context,
                const BtpTxRequest& txRequest,
                const std::vector<std::uint8_t>& payload,
                std::shared_ptr<TxCompletion> handle)
            {
                return requesterStation.btp->SendBtpB(
                    context, txRequest, payload);
            });

        Simulator::Schedule(Seconds(1.0), [&]()
        {
            auto context = std::make_shared<PacketContext>();
            context->senderNodeId =
                requesterStation.network.node->GetId();
            context->senderStationId = kRequesterStationId;
            context->packetId = 4711;
            evidence.sremPacketId = context->packetId;
            requesterStation.dcc->SynchronizeRuntimeForTransmit();
            requesterStation.router->update_position(
                requesterStation.position->position_fix());
            requesterStation.dcc->SynchronizeRuntimeScheduler();
            evidence.sremSigned = SremService::Send(
                context, request, gateway, "", completion);
        });

        Simulator::Stop(Seconds(5.0));
        Simulator::Run();
        Simulator::Destroy();
        TxBridgeContext::Pop();

        passed &= Check(evidence.sremSigned, "SREM_SIGNED_AID_140");
        passed &= Check(evidence.sremVerified, "SREM_VERIFIED_AID_140");
        passed &= Check(evidence.sremDecoded, "SREM_DECODED_OVER_CHANNEL");
        passed &= Check(evidence.ssemBuilt, "SSEM_BUILT_CORRELATED");
        passed &= Check(evidence.ssemSigned, "SSEM_SIGNED_AID_637");
        passed &= Check(evidence.ssemVerified, "SSEM_VERIFIED_AID_637");
        passed &= Check(evidence.ssemDecoded, "SSEM_DECODED_OVER_CHANNEL");
        passed &= Check(evidence.correlated, "SSEM_CORRELATED_TO_SREM");

        std::cout
            << "SREM_SSEM_E2E_SREM="
            << (evidence.sremSigned && evidence.sremVerified &&
                evidence.sremDecoded ? "PASS" : "FAIL") << '\n'
            << "SREM_SSEM_E2E_SSEM="
            << (evidence.ssemBuilt && evidence.ssemSigned &&
                evidence.ssemVerified && evidence.ssemDecoded
                    ? "PASS" : "FAIL") << '\n'
            << "SREM_SSEM_E2E_CORRELATION="
            << (evidence.correlated && evidence.reason == "granted"
                    ? "PASS" : "FAIL") << '\n';

        if (!evidence.failure.empty())
        {
            std::cerr << "SREM_SSEM_E2E_FAIL=" << evidence.failure << '\n';
        }
    }
    catch (const std::exception& error)
    {
        TxBridgeContext::Pop();
        Simulator::Destroy();
        std::cerr << "SREM_SSEM_E2E_FAIL=" << error.what() << '\n';
        return 1;
    }

    std::cout << "SREM_SSEM_E2E=" << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}
