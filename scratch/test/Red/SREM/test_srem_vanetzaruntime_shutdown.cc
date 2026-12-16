#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/station_registry/station_endpoint_registry.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/context/vehicle_factory/vehicle_factory.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/context/vehicle_security/vehicle_security_initializer/vehicle_security_initializer.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/core/packet_id_tag/packet_id_tag.h"
#include "vanetza_integration/rx/rx_callback/rx_callback.h"
#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/srem/runtime/srem_local_tx_policy.h"
#include "vanetza_integration/srem/runtime/srem_runtime.h"
#include "vanetza_integration/srem/service/srem_service.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/transport/geo_net_link.h"

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/inet-socket-address.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/packet-socket-address.h"
#include "ns3/packet.h"
#include "ns3/propagation-module.h"
#include "ns3/traffic-control-module.h"
#include "ns3/wifi-module.h"

#include <boost/date_time/posix_time/posix_time.hpp>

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

namespace
{

using namespace ns3;
namespace fs = std::filesystem;

constexpr const char* kVehicleId = "veh0";
constexpr std::uint32_t kSremAid = 140;
constexpr std::uint16_t kSremPort = 2007;

struct TestState
{
    unsigned failures{0};

    void Check(bool condition, const char* label)
    {
        std::cout << (condition ? "PASS " : "FAIL ") << label << '\n';
        if (!condition)
        {
            ++failures;
        }
    }
};

struct ObserverCapture
{
    std::uint64_t expectedPacketId{0};
    unsigned frames{0};
    unsigned matchingFrames{0};
    unsigned matchingGeoNetFrames{0};
    bool matchingSourceMac{false};
    bool matchingPacketSocketAddress{false};
    bool matchingEtherType{false};
    bool matchingNoUdpAddress{false};
    Mac48Address expectedSourceMac;
};

ObserverCapture* g_observerCapture = nullptr;

void
ReceiveObserver(Ptr<Socket> socket)
{
    if (socket == nullptr || g_observerCapture == nullptr)
    {
        return;
    }

    Ptr<Packet> packet;
    Address from;

    while ((packet = socket->RecvFrom(from)) != nullptr)
    {
        ++g_observerCapture->frames;

        PacketIdTag packetIdTag;
        if (!packet->PeekPacketTag(packetIdTag) ||
            packetIdTag.GetPacketId() != g_observerCapture->expectedPacketId)
        {
            continue;
        }

        ++g_observerCapture->matchingFrames;
        g_observerCapture->matchingNoUdpAddress =
            !InetSocketAddress::IsMatchingType(from);
        g_observerCapture->matchingPacketSocketAddress =
            PacketSocketAddress::IsMatchingType(from);

        if (!g_observerCapture->matchingPacketSocketAddress)
        {
            continue;
        }

        const PacketSocketAddress packetAddress =
            PacketSocketAddress::ConvertFrom(from);
        g_observerCapture->matchingEtherType =
            packetAddress.GetProtocol() == kGeoNetEtherType;

        const Address physical = packetAddress.GetPhysicalAddress();
        if (Mac48Address::IsMatchingType(physical))
        {
            g_observerCapture->matchingSourceMac =
                Mac48Address::ConvertFrom(physical) ==
                g_observerCapture->expectedSourceMac;
        }

        if (g_observerCapture->matchingEtherType)
        {
            ++g_observerCapture->matchingGeoNetFrames;
        }
    }
}

struct ObserverLink
{
    Ptr<Node> node;
    Ptr<Socket> socket;
};

ObserverLink
BuildObserver(
    Ptr<YansWifiChannel> channel,
    ObserverCapture& capture,
    double xPosition)
{
    ObserverLink observer;
    observer.node = CreateObject<Node>();

    MobilityHelper mobility;
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(observer.node);
    observer.node->GetObject<MobilityModel>()->SetPosition(
        Vector(xPosition, 0.0, 0.0));

    InternetStackHelper internet;
    internet.Install(observer.node);

    YansWifiPhyHelper phy;
    phy.SetChannel(channel);

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211p);
    wifi.SetRemoteStationManager(
        "ns3::ConstantRateWifiManager",
        "DataMode", StringValue("OfdmRate6MbpsBW10MHz"),
        "ControlMode", StringValue("OfdmRate6MbpsBW10MHz"));

