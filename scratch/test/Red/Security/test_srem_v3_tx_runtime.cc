#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/context/vehicle_security/active_credential_provider.h"
#include "vanetza_integration/context/vehicle_security/file_credential_material_resolver.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/srem/service/srem_service.h"
#include "vanetza_integration/srem/transport/srem_transport_gateway.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.h"
#include "vanetza_integration/wrappers/vanetza/access/ns3_dcc_adapter.h"
#include "vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.h"
#include "vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boost/date_time/posix_time/posix_time.hpp>

#include <vanetza/common/clock.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/geonet/address.hpp>
#include <vanetza/geonet/mib.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/net/mac_address.hpp>
#include <vanetza/security/delegating_security_entity.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>
#include <vanetza/units/time.hpp>

#include "ns3/core-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/propagation-module.h"
#include "ns3/wifi-module.h"

#include "vanetza_integration/context/its_station/network/its_station_network_builder.h"

namespace fs = std::filesystem;

namespace
{

using namespace ns3;

constexpr std::uint32_t kSremAid = 140;
constexpr std::uint16_t kSremPort = 2007;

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

struct ScenarioObservation
{
    bool serviceAccepted{false};
    bool gatewayCalled{false};
    bool callbackContextMatches{false};
    bool callbackCompletionMatches{false};
    bool bridgePublishedAtGateway{false};
    bool bridgeEmptyAfterSubmit{false};
    bool routerAccepted{false};

    unsigned completionCalls{0};
    TxCompletionResult completionResult{};