    WifiMacHelper mac;
    mac.SetType("ns3::AdhocWifiMac");

    const NetDeviceContainer devices =
        wifi.Install(phy, mac, observer.node);

    TrafficControlHelper trafficControl;
    trafficControl.SetRootQueueDisc("ns3::PfifoFastQueueDisc");
    trafficControl.Install(devices);

    g_observerCapture = &capture;
    observer.socket = CreateGeoNetLinkSocket(
        observer.node,
        MakeCallback(&ReceiveObserver));

    return observer;
}

std::string
CurrentUtcItsStartTime()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t value =
        std::chrono::system_clock::to_time_t(now);

    std::tm utc{};
    if (gmtime_r(&value, &utc) == nullptr)
    {
        throw std::runtime_error("Unable to obtain UTC clock");
    }

    std::ostringstream output;
    output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S");
    return output.str();
}

SremRequestCommand
MakeCommand(std::uint32_t stationId)
{
    SremRequestCommand command{};
    command.requestorStationId = stationId;
    command.role = 10;
    command.vehicleType = 5;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = SremLaneAccess{2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 8000;
    command.timestamp = {100, 1000};
    return command;
}

bool
ValidDecision(const SremGenerationDecision& decision)
{
    return decision.action == SremGenerationDecision::Action::Send &&
           decision.message.has_value() &&
           decision.message->sequenceNumber.has_value() &&
           decision.message->requests.has_value() &&
           decision.message->requests->size() == 1;
}

SremRequestKey
MakeKey(const SremMessage& message)
{
    const auto& package = message.requests->front();
    return {
        message.requestor.stationId,
        package.intersection.region,
        package.intersection.id,
        package.requestId
    };
}

bool
ConfigureSimulation(
    const fs::path& pkiRun,
    const fs::path& mappingFile,
    TestState& test)
{
    std::string error;
    const bool configured =
        VehicleSecurityInitializer::ConfigureVehiclePki(
            pkiRun.string(),
            mappingFile.string(),
            error);

    test.Check(configured, "STRICT_VEHICLE_PKI_CONFIGURED");
    if (!configured)
    {
        std::cerr << "PKI_CONFIGURATION_ERROR=" << error << '\n';
        return false;
    }

    SimulationContext::simulationStep = 0;
    SimulationContext::vehiclePkiRunDirectory = pkiRun.string();
    SimulationContext::vehicleRevocationDirectory =
        (pkiRun / "revocation").string();
    SimulationContext::cpmPkiDirectory.clear();

    std::string itsTimeError;
    const bool timeConfigured = SimulationContext::ConfigureItsTime(
        CurrentUtcItsStartTime(),
        itsTimeError);
    test.Check(timeConfigured, "ITS_CLOCK_CONFIGURED");
    if (!timeConfigured)
    {
        std::cerr << "ITS_TIME_ERROR=" << itsTimeError << '\n';
        return false;
    }

    SimulationContext::sumoProjection =
        SumoUtmWgs84ProjectionConfig{
            29,
            true,
            -547287.910,
            -4586124.550
        };

    return true;
}

bool
RunScenario(
    const fs::path& pkiRun,
    const fs::path& mappingFile,
    const std::string& scenario)
{
    TestState test;
    const bool shutdownBeforeRun = scenario == "shutdown";

    std::cout << "===== SREM VANETZA RUNTIME "
              << (shutdownBeforeRun ? "SHUTDOWN" : "CONTROL")
              << " =====\n";

    TxBridgeContext::Pop();
    PacketIdManager::Instance().Reset();

    Ptr<Node> vehicleNode;
    Ptr<YansWifiChannel> channel;
    ObserverLink observer;
    ObserverCapture observerCapture;
    VehicleState* vehicle = nullptr;
    std::unique_ptr<SremRequestManager> manager;
    std::unique_ptr<SremTransportGateway> gateway;
    std::unique_ptr<SremRuntime> sremRuntime;

    unsigned terminalCalls = 0;
    SremLocalTxResult terminalResult{};
    unsigned retryScheduleCalls = 0;
    bool gatewayCalled = false;
    bool prepareTxSucceeded = false;
    bool routerAccepted = false;
    bool bridgeEmptyAfterSubmit = false;
    std::shared_ptr<PacketContext> transmittedContext;
    std::shared_ptr<TxCompletion> attemptCompletion;

    bool setupOk = false;

    try
    {
        if (!ConfigureSimulation(pkiRun, mappingFile, test))
        {
            throw std::runtime_error("simulation configuration failed");
        }

        YansWifiChannelHelper channelHelper;
        channelHelper.SetPropagationDelay(
            "ns3::ConstantSpeedPropagationDelayModel");
        channelHelper.AddPropagationLoss(
            "ns3::LogDistancePropagationLossModel",
            "Exponent", DoubleValue(2.7),
            "ReferenceDistance", DoubleValue(1.0));
        channel = channelHelper.Create();

        Ipv4AddressHelper ipv4;
        ipv4.SetBase("10.0.0.0", "255.255.255.0");

        VehicleFactory::Initialize(
            channel,
            ipv4,
            MakeCallback(&RxCallback::Receive));

        vehicleNode = VehicleFactory::CreateVehicle(kVehicleId);
        vehicle = VehicleRegistry::Instance().GetByVehId(kVehicleId);

        const bool vehicleCreated =
            vehicleNode != nullptr &&
            vehicle != nullptr &&
            vehicle->node == vehicleNode;
        test.Check(vehicleCreated, "VEHICLE_FACTORY_CREATED_VEH0");
        if (!vehicleCreated)
        {
            throw std::runtime_error("VehicleFactory failed to create veh0");
        }

        const VehicleCredential* activeCredential =
            vehicle->security.credentialPool.GetActiveCredential();
        const bool credentialValid =
            activeCredential != nullptr &&
            activeCredential->vehicleId == kVehicleId &&
            activeCredential->sequence == 0 &&
            activeCredential->certFile.find(
                "/issued-tickets/srem-only/veh0-ticket-000.cert") !=
                std::string::npos &&
            activeCredential->keyFile.find(
                "/issued-tickets/srem-only/veh0-ticket-000.pem") !=
                std::string::npos &&
            vehicle->security.privateKey != nullptr &&
            vehicle->security.certificate != nullptr;
        test.Check(credentialValid, "VEHICLE_FACTORY_ACTIVE_SREM_CREDENTIAL");
        const bool runtimeInitialized =
            vehicle->runtime != nullptr && vehicle->runtime->IsInitialized();
        if (!runtimeInitialized)
        {
            throw std::runtime_error(
                "VehicleFactory did not initialize VanetzaRuntime");
        }
        test.Check(
            runtimeInitialized,
            "VEHICLE_FACTORY_VANETZA_RUNTIME_INITIALIZED");
        test.Check(
            vehicle->identity.stationId != 0 &&
                vehicle->identity.nodeId == vehicleNode->GetId() &&
                vehicle->linkMacInitialized,
            "VEHICLE_IDENTITY_AND_LINK_MAC_AUTHORITATIVE");

        vehicle->mobility.position = Vector(0.0, 0.0, 0.0);
        Ptr<ConstantVelocityMobilityModel> vehicleMobility =
            vehicleNode->GetObject<ConstantVelocityMobilityModel>();
        if (vehicleMobility != nullptr)
        {
            vehicleMobility->SetPosition(Vector(0.0, 0.0, 0.0));
        }

        observer = BuildObserver(channel, observerCapture, 10.0);
        test.Check(observer.node != nullptr, "OBSERVER_NODE_CREATED");
        test.Check(observer.socket != nullptr, "OBSERVER_PACKET_SOCKET_CREATED");
        observerCapture.expectedSourceMac = vehicle->linkMac;

        SremTimingPolicy timing{};
        manager = std::make_unique<SremRequestManager>(timing);
        manager->Tick(SremTimestamp{0});

        const SremGenerationDecision initial =
            manager->Submit(MakeCommand(vehicle->identity.stationId));
        test.Check(ValidDecision(initial), "SREM_INITIAL_REQUEST_RESERVED");
        if (!ValidDecision(initial))
        {
            throw std::runtime_error("SREM manager did not create an initial transmission");
        }

        const SremRequestKey key = MakeKey(*initial.message);
        const std::uint8_t protocolSequence =
            *initial.message->sequenceNumber;

        gateway = std::make_unique<SremTransportGateway>(
            [&](PacketContext& context,
                const BtpTxRequest& request,
                const std::vector<std::uint8_t>& payload,
                std::shared_ptr<TxCompletion> completion)
            {
                gatewayCalled = true;
                attemptCompletion = std::move(completion);
                prepareTxSucceeded =
                    vehicle->runtime && vehicle->runtime->PrepareTx();
                if (!prepareTxSucceeded)
                {
                    return false;
                }

                routerAccepted = vehicle->runtime->SendBtpB(
                    context,
                    request,
                    payload);
                return routerAccepted;
            });

        sremRuntime = std::make_unique<SremRuntime>(
            *manager,
            SremLocalTxPolicy{
                1,
                std::chrono::microseconds{0}
            },
            [&](const SremRequestKey&,
                const SremMessage&,
                std::uint32_t)
            {
                auto context = std::make_shared<PacketContext>();
                context->senderVehId = vehicle->identity.vehId;
                context->senderNodeId = vehicle->identity.nodeId;
                context->senderStationId = vehicle->identity.stationId;
                context->simulationStep =
                    static_cast<std::int64_t>(SimulationContext::simulationStep);
                transmittedContext = context;
                return context;
            },
            [&](const std::shared_ptr<PacketContext>& context,
                const SremMessage& message,
                const std::shared_ptr<TxCompletion>& completion)
            {
                return SremService::Send(
                    context,
                    message,
                    *gateway,
                    "",
                    completion);
            },
            [&](std::chrono::microseconds, SremRuntime::Task)
            {
                ++retryScheduleCalls;
            },
            []()
            {
                return SremTimestamp{
                    Simulator::Now().GetMicroSeconds()
                };
            });

        const bool dispatched = sremRuntime->Dispatch(
            key,
            *initial.message,
            SremTransmissionAction::Kind::Initial,
            [&](const SremLocalTxResult& result)
            {
                ++terminalCalls;
                terminalResult = result;
            });

        test.Check(dispatched, "SREM_RUNTIME_DISPATCH_ACCEPTED");
        test.Check(gatewayCalled, "SREM_SERVICE_REACHED_TRANSPORT_GATEWAY");
        test.Check(prepareTxSucceeded, "VANETZA_RUNTIME_PREPARE_TX_SUCCEEDED");
        test.Check(routerAccepted, "VANETZA_BTP_ROUTER_ACCEPTED");

        const TxBridgeBinding remainingBinding =
            TxBridgeContext::CurrentBinding();
        bridgeEmptyAfterSubmit =
            !remainingBinding.context && !remainingBinding.completion;
        test.Check(bridgeEmptyAfterSubmit, "DCC_CONSUMED_TX_BRIDGE_BINDING");

        test.Check(
            transmittedContext != nullptr &&
                transmittedContext->senderStationId == vehicle->identity.stationId &&
                transmittedContext->hasTxBtpMetadata &&
                transmittedContext->txBtpDestinationPort == kSremPort &&
                transmittedContext->txItsAid == kSremAid &&
                transmittedContext->txGnTransportType == "SHB" &&
                !transmittedContext->signerCertificateIdHex.empty(),
            "SREM_SIGNED_AID140_BTP2007_SHB_METADATA");

        const bool completionPending =
            attemptCompletion != nullptr && !attemptCompletion->IsCompleted();
        if (!completionPending)
        {
            throw std::runtime_error(
                "TxCompletion is missing or not pending before Simulator::Run");
        }
        test.Check(
            completionPending,
            "TX_COMPLETION_PENDING_BEFORE_SIMULATOR_RUN");
        test.Check(
            manager->HasPendingTransmission(
                key,
                SremTransmissionAction::Kind::Initial,
                protocolSequence),
            "SREM_MANAGER_RESERVATION_PENDING_BEFORE_TERMINAL_TX");
        test.Check(terminalCalls == 0, "SREM_TERMINAL_CALLBACK_NOT_YET_CALLED");
        test.Check(retryScheduleCalls == 0, "NO_LOCAL_RETRY_SCHEDULED");

        if (transmittedContext == nullptr || transmittedContext->packetId == 0)
        {
            throw std::runtime_error("SremRuntime did not assign a packet ID");
        }
        observerCapture.expectedPacketId = transmittedContext->packetId;
        std::cout << "SREM_TEST_PACKET_ID="
                  << observerCapture.expectedPacketId << '\n';
        std::cout << "SREM_TEST_VEHICLE_NODE_ID="
                  << vehicle->identity.nodeId << '\n';
        std::cout << "SREM_TEST_STATION_ID="
                  << vehicle->identity.stationId << '\n';

        setupOk = true;

        if (shutdownBeforeRun)
        {
            vehicle->runtime->Shutdown();
            test.Check(
                !vehicle->runtime->IsInitialized(),
                "VANETZA_RUNTIME_SHUTDOWN_COMPLETED");
            test.Check(
                attemptCompletion->IsCompleted(),
                "TX_COMPLETION_RESOLVED_DURING_RUNTIME_SHUTDOWN");
            test.Check(
                terminalCalls == 1 && !terminalResult.success &&
                    terminalResult.attempts == 1,
                "SREM_TERMINAL_FAILURE_CALLBACK_EXACTLY_ONCE");
            test.Check(
                terminalResult.reason == "dcc_adapter_shutdown" ||
                    terminalResult.reason == "access_adapter_shutdown",
                "SREM_TERMINAL_FAILURE_HAS_ADAPTER_SHUTDOWN_REASON");
            test.Check(
                !manager->HasPendingTransmission(
                    key,
                    SremTransmissionAction::Kind::Initial,
                    protocolSequence),
                "SREM_MANAGER_RESERVATION_CONSUMED_ON_SHUTDOWN");
            test.Check(
                retryScheduleCalls == 0,
                "SHUTDOWN_DID_NOT_SCHEDULE_LOCAL_RETRY");
        }

        Simulator::Stop(Seconds(1.5));
        Simulator::Run();

        if (!shutdownBeforeRun)
        {
            test.Check(
                attemptCompletion->IsCompleted(),
                "CONTROL_TX_COMPLETION_RESOLVED");
            test.Check(
                terminalCalls == 1 && terminalResult.success &&
                    terminalResult.attempts == 1 &&
                    terminalResult.reason == "TX_COMPLETE",
                "CONTROL_SREM_TERMINAL_SUCCESS_EXACTLY_ONCE");
            test.Check(
                !manager->HasPendingTransmission(
                    key,
                    SremTransmissionAction::Kind::Initial,
                    protocolSequence),
                "CONTROL_SREM_MANAGER_RESERVATION_CONSUMED");
            test.Check(
                observerCapture.matchingFrames == 1 &&
                    observerCapture.matchingGeoNetFrames == 1 &&
                    observerCapture.matchingPacketSocketAddress &&
                    observerCapture.matchingNoUdpAddress &&
                    observerCapture.matchingEtherType &&
                    observerCapture.matchingSourceMac,
                "CONTROL_OBSERVER_RECEIVED_MATCHING_GEONET_FRAME");
            test.Check(
                transmittedContext->pipelineStage == PipelineStage::TX_COMPLETE &&
                    transmittedContext->pipelineResult == PipelineResult::OK,
                "CONTROL_PACKET_CONTEXT_TX_COMPLETE_OK");
            test.Check(
                retryScheduleCalls == 0,
                "CONTROL_NO_LOCAL_RETRY_SCHEDULED");

            vehicle->runtime->Shutdown();
            test.Check(
                !vehicle->runtime->IsInitialized(),
                "CONTROL_RUNTIME_CLEANLY_SHUT_DOWN_AFTER_TX");
        }
        else
        {
            test.Check(
                observerCapture.frames == 0 &&
                    observerCapture.matchingFrames == 0 &&
                    observerCapture.matchingGeoNetFrames == 0,
                "SHUTDOWN_OBSERVER_SAW_NO_LATE_FRAME");
            test.Check(
                terminalCalls == 1 && !terminalResult.success,
                "SHUTDOWN_TERMINAL_RESULT_REMAINS_SINGLE_FAILURE");
            test.Check(
                !manager->HasPendingTransmission(
                    key,
                    SremTransmissionAction::Kind::Initial,
                    protocolSequence),
                "SHUTDOWN_MANAGER_RESERVATION_STAYS_CONSUMED");
        }

        test.Check(
            observerCapture.matchingFrames <= 1,
            "NO_DUPLICATE_TARGET_SREM_FRAME");

        std::cout << "SREM_OBSERVER_FRAMES="
                  << observerCapture.frames << '\n';
        std::cout << "SREM_OBSERVER_MATCHING_FRAMES="
                  << observerCapture.matchingFrames << '\n';
        std::cout << "SREM_TERMINAL_CALLS=" << terminalCalls << '\n';
        std::cout << "SREM_TERMINAL_SUCCESS="
                  << (terminalCalls == 1 && terminalResult.success ? 1 : 0)
                  << '\n';
        std::cout << "SREM_TERMINAL_REASON="
                  << terminalResult.reason << '\n';
    }
    catch (const std::exception& error)
    {
        std::cerr << "SREM_RUNTIME_SHUTDOWN_EXCEPTION="
                  << error.what() << '\n';
        ++test.failures;
    }

    if (sremRuntime)
    {
        sremRuntime->Shutdown();
        sremRuntime.reset();
    }
    gateway.reset();
    manager.reset();

    if (vehicle != nullptr && vehicle->runtime)
    {
        vehicle->runtime->Shutdown();
    }

    if (vehicle != nullptr && vehicle->socket)
    {
        vehicle->socket->Close();
    }
    if (observer.socket != nullptr)
    {
        observer.socket->Close();
    }

    TxBridgeContext::Pop();
    VehicleRegistry::Instance().Clear();
    StationEndpointRegistry::Instance().Clear();

    std::string disablePkiError;
    const bool pkiDisabled =
        VehicleSecurityInitializer::ConfigureVehiclePki(
            "", "", disablePkiError);
    test.Check(pkiDisabled, "STRICT_VEHICLE_PKI_CONFIGURATION_CLEARED");

    SimulationContext::ClearItsTime();
    SimulationContext::sumoProjection.reset();
    SimulationContext::vehiclePkiRunDirectory.clear();
    SimulationContext::vehicleRevocationDirectory.clear();
    SimulationContext::simulationStep = 0;

    g_observerCapture = nullptr;
    observer.socket = nullptr;
    observer.node = nullptr;
    vehicleNode = nullptr;
    channel = nullptr;
    Simulator::Destroy();

    const bool passed = setupOk && test.failures == 0;
    std::cout << (shutdownBeforeRun
        ? "SREM_VANETZA_RUNTIME_SHUTDOWN="
        : "SREM_VANETZA_RUNTIME_CONTROL=")
              << (passed ? "PASS" : "FAIL") << '\n';
    std::cout << "SREM_VANETZA_RUNTIME_TEST_FAILURES="
              << test.failures << '\n';
    return passed;
}

} // namespace

int
main(int argc, char** argv)
{
    using namespace ns3;

    if (argc != 4)
    {
        std::cerr
            << "usage: test_srem_vanetzaruntime_shutdown "
            << "<vehicle-srem-run> <credential-map.tsv> <control|shutdown>\n";
        return 2;
    }

    try
    {
        const fs::path pkiRun(argv[1]);
        const fs::path mappingFile(argv[2]);
        const std::string scenario(argv[3]);

        if (scenario != "control" && scenario != "shutdown")
        {
            std::cerr << "invalid scenario: " << scenario << '\n';
            return 2;
        }

        return RunScenario(pkiRun, mappingFile, scenario) ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        TxBridgeContext::Pop();
        Simulator::Destroy();
        std::cerr << "SREM_VANETZA_RUNTIME_FATAL=" << error.what() << '\n';
        return 1;
    }
}