    std::shared_ptr<PacketContext> context;
    std::shared_ptr<TxCompletion> completion;
};

bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

vanetza::Clock::time_point CurrentItsTime()
{
    return vanetza::Clock::at(
        boost::posix_time::microsec_clock::universal_time());
}

SremMessage MakeSremMessage(std::uint32_t stationId)
{
    SremMessage message;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = 7;

    message.requestor.stationId = stationId;
    message.requestor.role = 2;
    message.requestor.vehicleType = 5;
    message.requestor.name = "srem-tx-test";
    message.requestor.routeName = "srem-e2e-route";

    SremRequestPackage request;
    request.intersection.id = 321;
    request.requestId = 42;
    request.requestType = SremRequestType::PriorityRequest;
    request.inbound.lane = 3;
    request.outbound = SremLaneAccess{7};

    SremUtcTime arrival;
    arrival.minuteOfYear = 12346;
    arrival.dSecond = 12;
    request.estimatedArrival = arrival;
    request.durationMs = 1500;

    message.requests = std::vector<SremRequestPackage>{request};
    return message;
}

void ConfigureMib(
    vanetza::geonet::MIB& mib,
    std::uint32_t stationId)
{
    const vanetza::MacAddress localMac{
        0x02,
        0x00,
        0x00,
        0x00,
        0x00,
        static_cast<std::uint8_t>(stationId & 0xff)
    };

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

ScenarioObservation RunScenario(
    const fs::path& pkiRun,
    bool accessSocketAvailable,
    std::uint32_t stationId,
    std::uint64_t packetId)
{
    ScenarioObservation observation;
    TxBridgeContext::Pop();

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

        Callback<void, Ptr<Socket>> rxCallback;

        ItsStationNetworkConfig networkConfig{};
        networkConfig.initialPosition = Vector(0.0, 0.0, 0.0);
        networkConfig.phyAuditRole = PhyAuditRole::Vru;
        networkConfig.mobilityInstaller = [](Ptr<Node> node)
        {
            MobilityHelper mobility;
            mobility.SetMobilityModel(
                "ns3::ConstantPositionMobilityModel");
            mobility.Install(node);
        };

        const ItsStationNetworkResources resources =
            ItsStationNetworkBuilder::Build(
                channel,
                ipv4,
                rxCallback,
                networkConfig);

        {
            const auto itsStartTime = CurrentItsTime();
            vanetza::ManualRuntime runtime(itsStartTime);

            vanetza::PositionFix fix{};
            fix.timestamp = itsStartTime;
            fix.latitude =
                vanetza::units::GeoAngle::from_value(38.7223);
            fix.longitude =
                vanetza::units::GeoAngle::from_value(-9.1393);
            fix.confidence.semi_major =
                vanetza::units::Length::from_value(5.0);
            fix.confidence.semi_minor =
                vanetza::units::Length::from_value(5.0);
            fix.confidence.orientation =
                vanetza::units::TrueNorth::from_value(0.0);

            vanetza::StoredPositionProvider position;
            position.position_fix(fix);

            VehicleCredential credential(
                "srem-ticket-000",
                "veh0",
                0,
                (pkiRun /
                 "issued-tickets/srem-only/veh0-ticket-000.cert").string(),
                (pkiRun /
                 "issued-tickets/srem-only/veh0-ticket-000.pem").string());

            SingleCredentialProvider credentialProvider(
                std::move(credential));
            FileCredentialMaterialResolver materialResolver;

            auto signService =
                std::make_unique<DenmV3SignService>(
                    runtime,
                    position,
                    stationId,
                    credentialProvider,
                    materialResolver,
                    pkiRun.string());

            auto verifyService =
                std::make_unique<V2xV3VerifyService>(
                    runtime,
                    position,
                    pkiRun.string(),
                    "",
                    "",
                    "",
                    (pkiRun / "revocation").string(),
                    "",
                    "",
                    "");

            vanetza::security::DelegatingSecurityEntity securityEntity(
                std::move(signService),
                std::move(verifyService));

            vanetza::geonet::MIB mib;
            ConfigureMib(mib, stationId);

            vanetza::geonet::Router router(runtime, mib);
            router.set_address(mib.itsGnLocalGnAddr);
            router.set_security_entity(&securityEntity);
            router.update_position(position.position_fix());

            router.packet_dropped =
                [](vanetza::geonet::Router::PacketDropReason reason)
                {
                    NS_LOG_UNCOND(
                        "[SREM_TX_ROUTER_DROP] reason="
                        << static_cast<int>(reason));
                };

            Ptr<Socket> accessSocket =
                accessSocketAvailable ? resources.socket : nullptr;

            Ns3AccessAdapter access(
                resources.node,
                accessSocket,
                mib,
                router);

            Ns3DccAdapter dcc(
                access,
                runtime,
                itsStartTime,
                "srem-v3-tx-test",
                resources.node->GetId(),
                stationId,
                "srem");

            router.set_access_interface(&dcc);

            VanetzaBtpAdapter btp(router, mib);

            auto context = std::make_shared<PacketContext>();
            context->packetId = packetId;
            context->senderNodeId = resources.node->GetId();
            context->senderStationId = stationId;
            context->simulationStep = 1;

            auto completion = std::make_shared<TxCompletion>(
                [&observation](const TxCompletionResult& result)
                {
                    ++observation.completionCalls;
                    observation.completionResult = result;
                });

            observation.context = context;
            observation.completion = completion;

            const SremMessage message =
                MakeSremMessage(stationId);

            SremTransportGateway gateway(
                [&observation, &context, &completion, &btp](
                    PacketContext& receivedContext,
                    const BtpTxRequest& request,
                    const std::vector<std::uint8_t>& payload,
                    std::shared_ptr<TxCompletion> receivedCompletion)
                {
                    observation.gatewayCalled = true;

                    observation.callbackContextMatches =
                        &receivedContext == context.get();

                    observation.callbackCompletionMatches =
                        receivedCompletion == completion;

                    const TxBridgeBinding binding =
                        TxBridgeContext::CurrentBinding();

                    observation.bridgePublishedAtGateway =
                        binding.context == context &&
                        binding.completion == completion;

                    // SremService already published the bridge. Do not Push
                    // again here: BTP -> Router -> DCC must consume that pair.
                    const bool accepted = btp.SendBtpB(
                        receivedContext,
                        request,
                        payload);

                    observation.routerAccepted = accepted;
                    return accepted;
                });

            context->simulationTime =
                Simulator::Now().GetSeconds();
            context->timestamp = static_cast<std::uint64_t>(
                Simulator::Now().GetMicroSeconds());

            // Match the established production order:
            // synchronize ITS clock before refreshing Router position.
            dcc.SynchronizeRuntimeForTransmit();
            router.update_position(position.position_fix());

            observation.serviceAccepted = SremService::Send(
                context,
                message,
                gateway,
                "",
                completion);

            const TxBridgeBinding remaining =
                TxBridgeContext::CurrentBinding();

            observation.bridgeEmptyAfterSubmit =
                !remaining.context && !remaining.completion;

            dcc.SynchronizeRuntimeScheduler();

            // Allow DCC timers and the deferred Access SendTo event to run.
            Simulator::Stop(Seconds(1.5));
            Simulator::Run();
        }
    }

    // Destruction drains any genuinely pending DCC bindings. The callback
    // remains observable because ScenarioObservation owns the completion.
    Simulator::Destroy();
    TxBridgeContext::Pop();

    return observation;
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        if (argc != 3)
        {
            std::cerr
                << "usage: test_srem_v3_tx_runtime "
                << "<success-vehicle-srem-run> "
                << "<failure-vehicle-srem-run>\n";
            return 2;
        }

        bool passed = true;

        std::cout
            << "===== SREM V3 REAL DCC + ACCESS TX =====\n";

        const ScenarioObservation success = RunScenario(
            fs::path(argv[1]),
            true,
            9018,
            140801);

        passed &= Check(
            success.serviceAccepted,
            "SREM_TX_SUCCESS_SERVICE_ACCEPTED");
        passed &= Check(
            success.gatewayCalled &&
                success.callbackContextMatches &&
                success.callbackCompletionMatches,
            "SREM_TX_SUCCESS_GATEWAY_TRANSACTION_MATCHED");
        passed &= Check(
            success.bridgePublishedAtGateway,
            "SREM_TX_SUCCESS_BRIDGE_PUBLISHED_BY_SERVICE");
        passed &= Check(
            success.routerAccepted,
            "SREM_TX_SUCCESS_ROUTER_ACCEPTED");
        passed &= Check(
            success.bridgeEmptyAfterSubmit,
            "SREM_TX_SUCCESS_DCC_CONSUMED_BRIDGE");
        passed &= Check(
            success.context &&
                !success.context->signerCertificateIdHex.empty(),
            "SREM_TX_SUCCESS_SIGNER_CERTIFICATE_PUBLISHED");
        passed &= Check(
            success.context &&
                success.context->hasTxBtpMetadata &&
                success.context->txBtpDestinationPort == kSremPort &&
                success.context->txItsAid == kSremAid &&
                success.context->txGnTransportType == "SHB",
            "SREM_TX_SUCCESS_BTP_METADATA_PRESERVED");
        passed &= Check(
            success.completion &&
                success.completion->IsCompleted(),
            "SREM_TX_SUCCESS_TERMINAL_COMPLETION");
        passed &= Check(
            success.completionCalls == 1 &&
                success.completionResult.status ==
                    TxCompletionStatus::Success &&
                success.completionResult.reason == "TX_COMPLETE",
            "SREM_TX_SUCCESS_COMPLETES_EXACTLY_ONCE");
        passed &= Check(
            success.context &&
                success.context->pipelineStage ==
                    PipelineStage::TX_COMPLETE &&
                success.context->pipelineResult ==
                    PipelineResult::OK &&
                success.context->reason == "SendTo OK",
            "SREM_TX_SUCCESS_PACKET_CONTEXT_TX_COMPLETE");

        std::cout
            << "SREM_V3_TX_SUCCESS="
            << (success.serviceAccepted &&
                success.routerAccepted &&
                success.context &&
                !success.context->signerCertificateIdHex.empty() &&
                success.completion &&
                success.completion->IsCompleted() &&
                success.completionCalls == 1 &&
                success.completionResult.status ==
                    TxCompletionStatus::Success &&
                success.completionResult.reason == "TX_COMPLETE" &&
                success.context->pipelineStage ==
                    PipelineStage::TX_COMPLETE &&
                success.context->pipelineResult == PipelineResult::OK
                    ? "PASS" : "FAIL")
            << '\n';

        std::cout
            << "\n===== SREM V3 ACCESS SOCKET FAILURE =====\n";

        const ScenarioObservation failure = RunScenario(
            fs::path(argv[2]),
            false,
            9019,
            140802);

        passed &= Check(
            failure.serviceAccepted && failure.routerAccepted,
            "SREM_TX_FAILURE_ROUTER_ACCEPTED_BEFORE_ACCESS_FAILURE");
        passed &= Check(
            failure.bridgePublishedAtGateway &&
                failure.bridgeEmptyAfterSubmit,
            "SREM_TX_FAILURE_DCC_CONSUMED_BRIDGE");
        passed &= Check(
            failure.context &&
                !failure.context->signerCertificateIdHex.empty(),
            "SREM_TX_FAILURE_SIGNER_CERTIFICATE_PUBLISHED");
        passed &= Check(
            failure.completion &&
                failure.completion->IsCompleted(),
            "SREM_TX_FAILURE_TERMINAL_COMPLETION");
        passed &= Check(
            failure.completionCalls == 1 &&
                failure.completionResult.status ==
                    TxCompletionStatus::Failure &&
                failure.completionResult.reason == "socket_unavailable",
            "SREM_TX_FAILURE_COMPLETES_EXACTLY_ONCE");
        passed &= Check(
            failure.context &&
                failure.context->pipelineStage ==
                    PipelineStage::ACCESS_TX &&
                failure.context->pipelineResult ==
                    PipelineResult::FAIL &&
                failure.context->reason == "socket_unavailable",
            "SREM_TX_FAILURE_PACKET_CONTEXT_MARKED");

        std::cout
            << "SREM_V3_TX_SOCKET_FAILURE="
            << (failure.serviceAccepted &&
                failure.routerAccepted &&
                failure.context &&
                !failure.context->signerCertificateIdHex.empty() &&
                failure.completion &&
                failure.completion->IsCompleted() &&
                failure.completionCalls == 1 &&
                failure.completionResult.status ==
                    TxCompletionStatus::Failure &&
                failure.completionResult.reason == "socket_unavailable" &&
                failure.context->pipelineStage == PipelineStage::ACCESS_TX &&
                failure.context->pipelineResult == PipelineResult::FAIL
                    ? "PASS" : "FAIL")
            << '\n';

        if (!passed)
        {
            std::cout << "SREM_V3_TX_E2E=FAIL\n";
            return 1;
        }

        std::cout << "SREM_V3_TX_E2E=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        TxBridgeContext::Pop();
        Simulator::Destroy();

        std::cerr
            << "SREM_V3_TX_E2E=FAIL ERROR="
            << error.what()
            << '\n';
        return 1;
    }
}
