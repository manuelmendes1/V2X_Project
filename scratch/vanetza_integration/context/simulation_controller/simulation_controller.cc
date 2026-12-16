#include <string>
#include <cmath>
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/context/sumo_vehicle_lifecycle_registry/sumo_vehicle_lifecycle_registry.h"
#include "vanetza_integration/context/sumo_person_vru_subject_synchronizer/sumo_person_vru_subject_synchronizer.h"
#include "vanetza_integration/vru/role/types/vru_role_types.h"
#include "vanetza_integration/cpm/types/cpm_message.h"
#include "simulation_controller.h"
#include "vanetza_integration/cpm/perception/cpm_vehicle_perception_source.h"
#include "vanetza_integration/cpm/emitter/cpm_emitter_endpoint.h"
#include "vanetza_integration/vam/emitter/vam_vru_emitter_endpoint.h"
#include "vanetza_integration/cpm/emitter/cpm_rsu_runtime.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/context/vehicle_dispatcher/vehicle_dispatcher.h"
#include <vanetza/common/clock.hpp>
#include <optional>
#include <vector>
#include "vanetza_integration/spatem/emitter/spatem_emitter_endpoint.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/packet/packet_id_manager.h"
#include "vanetza_integration/spatem/emitter/spatem_rsu_runtime.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_spatem_intersection_builder.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_batch_accumulator.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_timing_mapper.h"
#include <limits>
#include <memory>
#include "vanetza_integration/context/vehicle_network/vehicle_network_builder.h"

#include "vanetza_integration/cam/scheduler/cam_scheduler.h"
#include "vanetza_integration/context/vehicle_security/vehicle_security_initializer/vehicle_security_initializer.h"
#include "vanetza_integration/denm/scheduler/denm_scheduler.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/its_station_identity/its_station_identity_authority.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/sumo_adapter/sumo_geodetic_transform.h"
#include "vanetza_integration/context/simulation_step/simulation_step.h"
#include "vanetza_integration/context/simulation_sync/simulation_sync.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/sumo_adapter/sumo_adapter.h"
#include "vanetza_integration/vam/emitter/vam_vru_runtime.h"
#include "vanetza_integration/vam/cluster/vam_cluster_operation_validation.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/vam/time/vam_logical_clock.h"

#include "ns3/simulator.h"

#include <algorithm>
#include <chrono>

#include <cstdint>
#include <iostream>
#include <sstream>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <cstdlib>
#include <cerrno>

namespace ns3
{

namespace
{

const char*
VruProfileName(
    vanetza_integration::vru::role::VruProfile profile) noexcept
{
    using vanetza_integration::vru::role::VruProfile;

    switch (profile)
    {
    case VruProfile::Unknown:
        return "Unknown";
    case VruProfile::Pedestrian:
        return "Pedestrian";
    case VruProfile::BicyclistLightVruVehicle:
        return "BicyclistLightVruVehicle";
    case VruProfile::Motorcyclist:
        return "Motorcyclist";
    case VruProfile::Animal:
        return "Animal";
    }

    return "Invalid";
}

const char*
VruClusterLifecycleEventName(
    const vanetza_integration::vam::VruClusterLifecycleEvent& event)
{
    using namespace vanetza_integration::vam;

    return std::visit(
        [](const auto& value) -> const char*
        {
            using Event = std::decay_t<decltype(value)>;

            if constexpr (std::is_same_v<Event, EnterActiveStandalone>)
            {
                return "enter_active_standalone";
            }
            else if constexpr (std::is_same_v<Event, CreateCluster>)
            {
                return "create_cluster";
            }
            else if constexpr (
                std::is_same_v<Event, UpdateClusterInformation>)
            {
                return "update_cluster_information";
            }
            else if constexpr (std::is_same_v<Event, BeginJoin>)
            {
                return "begin_join";
            }
            else if constexpr (
                std::is_same_v<Event, RepeatJoinNotification>)
            {
                return "repeat_join_notification";
            }
            else if constexpr (std::is_same_v<Event, CompleteJoin>)
            {
                return "complete_join";
            }
            else if constexpr (std::is_same_v<Event, ConfirmJoin>)
            {
                return "confirm_join";
            }
            else if constexpr (std::is_same_v<Event, CancelJoin>)
            {
                return "cancel_join";
            }
            else if constexpr (std::is_same_v<Event, FailJoin>)
            {
                return "fail_join";
            }
            else if constexpr (
                std::is_same_v<Event, RepeatLeaveNotification>)
            {
                return "repeat_leave_notification";
            }
            else if constexpr (
                std::is_same_v<Event, CompleteLeaveNotification>)
            {
                return "complete_leave_notification";
            }
            else if constexpr (std::is_same_v<Event, LeaveCluster>)
            {
                return "leave_cluster";
            }
            else if constexpr (std::is_same_v<Event, LeaderLost>)
            {
                return "leader_lost";
            }
            else if constexpr (
                std::is_same_v<Event, BeginLeaderBreakup>)
            {
                return "begin_leader_breakup";
            }
            else if constexpr (
                std::is_same_v<Event, RepeatLeaderBreakupNotification>)
            {
                return "repeat_leader_breakup_notification";
            }
            else if constexpr (
                std::is_same_v<Event, CompleteLeaderBreakup>)
            {
                return "complete_leader_breakup";
            }
            else if constexpr (
                std::is_same_v<Event, ReceiveClusterBreakup>)
            {
                return "receive_cluster_breakup";
            }
            else if constexpr (std::is_same_v<Event, EnterLowRiskArea>)
            {
                return "enter_low_risk_area";
            }
            else if constexpr (std::is_same_v<Event, ExitLowRiskArea>)
            {
                return "exit_low_risk_area";
            }
            else if constexpr (
                std::is_same_v<Event, AnnounceClusterIdChange>)
            {
                return "announce_cluster_id_change";
            }
            else if constexpr (
                std::is_same_v<Event, CompleteLeaderClusterIdChange>)
            {
                return "complete_leader_cluster_id_change";
            }
            else if constexpr (
                std::is_same_v<Event, ReceiveClusterIdChangeNotice>)
            {
                return "receive_cluster_id_change_notice";
            }
            else if constexpr (
                std::is_same_v<Event, ResolveMemberClusterIdChange>)
            {
                return "resolve_member_cluster_id_change";
            }

            return "unknown";
        },
        event);
}

const char*
VruClusterPhaseName(
    vanetza_integration::vam::VruClusterLifecyclePhase phase)
{
    using vanetza_integration::vam::VruClusterLifecyclePhase;

    switch (phase)
    {
        case VruClusterLifecyclePhase::None:
            return "none";
        case VruClusterLifecyclePhase::Joining:
            return "joining";
        case VruClusterLifecyclePhase::MemberPendingConfirmation:
            return "member_pending_confirmation";
        case VruClusterLifecyclePhase::Member:
            return "member";
        case VruClusterLifecyclePhase::Leader:
            return "leader";
        case VruClusterLifecyclePhase::LeaderBreakupWarning:
            return "leader_breakup_warning";
        case VruClusterLifecyclePhase::LeavingNotification:
            return "leaving_notification";
        case VruClusterLifecyclePhase::PassiveLowRisk:
            return "passive_low_risk";
        case VruClusterLifecyclePhase::PassiveCpmCluster:
            return "passive_cpm_cluster";
    }

    return "unknown";
}

const char*
VruTransitionResultName(
    vanetza_integration::vru::role::VruTransitionResult result)
{
    using vanetza_integration::vru::role::VruTransitionResult;

    switch (result)
    {
        case VruTransitionResult::Applied:
            return "applied";
        case VruTransitionResult::NoChange:
            return "no_change";
        case VruTransitionResult::Rejected:
            return "rejected";
    }

    return "unknown";
}

// Builds the VAM transport/security pipeline for one active VRU endpoint.
// The SUMO person ID is mapped to exactly one VAM credential through the
// explicit TSV map; missing, ambiguous or unusable material fails closed.
bool InitializeVamVruRuntime(
    VamVruEmitterEndpoint& endpoint,
    std::string& error)
{
    error.clear();

    if (SimulationContext::vamPkiDirectory.empty())
    {
        error = "VAM PKI directory is not configured";
        return false;
    }

    if (SimulationContext::vamCredentialMapFile.empty())
    {
        error = "VAM credential mapping file is not configured";
        return false;
    }

    if (SimulationContext::vamRevocationDirectory.empty())
    {
        error = "VAM revocation directory is not configured";
        return false;
    }

    const std::string pkiRunDirectory =
        SimulationContext::ResolvePkiRunDirectory(
            SimulationContext::vamPkiDirectory,
            "ns3-runtime",
            "trust-store/trusted-root.cert");

    std::vector<VehicleCredentialMapping> mappings;

    if (!VehicleSecurityInitializer::LoadVehicleCredentialMappings(
            SimulationContext::vamCredentialMapFile,
            mappings,
            error))
    {
        return false;
    }

    const auto mapping =
        std::find_if(
            mappings.begin(),
            mappings.end(),
            [&endpoint](const VehicleCredentialMapping& candidate)
            {
                return candidate.sumoVehicleId ==
                    endpoint.PersonId();
            });

    if (mapping == mappings.end())
    {
        error =
            "no VAM credential mapping for person " +
            endpoint.PersonId();
        return false;
    }

    std::string credentialDirectory;

    if (!VehicleSecurityInitializer::ResolveVehicleCredentialDirectory(
            pkiRunDirectory,
            *mapping,
            credentialDirectory,
            error))
    {
        return false;
    }

    const std::vector<VehicleCredential> credentials =
        VehicleSecurityInitializer::DiscoverVehicleCredentials(
            credentialDirectory,
            endpoint.PersonId(),
            mapping->credentialFilePrefix);

    if (credentials.size() != 1)
    {
        error =
            "expected exactly one VAM credential for person " +
            endpoint.PersonId() +
            ", found " +
            std::to_string(credentials.size());
        return false;
    }

    auto runtime =
        std::make_unique<VamVruRuntime>(
            endpoint,
            credentials.front().credentialId,
            credentials.front().certFile,
            credentials.front().keyFile,
            pkiRunDirectory);

    if (!runtime->Initialize())
    {
        error =
            "VAM runtime initialization failed for person " +
            endpoint.PersonId();
        return false;
    }

    endpoint.SetRuntime(std::move(runtime));
    return true;
}

} // namespace

Time SimulationController::m_stepLength = MilliSeconds(100);
SumoPersonRegistry SimulationController::m_sumoPersonRegistry{};
SumoVruSubjectRegistry SimulationController::m_sumoVruSubjectRegistry{};
std::shared_ptr<vanetza_integration::vam::VamGenerationScheduler>
    SimulationController::m_vamGenerationScheduler;
std::map<std::string, VamVruScenarioSubjectConfig>
    SimulationController::m_vamVruScenarioSubjects{};
VamVruEmitterEndpointStore
    SimulationController::m_vamVruEndpointStore{};

bool SimulationController::m_camEnabled = true;
bool SimulationController::m_denmEnabled = false;

double SimulationController::m_denmRadiusMeters = 1000.0;

DenmScenarioEventSource SimulationController::m_denmScenarioEvents{};

bool SimulationController::m_spatemEnabled = false;
bool SimulationController::m_spatemDirty = false;
uint32_t SimulationController::m_spatemStationId = 0;
uint16_t SimulationController::m_spatemIntersectionId = 0;
std::string SimulationController::m_spatemTrafficLightId;
double SimulationController::m_spatemLatitudeDeg = 0.0;
double SimulationController::m_spatemLongitudeDeg = 0.0;
double SimulationController::m_spatemNs3X = 0.0;
double SimulationController::m_spatemNs3Y = 0.0;
std::unique_ptr<SpatemEmitterEndpoint> SimulationController::m_spatemEmitter;
std::unique_ptr<SpatemRsuRuntime> SimulationController::m_spatemRuntime;
std::unique_ptr<SumoTrafficLightSpatemIntersectionBuilder>
    SimulationController::m_spatemIntersectionBuilder;
std::unique_ptr<SumoTrafficLightBatchAccumulator>
    SimulationController::m_spatemBatchAccumulator;

bool SimulationController::m_cpmEnabled = false;
uint32_t SimulationController::m_cpmStationId = 0;
double SimulationController::m_cpmLatitudeDeg =
    std::numeric_limits<double>::quiet_NaN();
double SimulationController::m_cpmLongitudeDeg =
    std::numeric_limits<double>::quiet_NaN();
double SimulationController::m_cpmNs3X = 0.0;
double SimulationController::m_cpmNs3Y = 0.0;
double SimulationController::m_cpmPerceptionRangeMeters = 50.0;
std::unique_ptr<CpmEmitterEndpoint> SimulationController::m_cpmEmitter;
std::unique_ptr<CpmRsuRuntime> SimulationController::m_cpmRuntime;
int64_t SimulationController::m_cpmItsStartClockUs = 0;
std::optional<std::uint64_t> SimulationController::m_cpmLastEncodedReferenceTimeUs;
std::unique_ptr<::CpmVehiclePerceptionSource>
    SimulationController::m_cpmPerceptionSource;


// ============================================================================
// Simulation lifecycle
// ============================================================================

void
SimulationController::Start(Time stepLength)
{
    V2xV3IdentityRegistry::Instance().Clear();
    m_stepLength = stepLength;
    VamLogicalClock::Instance().Reset();
    m_sumoPersonRegistry.Clear();
    m_sumoVruSubjectRegistry.Clear();
    SumoVehicleLifecycleRegistry::Instance().Clear();

    if (m_spatemBatchAccumulator)
    {
        m_spatemBatchAccumulator->Reset();
    }
    m_spatemDirty = false;


    // Polling SUMO mantém a sua cadência original.
    Simulator::ScheduleNow(
        &SimulationController::PollLoop);

    // CAM passa a ter um scheduler independente.
    // O offset inicial opcional destina-se a ensaios controlados;
    // sem configuração, o scheduler mantém o arranque imediato.
    if (m_camEnabled)
    {
        const char* camInitialDelayEnv =
            std::getenv("V2X_CAM_INITIAL_DELAY_US");

        long long camInitialDelayUs = 0;

        if (camInitialDelayEnv != nullptr && *camInitialDelayEnv != '\0')
        {
            char* end = nullptr;
            errno = 0;

            const long long parsedDelayUs =
                std::strtoll(camInitialDelayEnv, &end, 10);

            if (errno == 0 &&
                end != camInitialDelayEnv &&
                *end == '\0' &&
                parsedDelayUs >= 0)
            {
                camInitialDelayUs = parsedDelayUs;
            }
            else
            {
                NS_LOG_UNCOND(
                    "[CAM_SCHEDULER] invalid V2X_CAM_INITIAL_DELAY_US; "
                    "using 0");
            }
        }

        const auto camScheduleBaseUs =
            Simulator::Now().GetMicroSeconds();

        NS_LOG_UNCOND(
            "[CAM_SCHEDULER] schedule_base_sim_us="
            << camScheduleBaseUs
            << " initial_delay_us=" << camInitialDelayUs
            << " first_due_sim_us="
            << (camScheduleBaseUs + camInitialDelayUs));

        if (camInitialDelayUs == 0)
        {
            Simulator::ScheduleNow(
                &SimulationController::SendCam);
        }
        else
        {
            NS_LOG_UNCOND(
                "[CAM_SCHEDULER] initial_delay_us="
                << camInitialDelayUs);

            Simulator::Schedule(
                MicroSeconds(camInitialDelayUs),
                &SimulationController::SendCam);
        }
    }

    // DENM é explicitamente opt-in e não altera o comportamento CAM.
    if (m_denmEnabled)
    {
        DenmScheduler::Reset();
        DenmScheduler::SetCompatibilityFallbackEnabled(false);
        m_denmScenarioEvents.Clear();

        m_denmScenarioEvents.SetSubmissionTimingCallback(
            [](const DenmScenarioEvent& event,
               uint64_t triggerTimestampUs,
               uint64_t submissionTimestampUs,
               uint64_t)
            {
                std::cout
                    << "[DENM_TRIGGER_TIMING]"
                    << " vehicle=" << event.vehicleId
                    << " event=" << event.eventId
                    << " trigger_us=" << triggerTimestampUs
                    << " submit_sim_us=" << submissionTimestampUs
                    << '\n';
            });

        Simulator::ScheduleNow(
            &SimulationController::SendDenm);
    }
}

void
SimulationController::StopSimulation()
{
    V2xV3IdentityRegistry::Instance().Clear();
    Simulator::Stop();
}

void
SimulationController::ShutdownSpatemEmitter()
{
    const bool hadSpatemResources =
        static_cast<bool>(m_spatemRuntime) ||
        static_cast<bool>(m_spatemIntersectionBuilder) ||
        static_cast<bool>(m_spatemEmitter) ||
        static_cast<bool>(m_spatemBatchAccumulator);

    // The runtime references the endpoint: destroy it first.
    m_spatemRuntime.reset();
    m_spatemIntersectionBuilder.reset();
    m_spatemEmitter.reset();

    if (m_spatemBatchAccumulator)
    {
        m_spatemBatchAccumulator->Reset();
    }

    m_spatemDirty = false;

    if (hadSpatemResources)
    {
        NS_LOG_UNCOND("[SPATEM_RSU] SHUTDOWN_COMPLETE");
    }
}

// ============================================================================
// Main polling loop
// ============================================================================

void
SimulationController::RunCpmPerception(std::uint64_t referenceTimeUs)
{
    if (!m_cpmEnabled || !m_cpmPerceptionSource)
    {
        return;
    }

    std::vector<CpmVehiclePerceptionObservation> observations;

    VehicleDispatcher::ForEachReadyVehicle(
        [&](VehicleState& vehicle)
        {
            std::optional<CpmGeodeticHorizontalPosition> position;

            if (vehicle.mobility.geodeticPosition.has_value())
            {
                const auto& geo = *vehicle.mobility.geodeticPosition;

                // VehicleMobilityContext guarda longitude antes de latitude;
                // a API geodésica CPM recebe latitude antes de longitude.
                position = CpmGeodeticHorizontalPosition{
                    geo.latitudeDeg,
                    geo.longitudeDeg};
            }

            observations.push_back(
                CpmVehiclePerceptionObservation{
                    vehicle.identity.vehId,
                    position,
                    vehicle.sumoSimulationTimeUs});

        });

    if (observations.empty())
    {
        return;
    }

    if (referenceTimeUs >
        static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] REJECTED reason=REFERENCE_TIME_OUT_OF_RANGE");
        return;
    }

    if (m_cpmLastEncodedReferenceTimeUs.has_value() &&
        referenceTimeUs <= *m_cpmLastEncodedReferenceTimeUs)
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] SKIPPED"
            << " reference_sumo_us=" << referenceTimeUs
            << " reason=STALE_OR_DUPLICATE_TIMESTAMP");
        return;
    }

    const CpmVehiclePerceptionConfig config{
        m_cpmStationId,
        m_cpmLatitudeDeg,
        m_cpmLongitudeDeg,
        m_cpmPerceptionRangeMeters,
        m_cpmItsStartClockUs};

    CpmInput input{};
    std::string error;

    if (!m_cpmPerceptionSource->Build(
            config,
            static_cast<int64_t>(referenceTimeUs),
            observations,
            input,
            error))
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] BUILD_REJECTED"
            << " reference_sumo_us=" << referenceTimeUs
            << " observed_vehicles=" << observations.size()
            << " reason=" << error);
        return;
    }

    // The current UPER profile requires at least one perceived object.
    // An empty perception result is an intentional skip, not a TX failure.
    if (input.perceivedObjects.empty())
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] TX_SKIPPED"
            << " reference_sumo_us=" << referenceTimeUs
            << " observed_vehicles=" << observations.size()
            << " known_objects="
            << static_cast<unsigned>(input.knownObjectCount)
            << " reason=NO_PERCEIVED_OBJECTS");
        return;
    }

    NS_LOG_UNCOND(
        "[CPM_PERCEPTION] BUILD_ACCEPTED"
        << " reference_sumo_us=" << referenceTimeUs
        << " reference_time_its_ms=" << input.referenceTimeItsMs
        << " observed_vehicles=" << observations.size()
        << " known_objects=" << static_cast<unsigned>(input.knownObjectCount)
        << " perceived_objects=" << input.perceivedObjects.size()
        << " mode=TX_READY");

    if (!EnsureCpmRuntime())
    {
        NS_LOG_UNCOND(
            "[CPM_RSU] TX_REJECTED reason=RUNTIME_NOT_READY"
            << " reference_sumo_us=" << referenceTimeUs);
        return;
    }

    auto context = std::make_shared<PacketContext>();
    context->simulationStep =
        static_cast<int64_t>(SimulationContext::simulationStep);
    context->simulationTime = Simulator::Now().GetSeconds();
    context->timestamp =
        static_cast<uint64_t>(Simulator::Now().GetMicroSeconds());

    // CPM is emitted by its dedicated RSU, not by a perceived vehicle.
    context->senderNodeId = m_cpmEmitter->GetNode()->GetId();
    context->senderStationId = m_cpmEmitter->StationId();
    context->packetId = PacketIdManager::Instance().NextPacketId();
    context->sequenceId = PacketIdManager::Instance().NextSequenceId(
        m_cpmEmitter->LogicalId(),
        PayloadType::CPM);

    // The selected traffic class is an explicit local configuration
    // choice; this value is not asserted to be a normative default.
    constexpr uint8_t cpmTrafficClass = 0;

    const bool sent =
        m_cpmRuntime->Send(context, input, cpmTrafficClass);

    // Preserve the original anti-duplicate gate once UPER bytes exist,
    // even if a subsequent transport step rejects the request.
    if (context->payload.type == PayloadType::CPM &&
        !context->payload.bytes.empty())
    {
        m_cpmLastEncodedReferenceTimeUs = referenceTimeUs;
    }

    NS_LOG_UNCOND(
        "[CPM_RSU] TX_RESULT"
        << " result=" << (sent ? "ACCEPTED" : "FAILED")
        << " packet_id=" << context->packetId
        << " station_id=" << context->senderStationId
        << " sequence_id=" << context->sequenceId
        << " btp_port=2009"
        << " its_aid=639"
        << " bytes=" << context->payload.bytes.size()
        << " perceived_objects=" << input.perceivedObjects.size()
        << " sim_time_s=" << Simulator::Now().GetSeconds());

}


void
SimulationController::DrainCpmReceptionQueues()
{
    const auto& vehicles =
        VehicleRegistry::Instance().GetAllVehicles();

    for (const auto& [vehicleId, vehiclePtr] : vehicles)
    {
        if (!vehiclePtr)
        {
            continue;
        }

        VehicleState& receiver = *vehiclePtr;

        if (!receiver.runtime ||
            !receiver.runtime->IsInitialized())
        {
            continue;
        }

        ::CpmMessage message{};

        while (receiver.runtime->TryReceiveCpm(message))
        {
            NS_LOG_UNCOND(
                "[CPM_APP_RX] DELIVER_OK"
                << " receiver=" << vehicleId
                << " receiver_station_id="
                << receiver.identity.stationId
                << " sender_station_id="
                << message.station.stationId
                << " known_objects="
                << static_cast<unsigned>(message.knownObjectCount)
                << " included_objects="
                << message.perceivedObjects.size()
                << " received_at_unix_ms="
                << message.receivedAtUnixMs);

            for (const auto& object : message.perceivedObjects)
            {
                NS_LOG_UNCOND(
                    "[CPM_APP_RX_OBJECT]"
                    << " receiver=" << vehicleId
                    << " sender_station_id="
                    << message.station.stationId
                    << " object_id=" << object.objectId
                    << " measurement_delta_time_ms="
                    << object.measurementDeltaTimeMs
                    << " x_east_m=" << object.position.xEast.value
                    << " y_north_m=" << object.position.yNorth.value);
            }
        }
    }
}

void
SimulationController::DrainVamReceptionQueues()
{
    // Drain VAM messages received by conventional vehicle ITS-S runtimes.
    // Keep this path separate from the VRU endpoint queues drained below.
    const auto& vehicles =
        VehicleRegistry::Instance().GetAllVehicles();

    for (const auto& [vehicleId, vehiclePtr] : vehicles)
    {
        if (!vehiclePtr)
        {
            continue;
        }

        VehicleState& receiver = *vehiclePtr;

        if (!receiver.runtime ||
            !receiver.runtime->IsInitialized())
        {
            continue;
        }

        vanetza_integration::vam::VamMessage message{};

        while (receiver.runtime->TryReceiveVam(message))
        {
            NS_LOG_UNCOND(
                "[VAM_APP_RX] DELIVER_OK"
                << " receiver=" << vehicleId
                << " receiver_station_id="
                << receiver.identity.stationId
                << " sender_station_id="
                << message.originatingStation.stationId.value
                << " vru_profile="
                << static_cast<unsigned>(message.vruProfile)
                << " received_at_unix_ms="
                << message.receivedAtUnixMs);
        }
    }

    m_vamVruEndpointStore.ForEachActive(
        [](VamVruEmitterEndpoint& endpoint)
        {
            VamVruRuntime* runtime = endpoint.Runtime();

            if (runtime == nullptr || !runtime->IsInitialized())
            {
                return;
            }

            vanetza_integration::vam::VamMessage message{};

            while (runtime->TryReceiveVam(message))
            {
                NS_LOG_UNCOND(
                    "[VAM_APP_RX] DELIVER_OK"
                    << " receiver=" << endpoint.LogicalId()
                    << " receiver_station_id=" << endpoint.StationId()
                    << " sender_station_id="
                    << message.originatingStation.stationId.value
                    << " vru_profile="
                    << static_cast<unsigned>(message.vruProfile)
                    << " generation_time_its_us="
                    << message.generationTimeIts.count()
                    << " received_at_unix_ms="
                    << message.receivedAtUnixMs);
            }
        });
}

void
SimulationController::PollLoop()
{
    SumoAdapter::Poll();

    SendSpatemSnapshot();

    SimulationStep();

    // Consume validated CPM messages on the existing simulation cadence.
    DrainCpmReceptionQueues();
    DrainVamReceptionQueues();

    Simulator::Schedule(
        m_stepLength,
        &SimulationController::PollLoop);
}

// ============================================================================
// Independent CAM scheduler
// ============================================================================

void SimulationController::SendCam() {
    static bool firstSchedulerFireLogged = false;

    if (!firstSchedulerFireLogged)
    {
        NS_LOG_UNCOND(
            "[CAM_SCHEDULER] first_sendcam_fire_sim_us="
            << Simulator::Now().GetMicroSeconds());

        firstSchedulerFireLogged = true;
    }

    CamScheduler::Run();

    Simulator::Schedule(
        CamScheduler::RunInterval(),
        &SimulationController::SendCam);
}

bool
SimulationController::EnsureCpmRuntime()
{
    if (m_cpmRuntime && m_cpmRuntime->IsInitialized())
    {
        return true;
    }

    // The endpoint owns an independent RSU identity and physical position.
    if (!m_cpmEmitter)
    {
        CpmEmitterConfig config;
        config.logicalId = "cpm-rsu-" + std::to_string(m_cpmStationId);
        config.stationId = m_cpmStationId;
        config.latitudeDeg = m_cpmLatitudeDeg;
        config.longitudeDeg = m_cpmLongitudeDeg;
        config.ns3X = m_cpmNs3X;
        config.ns3Y = m_cpmNs3Y;

        auto endpoint = CpmEmitterEndpoint::Create(config);
        if (!endpoint)
        {
            NS_LOG_UNCOND(
                "[CPM_RSU] ERROR endpoint configuration rejected"
                << " station_id=" << m_cpmStationId);
            return false;
        }

        if (!VehicleNetworkBuilder::InitializeCpmEmitter(*endpoint))
        {
            NS_LOG_UNCOND(
                "[CPM_RSU] ERROR network initialization failed"
                << " station_id=" << m_cpmStationId);
            return false;
        }

        m_cpmEmitter = std::move(endpoint);

        NS_LOG_UNCOND(
            "[CPM_RSU] ENDPOINT_READY"
            << " logical_id=" << m_cpmEmitter->LogicalId()
            << " station_id=" << m_cpmEmitter->StationId()
            << " node_id=" << m_cpmEmitter->GetNode()->GetId()
            << " ipv4=" << m_cpmEmitter->GetIpv4Address()
            << " link_mac=" << m_cpmEmitter->GetLinkMac()
            << " latitude_deg=" << m_cpmEmitter->LatitudeDeg()
            << " longitude_deg=" << m_cpmEmitter->LongitudeDeg()
            << " ns3_x=" << m_cpmNs3X
            << " ns3_y=" << m_cpmNs3Y);
    }

    auto runtime = std::make_unique<CpmRsuRuntime>(*m_cpmEmitter);
    if (!runtime->Initialize())
    {
        runtime.reset();
        m_cpmEmitter.reset();
        NS_LOG_UNCOND(
            "[CPM_RSU] ERROR runtime initialization failed"
            << " station_id=" << m_cpmStationId);
        return false;
    }

    m_cpmRuntime = std::move(runtime);
    return true;
}

void
SimulationController::ShutdownCpmEmitter()
{
    const bool hadResources =
        static_cast<bool>(m_cpmRuntime) ||
        static_cast<bool>(m_cpmEmitter);

    // Runtime depends on the endpoint; destroy it first.
    m_cpmRuntime.reset();
    m_cpmEmitter.reset();

    if (hadResources)
    {
        NS_LOG_UNCOND("[CPM_RSU] SHUTDOWN_COMPLETE");
    }
}

bool
SimulationController::ConfigureCpmPerception(
    bool enabled,
    uint32_t stationId,
    double latitudeDeg,
    double longitudeDeg,
    double ns3X,
    double ns3Y,
    double perceptionRangeMeters)
{
    // Desativar primeiro impede que uma configuração inválida deixe ativa
    // uma instância anterior da fonte.
    m_cpmEnabled = false;
    m_cpmPerceptionSource.reset();
    ShutdownCpmEmitter();

    if (!enabled)
    {
        NS_LOG_UNCOND("[CPM_PERCEPTION] DISABLED");
        return true;
    }

    if (stationId == 0 ||
        !std::isfinite(latitudeDeg) ||
        latitudeDeg < -90.0 || latitudeDeg > 90.0 ||
        !std::isfinite(longitudeDeg) ||
        longitudeDeg < -180.0 || longitudeDeg > 180.0 ||
        !std::isfinite(ns3X) ||
        !std::isfinite(ns3Y) ||
        !std::isfinite(perceptionRangeMeters) ||
        perceptionRangeMeters < 0.0)
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] ERROR invalid RSU ID, geography or range");
        return false;
    }

    if (SimulationContext::itsStartTime.empty())
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] ERROR enabled CPM requires --itsStartTime");
        return false;
    }

    int64_t startClockUs = 0;
    vanetza::Clock::time_point start;
    std::string parseError;

    if (!ItsStartTimeParser::ParseUtc(
            SimulationContext::itsStartTime,
            start,
            parseError))
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] ERROR invalid UTC --itsStartTime: "
            << SimulationContext::itsStartTime
            << " reason=" << parseError);
        return false;
    }

    const long double value =
        static_cast<long double>(start.time_since_epoch().count());

    if (!std::isfinite(value) ||
        value < 0.0L ||
        value > static_cast<long double>(
            std::numeric_limits<int64_t>::max()))
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] ERROR ITS clock is out of range");
        return false;
    }

    startClockUs = static_cast<int64_t>(value);

    const ItsStationIdentityOwner stationOwner{
        ItsStationIdentityOwnerKind::ItsStation,
        "cpm-rsu-" + std::to_string(stationId)
    };

    auto& identityAuthority =
        ItsStationIdentityAuthority::Instance();

    if (!identityAuthority.Reserve(stationOwner, stationId))
    {
        NS_LOG_UNCOND(
            "[CPM_PERCEPTION] ERROR global stationId reservation failed"
            << " logical_id=" << stationOwner.logicalId
            << " station_id=" << stationId);
        return false;
    }

    m_cpmLastEncodedReferenceTimeUs.reset();
    m_cpmStationId = stationId;
    m_cpmLatitudeDeg = latitudeDeg;
    m_cpmLongitudeDeg = longitudeDeg;
    m_cpmNs3X = ns3X;
    m_cpmNs3Y = ns3Y;
    m_cpmPerceptionRangeMeters = perceptionRangeMeters;
    m_cpmItsStartClockUs = startClockUs;
    m_cpmPerceptionSource =
        std::make_unique<::CpmVehiclePerceptionSource>();
    m_cpmEnabled = true;

    NS_LOG_UNCOND(
        "[CPM_PERCEPTION] CONFIGURED"
        << " station_id=" << stationId
        << " latitude_deg=" << latitudeDeg
        << " longitude_deg=" << longitudeDeg
        << " ns3_x=" << ns3X
        << " ns3_y=" << ns3Y
        << " range_m=" << perceptionRangeMeters
        << " its_start_clock_us=" << startClockUs
        << " mode=TX_ENABLED");

    return true;
}


bool
SimulationController::ConfigureVamGeneration(
    bool enabled,
    const vanetza_integration::vam::VamGenerationConfig& generation,
    const vanetza_integration::vam::VamGenerationEvaluationAdapterConfig& evaluation,
    std::string& error,
    std::optional<ns3::SumoUtmWgs84ProjectionConfig> sumoProjection,
    vanetza_integration::vam::VamGenerationAbortExecutor abortExecutor)
{
    if (!enabled)
    {
        // A scheduler may be destroyed only after every pending or retired
        // transaction has been resolved. Failure preserves the old instance.
        if (m_vamGenerationScheduler)
        {
            if (!m_vamGenerationScheduler->DrainTransactions(error))
            {
                error = "VAM disable blocked by unresolved transactions: " + error;
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] DISABLE_BLOCKED reason=" << error);
                return false;
            }

            m_vamGenerationScheduler.reset();
        }

        PruneRetiredVamVruEndpoints();
        error.clear();
        NS_LOG_UNCOND("[VAM_GENERATION] DISABLED");
        return true;
    }

    // Validate the requested replacement without disturbing the active
    // scheduler. A rejected reconfiguration must preserve current runtime.
    if (SimulationContext::itsStartTime.empty())
    {
        error = "VAM generation requires --itsStartTime";
        NS_LOG_UNCOND("[VAM_GENERATION] CONFIGURATION_REJECTED reason=" << error);
        return false;
    }

    vanetza::Clock::time_point start;
    if (!ItsStartTimeParser::ParseUtc(
            SimulationContext::itsStartTime,
            start,
            error))
    {
        error = "Invalid UTC --itsStartTime: " + error;
        NS_LOG_UNCOND("[VAM_GENERATION] CONFIGURATION_REJECTED reason=" << error);
        return false;
    }

    const auto startClockUs = start.time_since_epoch().count();
    if (startClockUs < 0)
    {
        error = "VAM ITS start clock must be non-negative";
        NS_LOG_UNCOND("[VAM_GENERATION] CONFIGURATION_REJECTED reason=" << error);
        return false;
    }

    const auto validThresholds =
        [](const vanetza_integration::vam::VamProximityThresholds& thresholds)
        {
            return std::isfinite(thresholds.minimumSafeLateralDistanceMeters) &&
                   thresholds.minimumSafeLateralDistanceMeters > 0.0 &&
                   std::isfinite(thresholds.minimumSafeLongitudinalDistanceMeters) &&
                   thresholds.minimumSafeLongitudinalDistanceMeters > 0.0 &&
                   std::isfinite(thresholds.minimumSafeVerticalDistanceMeters) &&
                   thresholds.minimumSafeVerticalDistanceMeters > 0.0;
        };

    if (!vanetza_integration::vam::IsValidVamGenerationConfig(generation) ||
        !validThresholds(evaluation.snapshotBuilder.vehicleThresholds) ||
        !validThresholds(evaluation.snapshotBuilder.vruThresholds))
    {
        error =
            "VAM generation parameters must satisfy the generation manager "
            "contract, and all vehicle/VRU proximity thresholds must be "
            "explicitly configured with valid positive values";
        NS_LOG_UNCOND("[VAM_GENERATION] CONFIGURATION_REJECTED reason=" << error);
        return false;
    }

    vanetza_integration::vam::VamGenerationSchedulerConfig config{};
    config.itsStartClockUs = startClockUs;
    config.generation = generation;
    config.evaluation = evaluation;
    config.sumoProjection = std::move(sumoProjection);

    // Build the replacement first. Construction failure or validation
    // rejection cannot destroy the currently active scheduler.
    auto replacementScheduler =
        std::make_shared<
            vanetza_integration::vam::VamGenerationScheduler>(
                std::move(config),
                std::move(abortExecutor));

    // Exhaustion must fail closed. Keep the active scheduler untouched.
    if (!replacementScheduler->HasValidInstanceIdentity())
    {
        error = "VAM scheduler instance identifier is exhausted";
        NS_LOG_UNCOND(
            "[VAM_GENERATION] CONFIGURATION_REJECTED reason=" << error);
        return false;
    }

    // Drain the old instance only after the replacement has been fully
    // validated. A failed drain leaves the active scheduler untouched.
    if (m_vamGenerationScheduler)
    {
        if (!m_vamGenerationScheduler->DrainTransactions(error))
        {
            error = "VAM replacement blocked by unresolved transactions: " + error;
            NS_LOG_UNCOND(
                "[VAM_GENERATION] RECONFIGURATION_BLOCKED reason=" << error);
            return false;
        }
    }

    // Identity lookup is owned by ItsStationIdentityAuthority, not by the
    // scheduler. Scenario declarations remain owned by this controller.
    // swap is noexcept; the previous, fully drained scheduler is released afterwards.
    m_vamGenerationScheduler.swap(replacementScheduler);
    // The previous scheduler was drained before the swap; its retired
    // endpoint ownership can now be released safely.
    PruneRetiredVamVruEndpoints();

    error.clear();

    NS_LOG_UNCOND(
        "[VAM_GENERATION] CONFIGURED"
        << " its_start_clock_us=" << startClockUs
        << " t_check_ms=" << generation.tCheckVamGenMs
        << " t_gen_min_ms=" << generation.tGenVamMinMs
        << " t_gen_max_ms=" << generation.tGenVamMaxMs
        << " maximum_sample_age_us="
        << evaluation.proximity.maximumSampleAgeUs
        << " mode=TX_ENABLED");

    return true;
}


bool
SimulationController::RegisterVamVruStationIdentity(
    const std::string& personId,
    std::uint32_t stationId,
    std::string& error)
{
    if (!m_vamGenerationScheduler)
    {
        error = "VAM generation scheduler is not enabled";
        return false;
    }

    return m_vamGenerationScheduler->RegisterSubjectStationIdentity(
        personId,
        vanetza_integration::vam::VamStationId{stationId},
        error);
}

bool
SimulationController::ConfigureVamVruScenarioSubjects(
    const std::vector<VamVruScenarioSubjectConfig>& subjects,
    std::string& error)
{
    using VbsState = VamVruScenarioSubjectConfig::VbsState;

    // An empty scenario list is valid even when VAM evaluation is disabled.
    // Existing ITS identity reservations are deliberately not released.
    if (subjects.empty())
    {
        std::map<std::string, VamVruScenarioSubjectConfig> empty;
        m_vamVruScenarioSubjects.swap(empty);
        error.clear();

        NS_LOG_UNCOND(
            "[VAM_SCENARIO] SUBJECTS_CONFIGURED"
            << " count=0 mode=NO_SUBJECTS");

        return true;
    }

    // Validate the complete declaration before reserving any identity.
    std::set<std::string> personIds;
    std::set<std::uint32_t> stationIds;
    std::map<std::string, VamVruScenarioSubjectConfig> staged;

    for (const auto& subject : subjects)
    {
        if (subject.personId.empty())
        {
            error = "VAM scenario personId must not be empty";
            return false;
        }

        if (subject.stationId == 0)
        {
            error = "VAM scenario stationId must be non-zero";
            return false;
        }

        if (!personIds.insert(subject.personId).second)
        {
            error = "Duplicate VAM scenario personId: " + subject.personId;
            return false;
        }

        if (!stationIds.insert(subject.stationId).second)
        {
            error = "Duplicate VAM scenario stationId: " +
                    std::to_string(subject.stationId);
            return false;
        }

        // Scenario startup supports only the non-cluster role states.
        // Cluster leadership/passive transitions must be driven through
        // ApplyClusterLifecycle(), never assigned through SetVbsState().
        switch (subject.vbsState)
        {
        case VbsState::Idle:
        case VbsState::ActiveStandalone:
            break;
        default:
            error =
                "Unsupported VBS state in VAM scenario configuration "
                "(only Idle and ActiveStandalone are supported): " +
                subject.personId;
            return false;
        }

        if (!subject.activateRole && subject.vbsState != VbsState::Idle)
        {
            error =
                "A VAM scenario subject with role activation disabled "
                "must use VbsState::Idle: " + subject.personId;
            return false;
        }

        if (subject.activateRole &&
            subject.vbsState != VbsState::ActiveStandalone)
        {
            error =
                "A VAM scenario subject with role activation enabled "
                "must use VbsState::ActiveStandalone: " + subject.personId;
            return false;
        }

        if (subject.cluster.has_value())
        {
            if (!subject.activateRole ||
                subject.vbsState != VbsState::ActiveStandalone)
            {
                error =
                    "A VAM scenario cluster requires role activation "
                    "from ActiveStandalone: " + subject.personId;
                return false;
            }

            if (subject.cluster->clusterId.value == 0)
            {
                error =
                    "A VAM scenario cluster ID must be non-zero: " +
                    subject.personId;
                return false;
            }

            std::string clusterError;
            if (!vanetza_integration::vam::ValidateVamClusterInformation(
                    subject.cluster->information, clusterError))
            {
                error =
                    "Invalid VAM scenario cluster information for " +
                    subject.personId + ": " + clusterError;
                return false;
            }

            if (subject.cluster->information.clusterId.has_value() &&
                *subject.cluster->information.clusterId !=
                    subject.cluster->clusterId)
            {
                error =
                    "VAM scenario cluster information ID must match the "
                    "declared cluster: " + subject.personId;
                return false;
            }
        }

        staged.emplace(subject.personId, subject);
    }

    if (!m_vamGenerationScheduler)
    {
        error =
            "VAM scenario subjects require an enabled VAM generation scheduler";
        return false;
    }

    auto& authority = ItsStationIdentityAuthority::Instance();

    // Only reservations created by this call are eligible for rollback.
    // Existing reservations for the same logical owner/ID remain intact.
    std::vector<std::pair<ItsStationIdentityOwner, std::uint32_t>>
        newlyReserved;

    const auto rollbackNewReservations = [&authority, &newlyReserved]()
    {
        for (const auto& reservation : newlyReserved)
        {
            authority.Release(reservation.first, reservation.second);
        }
    };

    // Reserve every identity before touching the scheduler's person map.
    // This catches global collisions before any scheduler registration.
    for (const auto& [personId, subject] : staged)
    {
        const ItsStationIdentityOwner owner{
            ItsStationIdentityOwnerKind::ItsStation,
            "vam-vru:" + personId
        };

        const auto existingStationId = authority.FindStationId(owner);

        if (existingStationId.has_value() &&
            *existingStationId != subject.stationId)
        {
            error =
                "VAM scenario cannot change an existing stationId reservation "
                "for personId: " + personId;
            rollbackNewReservations();
            return false;
        }

        if (!authority.Reserve(owner, subject.stationId))
        {
            error =
                "VAM scenario stationId reservation failed or conflicts "
                "with another ITS station: " + std::to_string(subject.stationId);
            rollbackNewReservations();
            return false;
        }

        if (!existingStationId.has_value())
        {
            newlyReserved.emplace_back(owner, subject.stationId);
        }
    }

    // The same owner/ID pairs are already reserved above. These registrations
    // populate the scheduler's person-to-station lookup.
    for (const auto& [personId, subject] : staged)
    {
        if (!RegisterVamVruStationIdentity(
                personId, subject.stationId, error))
        {
            // This is an invariant failure: validated, pre-reserved pairs
            // should be idempotently accepted by the scheduler.
            rollbackNewReservations();
            return false;
        }
    }

    // Publish configuration only after all reservations and registrations.
    m_vamVruScenarioSubjects.swap(staged);
    error.clear();

    NS_LOG_UNCOND(
        "[VAM_SCENARIO] SUBJECTS_CONFIGURED"
        << " count=" << m_vamVruScenarioSubjects.size()
        << " identities_reserved=" << newlyReserved.size());

    return true;
}

std::vector<
    vanetza_integration::vam::VamGenerationScheduledCandidate>
SimulationController::GetPendingVamGenerationCandidates()
{
    if (!m_vamGenerationScheduler)
    {
        return {};
    }

    return m_vamGenerationScheduler->GetPendingCandidates();
}

bool
SimulationController::ConfirmVamGeneration(
    const vanetza_integration::vam::VamGenerationTransactionHandle& handle,
    std::int64_t confirmedAtMs,
    std::string& error)
{
    if (!m_vamGenerationScheduler)
    {
        error = "VAM generation scheduler is not enabled";
        return false;
    }

    return m_vamGenerationScheduler->ConfirmGeneration(
        handle,
        confirmedAtMs,
        error);
}

bool
SimulationController::AbortVamGeneration(
    const vanetza_integration::vam::VamGenerationTransactionHandle& handle,
    std::string& error)
{
    if (!m_vamGenerationScheduler)
    {
        error = "VAM generation scheduler is not enabled";
        return false;
    }

    return m_vamGenerationScheduler->AbortGeneration(
        handle,
        error);
}

bool
SimulationController::ShutdownVamGeneration()
{
    if (!m_vamGenerationScheduler)
    {
        m_vamVruEndpointStore.ClearAll();
        return true;
    }

    std::string error;
    if (!m_vamGenerationScheduler->DrainTransactions(error))
    {
        NS_LOG_UNCOND(
            "[VAM_GENERATION] SHUTDOWN_BLOCKED reason=" << error);
        return false;
    }

    m_vamGenerationScheduler.reset();
    // Endpoint destruction unregisters IPv4 station mappings but deliberately
    // does not release the simulation-scoped ITS station identity.
    m_vamVruEndpointStore.ClearAll();
    NS_LOG_UNCOND("[VAM_GENERATION] SHUTDOWN_COMPLETE");
    return true;
}

void
SimulationController::SetCamEnabled(bool enabled)
{
    m_camEnabled = enabled;
}

void
SimulationController::SetDenmEnabled(bool enabled)
{
    m_denmEnabled = enabled;
}

void
SimulationController::SetDenmRadiusMeters(double radiusMeters)
{
    m_denmRadiusMeters = radiusMeters;
}

void
SimulationController::SetDenmInitialTxDelayUs(uint64_t delayUs)
{
    DenmScheduler::SetInitialTransmissionDelayUs(delayUs);
}

void
SimulationController::SetDenmPkiDirectory(const std::string& directory)
{
    VehicleSecurityInitializer::SetDenmPkiDirectory(directory);
}


bool
SimulationController::ConfigureVehiclePki(
    const std::string& runDirectory,
    const std::string& mappingFile,
    std::string& error)
{
    return VehicleSecurityInitializer::ConfigureVehiclePki(
        runDirectory,
        mappingFile,
        error);
}


void
SimulationController::SendDenm()
{
    if (!m_denmEnabled)
    {
        return;
    }

    m_denmScenarioEvents.Evaluate(
        static_cast<uint64_t>(
            Simulator::Now().GetMicroSeconds()));

    DenmScheduler::Run(
        m_denmRadiusMeters);

    Simulator::Schedule(
        DenmScheduler::RunInterval(),
        &SimulationController::SendDenm);
}

// ============================================================================
// Simulation step
// ============================================================================

void
SimulationController::SimulationStep()
{
    if (!SimulationSync::HasPendingStep())
    {
        return;
    }

    /*
     * SimulationStep permanece responsável pela sincronização
     * SUMO -> ns-3 e pela exportação do estado.
     *
     * CamScheduler::Run() foi removido daqui porque agora possui
     * uma cadência temporal independente em SendCam().
     */
    SimulationStep::Execute();

    SimulationSync::ClearPendingStep();
}

// ============================================================================
// SUMO → ns-3 synchronization
// ============================================================================

void
SimulationController::ConfigureSpatemEmitter(
    bool enabled,
    uint32_t stationId,
    uint32_t intersectionId,
    const std::string& trafficLightId,
    double latitudeDeg,
    double longitudeDeg,
    double ns3X,
    double ns3Y)
{
    NS_ABORT_MSG_IF(
        enabled &&
            (stationId == 0 ||
             intersectionId == 0 ||
             intersectionId > 65535U ||
             trafficLightId.empty() ||
             !std::isfinite(latitudeDeg) ||
             latitudeDeg < -90.0 || latitudeDeg > 90.0 ||
             !std::isfinite(longitudeDeg) ||
             longitudeDeg < -180.0 || longitudeDeg > 180.0 ||
             !std::isfinite(ns3X) ||
             !std::isfinite(ns3Y)),
        "[SPATEM_RSU] Enabled SPATEM requires station/intersection IDs, "
        "trafficLightId and finite geographic/ns-3 physical coordinates");

    if (enabled)
    {
        const ItsStationIdentityOwner stationOwner{
            ItsStationIdentityOwnerKind::ItsStation,
            "spatem-rsu-" + trafficLightId
        };

        auto& identityAuthority =
            ItsStationIdentityAuthority::Instance();

        NS_ABORT_MSG_IF(
            !identityAuthority.Reserve(stationOwner, stationId),
            "[SPATEM_RSU] Global stationId reservation failed"
                << " logical_id=" << stationOwner.logicalId
                << " station_id=" << stationId);
    }

    m_spatemEnabled = enabled;
    m_spatemStationId = stationId;
    m_spatemIntersectionId =
        static_cast<uint16_t>(intersectionId);
    m_spatemTrafficLightId = trafficLightId;
    m_spatemLatitudeDeg = latitudeDeg;
    m_spatemLongitudeDeg = longitudeDeg;
    m_spatemNs3X = ns3X;
    m_spatemNs3Y = ns3Y;

    m_spatemRuntime.reset();
    m_spatemIntersectionBuilder.reset();
    m_spatemEmitter.reset();

    m_spatemBatchAccumulator.reset();
    if (m_spatemEnabled)
    {
        m_spatemBatchAccumulator =
            std::make_unique<SumoTrafficLightBatchAccumulator>(
                m_spatemTrafficLightId);
    }
    m_spatemDirty = false;

    NS_LOG_UNCOND(
        "[SPATEM_RSU] configuration enabled="
        << m_spatemEnabled
        << " station_id="
        << m_spatemStationId
        << " intersection_id="
        << m_spatemIntersectionId
        << " traffic_light="
        << m_spatemTrafficLightId
        << " latitude_deg=" << m_spatemLatitudeDeg
        << " longitude_deg=" << m_spatemLongitudeDeg
        << " ns3_x=" << m_spatemNs3X
        << " ns3_y=" << m_spatemNs3Y);
}

void
SimulationController::ConfigureSumoAdapterCallbacks()
{
    SumoAdapter::SetVehicleUpdateCallback(
        &SimulationController::HandleVehicleUpdateFromSumo);

    SumoAdapter::SetVehicleRemoveCallback(
        &SimulationController::HandleVehicleRemoveFromSumo);

    SumoAdapter::SetPersonUpdateCallback(
        &SimulationController::HandlePersonUpdateFromSumo);

    SumoAdapter::SetDenmEventCallback(
        &SimulationController::HandleDenmEventFromSumo);

    SumoAdapter::SetTrafficLightUpdateCallback(
        &SimulationController::HandleTrafficLightUpdateFromSumo);

    SumoAdapter::SetTrafficLightStepCompleteCallback(
        &SimulationController::HandleTrafficLightStepCompleteFromSumo);

    SumoAdapter::SetStepCompleteCallback(
        &SimulationController::HandleSumoStepComplete);
}

void
SimulationController::HandleTrafficLightUpdateFromSumo(
    const SumoTrafficLightState& state)
{
    if (!m_spatemEnabled ||
        state.trafficLightId != m_spatemTrafficLightId)
    {
        return;
    }

    // Create the RSU endpoint and its runtime only once.
    // Later SUMO updates continue through the same endpoint.
    if (!m_spatemEmitter)
    {
        SpatemEmitterConfig config;
        config.logicalId = "spatem-rsu-" + m_spatemTrafficLightId;
        config.stationId = m_spatemStationId;
        config.trafficLightId = m_spatemTrafficLightId;
        config.intersectionId = m_spatemIntersectionId;
        config.latitudeDeg = m_spatemLatitudeDeg;
        config.longitudeDeg = m_spatemLongitudeDeg;
        config.ns3X = m_spatemNs3X;
        config.ns3Y = m_spatemNs3Y;

        auto endpoint = SpatemEmitterEndpoint::Create(config);
        if (!endpoint)
        {
            NS_LOG_UNCOND(
                "[SPATEM_RSU] ERROR: endpoint configuration rejected"
                << " traffic_light=" << m_spatemTrafficLightId);
            return;
        }

        if (!VehicleNetworkBuilder::InitializeSpatemEmitter(*endpoint))
        {
            NS_LOG_UNCOND(
                "[SPATEM_RSU] ERROR: network initialization failed"
                << " traffic_light=" << m_spatemTrafficLightId);
            return;
        }

        m_spatemEmitter = std::move(endpoint);

        auto runtime =
            std::make_unique<SpatemRsuRuntime>(*m_spatemEmitter);

        if (!runtime->Initialize())
        {
            NS_LOG_UNCOND(
                "[SPATEM_RSU] ERROR: GeoNetworking runtime initialization failed");
            runtime.reset();
            m_spatemEmitter.reset();
            return;
        }

        m_spatemRuntime = std::move(runtime);

        SumoSpatemIntersectionConfig intersectionConfig;
        intersectionConfig.trafficLightId =
            m_spatemEmitter->TrafficLightId();
        intersectionConfig.intersectionId =
            m_spatemEmitter->IntersectionId();
        intersectionConfig.revision =
            m_spatemEmitter->Revision();
        intersectionConfig.statusBits =
            m_spatemEmitter->StatusBits();
        intersectionConfig.region =
            m_spatemEmitter->Region();

        m_spatemIntersectionBuilder =
            std::make_unique<SumoTrafficLightSpatemIntersectionBuilder>(
                intersectionConfig);

        NS_LOG_UNCOND(
            "[SPATEM_RSU] ENDPOINT_READY"
            << " logical_id=" << m_spatemEmitter->LogicalId()
            << " station_id=" << m_spatemEmitter->StationId()
            << " node_id=" << m_spatemEmitter->GetNode()->GetId()
            << " ipv4=" << m_spatemEmitter->GetIpv4Address()
            << " link_mac=" << m_spatemEmitter->GetLinkMac()
            << " traffic_light=" << m_spatemEmitter->TrafficLightId());
    }


    if (!m_spatemRuntime ||
        !m_spatemRuntime->IsInitialized() ||
        !m_spatemIntersectionBuilder ||
        !m_spatemBatchAccumulator)
    {
        return;
    }

    std::string error;
    if (!m_spatemBatchAccumulator->AddState(state, error))
    {
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_STATE_REJECTED"
            << " traffic_light=" << state.trafficLightId
            << " link_index=" << state.linkIndex
            << " reason=" << error);
    }
}


void
SimulationController::HandleTrafficLightStepCompleteFromSumo(
    const SumoTrafficLightStepComplete& marker)
{
    if (!m_spatemEnabled ||
        marker.trafficLightId != m_spatemTrafficLightId ||
        !m_spatemBatchAccumulator ||
        !m_spatemEmitter ||
        !m_spatemRuntime ||
        !m_spatemRuntime->IsInitialized() ||
        !m_spatemIntersectionBuilder)
    {
        return;
    }

    SumoTrafficLightBatch batch;
    std::string error;

    if (!m_spatemBatchAccumulator->Complete(marker, batch, error))
    {
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_REJECTED"
            << " traffic_light=" << marker.trafficLightId
            << " timestamp_us=" << marker.timestampUs
            << " expected_links=" << marker.expectedLinkCount
            << " reason=" << error);
        return;
    }

    if (batch.timestampUs >
        static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
    {
        m_spatemBatchAccumulator->Abort();
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_REJECTED"
            << " reason=timestamp_exceeds_its_clock_range"
            << " timestamp_us=" << batch.timestampUs);
        return;
    }

    SumoSpatemTimeReference reference;
    if (!SumoTrafficLightTimingMapper::BuildReference(
            SimulationContext::itsStartTime,
            static_cast<int64_t>(batch.timestampUs),
            reference,
            error))
    {
        m_spatemBatchAccumulator->Abort();
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_REJECTED"
            << " timestamp_us=" << batch.timestampUs
            << " reason=time_reference_rejected"
            << " detail=" << error);
        return;
    }

    SumoSpatemIntersectionConfig intersectionConfig;
    intersectionConfig.trafficLightId =
        m_spatemEmitter->TrafficLightId();
    intersectionConfig.intersectionId =
        m_spatemEmitter->IntersectionId();
    intersectionConfig.revision =
        m_spatemEmitter->Revision();
    intersectionConfig.statusBits =
        m_spatemEmitter->StatusBits();
    intersectionConfig.region =
        m_spatemEmitter->Region();

    auto candidateBuilder =
        std::make_unique<SumoTrafficLightSpatemIntersectionBuilder>(
            intersectionConfig);

    for (const auto& state : batch.states)
    {
        if (!candidateBuilder->Update(state, reference, error))
        {
            m_spatemBatchAccumulator->Abort();
            NS_LOG_UNCOND(
                "[SPATEM_RSU] TLS_BATCH_REJECTED"
                << " timestamp_us=" << batch.timestampUs
                << " link_index=" << state.linkIndex
                << " reason=spatem_candidate_mapping_failed"
                << " detail=" << error);
            return;
        }
    }

    const auto candidateMovementCount =
        candidateBuilder->GetIntersection().movements.size();

    if (candidateMovementCount != batch.states.size())
    {
        m_spatemBatchAccumulator->Abort();
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_REJECTED"
            << " timestamp_us=" << batch.timestampUs
            << " expected_movements=" << batch.states.size()
            << " actual_movements=" << candidateMovementCount
            << " reason=candidate_movement_count_mismatch");
        return;
    }

    // Only a completely constructed candidate may consume the timestamp.
    if (!m_spatemBatchAccumulator->Commit(batch.timestampUs, error))
    {
        m_spatemBatchAccumulator->Abort();
        NS_LOG_UNCOND(
            "[SPATEM_RSU] TLS_BATCH_REJECTED"
            << " timestamp_us=" << batch.timestampUs
            << " reason=commit_failed"
            << " detail=" << error);
        return;
    }

    m_spatemIntersectionBuilder = std::move(candidateBuilder);
    m_spatemDirty = true;

    NS_LOG_UNCOND(
        "[SPATEM_RSU] TLS_BATCH_COMMITTED"
        << " traffic_light=" << marker.trafficLightId
        << " timestamp_us=" << batch.timestampUs
        << " link_count=" << batch.states.size()
        << " movement_count=" << candidateMovementCount);
}


void
SimulationController::SendSpatemSnapshot()
{
    if (!m_spatemEnabled ||
        !m_spatemDirty ||
        !m_spatemEmitter ||
        !m_spatemRuntime ||
        !m_spatemRuntime->IsInitialized() ||
        !m_spatemIntersectionBuilder)
    {
        return;
    }

    const auto& intersection =
        m_spatemIntersectionBuilder->GetIntersection();

    if (intersection.movements.empty())
    {
        return;
    }

    SpatemInput input;
    input.stationId = m_spatemEmitter->StationId();
    input.intersections.push_back(intersection);

    auto context = std::make_shared<PacketContext>();
    context->senderNodeId = m_spatemEmitter->GetNode()->GetId();
    context->senderStationId = m_spatemEmitter->StationId();
    context->packetId = PacketIdManager::Instance().NextPacketId();
    context->sequenceId =
        PacketIdManager::Instance().NextSequenceId(
            m_spatemEmitter->LogicalId(),
            PayloadType::SPATEM);

    const bool accepted =
        m_spatemRuntime->Send(context, input);

    // Keep the snapshot dirty when a send request is rejected so that
    // the next poll can retry the accumulated intersection state.
    if (accepted)
    {
        m_spatemDirty = false;
    }

    NS_LOG_UNCOND(
        "[SPATEM_RSU] TX_SNAPSHOT"
        << " result=" << (accepted ? "ACCEPTED" : "FAILED")
        << " packet_id=" << context->packetId
        << " station_id=" << context->senderStationId
        << " intersection_id=" << m_spatemIntersectionId
        << " movement_count=" << intersection.movements.size()
        << " sim_time_s=" << Simulator::Now().GetSeconds());
}

void
SimulationController::HandleVehicleUpdateFromSumo(
    const VehicleState& parsedVs)
{
    auto& lifecycle = SumoVehicleLifecycleRegistry::Instance();

    if (!lifecycle.ApplyUpsert(
            parsedVs.identity.vehId,
            parsedVs.sumoSimulationTimeUs))
    {
        NS_LOG_UNCOND(
            "[SUMO_VEHICLE] UPSERT_REJECTED"
            << " vehicle_id=" << parsedVs.identity.vehId
            << " simulation_time_us="
            << (parsedVs.sumoSimulationTimeUs.has_value()
                    ? std::to_string(*parsedVs.sumoSimulationTimeUs)
                    : std::string("UNAVAILABLE")));
        return;
    }

    // Only an accepted SUMO lifecycle event may update persistent mobility.
    // VehicleState and its ns-3 resources remain owned by VehicleRegistry.
    SimulationSync::ProcessVehicle(parsedVs);
}

void
SimulationController::HandleVehicleRemoveFromSumo(
    const SumoVehicleRemoveDatagram& datagram)
{
    auto& lifecycle = SumoVehicleLifecycleRegistry::Instance();

    if (!lifecycle.ApplyRemove(
            datagram.vehId,
            datagram.simulationTimeUs))
    {
        NS_LOG_UNCOND(
            "[SUMO_VEHICLE] REMOVE_REJECTED"
            << " vehicle_id=" << datagram.vehId
            << " simulation_time_us=" << datagram.simulationTimeUs);
        return;
    }

    // This closes SUMO presence only. Do not erase VehicleState, Node,
    // Socket, runtime, identity indexes, or in-flight receive queues.
    NS_LOG_UNCOND(
        "[SUMO_VEHICLE] REMOVE_ACCEPTED"
        << " vehicle_id=" << datagram.vehId
        << " simulation_time_us=" << datagram.simulationTimeUs);
}

void
SimulationController::HandlePersonUpdateFromSumo(
    const SumoPersonDatagram& datagram)
{
    // A missing active person means this accepted UPSERT starts a new
    // presence period. This is also true after a previously accepted REMOVE.
    const auto previousPerson =
        m_sumoPersonRegistry.Find(datagram.personId);
    const bool startsNewPresence =
        datagram.eventType == SumoPersonEventType::Upsert &&
        !previousPerson.has_value();

    if (!m_sumoPersonRegistry.Apply(datagram))
    {
        NS_LOG_UNCOND(
            "[SUMO_PERSON] EVENT_REJECTED"
            << " person_id=" << datagram.personId
            << " event_type="
            << (datagram.eventType == SumoPersonEventType::Upsert
                    ? "UPSERT"
                    : "REMOVE_OR_UNKNOWN")
            << " simulation_time_us=" << datagram.simulationTimeUs);
        return;
    }

    // A failed invalidation is fail-closed: retain the endpoint while a
    // scheduler transaction remains quarantined or unresolved.
    bool vamPresenceInvalidated = true;

    // An accepted REMOVE terminates the VAM presence before the derived
    // VRU subject registry is synchronized. Abort failure is fail-closed:
    // the scheduler retains the transaction and quarantines only this person.
    if (datagram.eventType == SumoPersonEventType::Remove)
    {
        if (m_vamGenerationScheduler)
        {
            std::string vamInvalidationError;
            if (!m_vamGenerationScheduler->InvalidatePersonPresence(
                    datagram.personId,
                    vamInvalidationError))
            {
                vamPresenceInvalidated = false;
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] CANDIDATE_ABORT_FAILED"
                    << " person_id=" << datagram.personId
                    << " error=" << vamInvalidationError
                    << " mode=TX_ENABLED");
            }
        }
    }

    // PersonRegistry remains authoritative. Only accepted events reach the
    // derived VRU subject synchronizer, independently of optional audit logs.
    if (!SumoVruSubjectSynchronizer::SynchronizeAccepted(
            datagram, m_sumoVruSubjectRegistry))
    {
        NS_LOG_UNCOND(
            "[SUMO_VRU_SUBJECT] SYNCHRONIZATION_REJECTED"
            << " person_id=" << datagram.personId
            << " simulation_time_us=" << datagram.simulationTimeUs);
        return;
    }

    // Apply scenario-owned role/VBS settings exactly once per active
    // presence period, after the authoritative registries are synchronized.
    if (startsNewPresence &&
        !ApplyVamVruScenarioSubjectConfiguration(datagram.personId))
    {
        NS_LOG_UNCOND(
            "[VAM_SCENARIO] SUBJECT_CONFIGURATION_REJECTED"
            << " person_id=" << datagram.personId
            << " simulation_time_us=" << datagram.simulationTimeUs);
        return;
    }

    // Only scenario-declared people own a VAM VRU network endpoint. Retire
    // the exact endpoint presence that ended; the scheduler's ledger, not the
    // InvalidatePersonPresence() return value alone, decides whether it lives on.
    if (datagram.eventType == SumoPersonEventType::Remove)
    {
        auto* activeEndpoint =
            m_vamVruEndpointStore.FindActive(datagram.personId);
        if (activeEndpoint != nullptr)
        {
            const auto endpointEpoch = activeEndpoint->PresenceEpoch();
            const bool schedulerRetainsRuntime =
                m_vamGenerationScheduler &&
                m_vamGenerationScheduler->HasRetainedRuntimeForPresence(
                    datagram.personId, endpointEpoch);
            // A failed invalidation is fail-closed for this event. A later
            // scheduler boundary may prune it if no runtime was actually kept.
            const bool retainEndpoint =
                !vamPresenceInvalidated || schedulerRetainsRuntime;

            if (m_vamVruEndpointStore.RetireActive(
                    datagram.personId, retainEndpoint))
            {
                NS_LOG_UNCOND(
                    "[VAM_VRU_ENDPOINT] REMOVE_ACCEPTED"
                    << " person_id=" << datagram.personId
                    << " presence_epoch_us=" << endpointEpoch.value
                    << " runtime_retained="
                    << (retainEndpoint ? "yes" : "no")
                    << " station_identity_preserved=yes");
            }
            else
            {
                NS_LOG_UNCOND(
                    "[VAM_VRU_ENDPOINT] REMOVE_OWNERSHIP_REJECTED"
                    << " person_id=" << datagram.personId
                    << " presence_epoch_us=" << endpointEpoch.value);
            }
        }
    }
    else
    {
        const auto scenarioIt =
            m_vamVruScenarioSubjects.find(datagram.personId);
        if (scenarioIt != m_vamVruScenarioSubjects.end())
        {
            const auto personState =
                m_sumoPersonRegistry.Find(datagram.personId);
            if (!personState.has_value())
            {
                NS_LOG_UNCOND(
                    "[VAM_VRU_ENDPOINT] UPSERT_DEFERRED"
                    << " person_id=" << datagram.personId
                    << " reason=PERSON_SAMPLE_NOT_AVAILABLE");
            }
            else
            {
                const auto& sample = personState->sample;
                constexpr double kPi =
                    3.141592653589793238462643383279502884;
                const double headingRad = sample.angleDeg * kPi / 180.0;
                const Vector position(sample.x, sample.y, 0.0);
                // SUMO heading is degrees clockwise from North; ns-3 x is
                // East and y is North. Convert the complete sample atomically.
                const Vector velocity(
                    sample.speed * std::sin(headingRad),
                    sample.speed * std::cos(headingRad),
                    0.0);

                const vanetza_integration::vam::VamPersonPresenceEpoch
                    currentPresenceEpoch{personState->firstObservedAtUs};
                auto* activeEndpoint =
                    m_vamVruEndpointStore.FindActive(datagram.personId);
                bool ownershipReady = true;

                // Reconcile on every UPSERT. Do not use startsNewPresence as
                // the endpoint ownership test: later samples in a new epoch
                // must never update the endpoint of an older presence.
                if (activeEndpoint != nullptr &&
                    activeEndpoint->PresenceEpoch() != currentPresenceEpoch)
                {
                    const bool retainOldRuntime =
                        m_vamGenerationScheduler &&
                        m_vamGenerationScheduler->HasRetainedRuntimeForPresence(
                            datagram.personId, activeEndpoint->PresenceEpoch());
                    ownershipReady =
                        m_vamVruEndpointStore.ReconcileActivePresence(
                            datagram.personId,
                            currentPresenceEpoch,
                            retainOldRuntime);
                    if (!ownershipReady)
                    {
                        NS_LOG_UNCOND(
                            "[VAM_VRU_ENDPOINT] PRESENCE_RECONCILIATION_REJECTED"
                            << " person_id=" << datagram.personId
                            << " current_presence_epoch_us="
                            << currentPresenceEpoch.value);
                    }
                    activeEndpoint =
                        m_vamVruEndpointStore.FindActive(datagram.personId);
                }

                if (ownershipReady && activeEndpoint != nullptr)
                {
                    if (!activeEndpoint->UpdateMobility(position, velocity))
                    {
                        NS_LOG_UNCOND(
                            "[VAM_VRU_ENDPOINT] MOBILITY_UPDATE_REJECTED"
                            << " person_id=" << datagram.personId
                            << " presence_epoch_us="
                            << currentPresenceEpoch.value
                            << " simulation_time_us=" << datagram.simulationTimeUs);
                    }
                }
                else if (ownershipReady)
                {
                    VamVruEmitterConfig endpointConfig{};
                    endpointConfig.personId = datagram.personId;
                    endpointConfig.stationId = scenarioIt->second.stationId;
                    endpointConfig.presenceEpoch = currentPresenceEpoch;
                    endpointConfig.initialPosition = position;
                    endpointConfig.initialVelocity = velocity;

                    auto endpoint =
                        VamVruEmitterEndpoint::Create(endpointConfig);
                    if (!endpoint)
                    {
                        NS_LOG_UNCOND(
                            "[VAM_VRU_ENDPOINT] CREATE_REJECTED"
                            << " person_id=" << datagram.personId
                            << " station_id=" << endpointConfig.stationId
                            << " presence_epoch_us="
                            << currentPresenceEpoch.value);
                    }
                    else if (!VehicleNetworkBuilder::InitializeVamVruEmitter(
                                 *endpoint))
                    {
                        NS_LOG_UNCOND(
                            "[VAM_VRU_ENDPOINT] NETWORK_INITIALIZATION_FAILED"
                            << " person_id=" << datagram.personId
                            << " station_id=" << endpointConfig.stationId
                            << " presence_epoch_us="
                            << currentPresenceEpoch.value);
                    }
                    else
                    {
                        std::string runtimeError;
                        const bool runtimeReady =
                            InitializeVamVruRuntime(
                                *endpoint,
                                runtimeError);

                        if (!runtimeReady)
                        {
                            // The endpoint remains a valid network/identity
                            // owner so scenario lifecycle stays observable.
                            // Transmission fails closed until a VAM runtime is
                            // available for a later presence epoch.
                            NS_LOG_UNCOND(
                                "[VAM_VRU_ENDPOINT] RUNTIME_INITIALIZATION_FAILED"
                                << " person_id=" << datagram.personId
                                << " station_id=" << endpointConfig.stationId
                                << " presence_epoch_us="
                                << currentPresenceEpoch.value
                                << " error=" << runtimeError);
                        }

                        if (!m_vamVruEndpointStore.InsertActive(
                                 std::move(endpoint)))
                        {
                            NS_LOG_UNCOND(
                                "[VAM_VRU_ENDPOINT] ACTIVE_OWNERSHIP_INSERT_REJECTED"
                                << " person_id=" << datagram.personId
                                << " presence_epoch_us="
                                << currentPresenceEpoch.value);
                        }
                        else
                        {
                            const auto* insertedEndpoint =
                                m_vamVruEndpointStore.FindActive(datagram.personId);
                            NS_LOG_UNCOND(
                                "[VAM_VRU_ENDPOINT] ENDPOINT_READY"
                                << " person_id=" << datagram.personId
                                << " logical_id=" << insertedEndpoint->LogicalId()
                                << " station_id=" << insertedEndpoint->StationId()
                                << " presence_epoch_us="
                                << insertedEndpoint->PresenceEpoch().value
                                << " node_id=" << insertedEndpoint->GetNode()->GetId()
                                << " ipv4=" << insertedEndpoint->GetIpv4Address()
                                << " vam_runtime="
                                << (runtimeReady ? "READY" : "UNAVAILABLE"));
                        }
                    }
                }
            }
        }
    }

    // Runtime audit is opt-in to avoid changing normal simulation logging.
    const char* auditEnv = std::getenv("V2X_SUMO_PERSON_AUDIT");
    if (auditEnv == nullptr || auditEnv[0] != '1' || auditEnv[1] != '\0')
    {
        return;
    }

    const auto subjectSnapshot =
        m_sumoVruSubjectRegistry.Find(datagram.personId);

    const char* profileName =
        subjectSnapshot.has_value()
            ? VruProfileName(subjectSnapshot->profile)
            : "NotPresent";

    const std::string sumoVClass =
        datagram.sumoVClass.value_or("none");

    const char* eventType =
        datagram.eventType == SumoPersonEventType::Upsert ? "UPSERT" : "REMOVE";

    std::cout
        << "[SUMO_PERSON_AUDIT] ACCEPTED"
        << " event=" << eventType
        << " person_id=" << datagram.personId
        << " simulation_time_us=" << datagram.simulationTimeUs
        << " active_count=" << m_sumoPersonRegistry.Size()
        << " sumo_vclass=" << sumoVClass
        << " vru_profile=" << profileName
        << '\n';
}

const SumoPersonRegistry&
SimulationController::GetSumoPersonRegistry()
{
    return m_sumoPersonRegistry;
}

const SumoVruSubjectRegistry&
SimulationController::GetSumoVruSubjectRegistry()
{
    return m_sumoVruSubjectRegistry;
}

std::optional<
    vanetza_integration::vru::role::VruTransitionResult>
SimulationController::ActivateVruSubject(const std::string& personId)
{
    return m_sumoVruSubjectRegistry.Activate(personId);
}

std::optional<
    vanetza_integration::vru::role::VruTransitionResult>
SimulationController::DeactivateVruSubject(const std::string& personId)
{
    return m_sumoVruSubjectRegistry.Deactivate(personId);
}

std::optional<
    vanetza_integration::vru::role::VruTransitionResult>
SimulationController::SetVruSubjectVbsState(
    const std::string& personId,
    vanetza_integration::vru::role::VbsState state)
{
    return m_sumoVruSubjectRegistry.SetVbsState(personId, state);
}

bool
SimulationController::ApplyVamVruScenarioSubjectConfiguration(
    const std::string& personId)
{
    using VbsState = VamVruScenarioSubjectConfig::VbsState;
    using VruTransitionResult =
        vanetza_integration::vru::role::VruTransitionResult;

    const auto configured = m_vamVruScenarioSubjects.find(personId);
    if (configured == m_vamVruScenarioSubjects.end())
    {
        return true;
    }

    const auto& subject = configured->second;

    if (!subject.activateRole)
    {
        // Configuration validation requires Idle when role activation is off.
        return subject.vbsState == VbsState::Idle;
    }

    const auto roleTransition = ActivateVruSubject(personId);
    if (!roleTransition.has_value() ||
        *roleTransition == VruTransitionResult::Rejected)
    {
        NS_LOG_UNCOND(
            "[VAM_SCENARIO] ROLE_ACTIVATION_REJECTED"
            << " person_id=" << personId);
        return false;
    }

    const auto vbsTransition =
        SetVruSubjectVbsState(personId, subject.vbsState);

    if (!vbsTransition.has_value() ||
        *vbsTransition == VruTransitionResult::Rejected)
    {
        // Fail closed if the second transition unexpectedly fails.
        DeactivateVruSubject(personId);

        NS_LOG_UNCOND(
            "[VAM_SCENARIO] VBS_STATE_REJECTED"
            << " person_id=" << personId);
        return false;
    }

    if (subject.cluster.has_value())
    {
        // Cluster transitions are always applied through the lifecycle API.
        // A rejected creation rolls back the activation, so a subject can
        // never be left active with an undeclared cluster context.
        const auto clusterResult = ApplyVruSubjectClusterLifecycle(
            personId,
            vanetza_integration::vam::CreateCluster{
                subject.cluster->clusterId,
                subject.cluster->information});

        if (!clusterResult.has_value() ||
            (clusterResult->transition != VruTransitionResult::Applied &&
             clusterResult->transition != VruTransitionResult::NoChange))
        {
            DeactivateVruSubject(personId);

            NS_LOG_UNCOND(
                "[VAM_SCENARIO] CLUSTER_CREATION_REJECTED"
                << " person_id=" << personId);
            return false;
        }
    }

    NS_LOG_UNCOND(
        "[VAM_SCENARIO] SUBJECT_ACTIVATED"
        << " person_id=" << personId
        << " station_id=" << subject.stationId
        << " vbs_state=" << static_cast<unsigned int>(subject.vbsState)
        << " cluster=" << (subject.cluster.has_value() ? 1 : 0));

    return true;
}

std::optional<
    vanetza_integration::vam::VruClusterLifecycleResult>
SimulationController::ApplyVruSubjectClusterLifecycle(
    const std::string& personId,
    const vanetza_integration::vam::VruClusterLifecycleEvent& event)
{
    const auto result =
        m_sumoVruSubjectRegistry.ApplyClusterLifecycle(personId, event);

    using vanetza_integration::vru::role::VruTransitionResult;

    const auto& context = result.has_value()
        ? result->nextContext
        : vanetza_integration::vam::VruClusterLifecycleContext{};
    const VruTransitionResult transition = result.has_value()
        ? result->transition
        : VruTransitionResult::Rejected;

    const auto owner = ItsStationIdentityOwner{
        ItsStationIdentityOwnerKind::ItsStation,
        "vam-vru:" + personId};
    const auto stationId =
        ItsStationIdentityAuthority::Instance().FindStationId(owner);

    PacketContext logContext;
    logContext.simulationStep =
        static_cast<std::int64_t>(SimulationContext::simulationStep);
    logContext.simulationTime = Simulator::Now().GetSeconds();
    logContext.timestamp =
        static_cast<std::uint64_t>(Simulator::Now().GetMicroSeconds());
    logContext.senderVehId = personId;
    logContext.senderStationId =
        stationId.has_value() ? *stationId : 0U;

    std::ostringstream message;
    message << "event="
            << VruClusterLifecycleEventName(event)
            << " result="
            << (result.has_value()
                    ? VruTransitionResultName(transition)
                    : "unknown_subject")
            << " phase=" << VruClusterPhaseName(context.phase)
            << " cluster_id=";

    if (context.clusterId.has_value())
    {
        message << static_cast<unsigned>(context.clusterId->value);
    }
    else
    {
        message << "none";
    }

    message << " cardinality=";

    if (context.clusterInformation.has_value())
    {
        message << static_cast<unsigned>(
            context.clusterInformation->clusterCardinalitySize);
    }
    else
    {
        message << "none";
    }

    message << " has_operation="
            << (result.has_value() && result->operation.has_value()
                    ? 1
                    : 0);

    if (result.has_value() && result->operation.has_value())
    {
        const auto& operation = *result->operation;
        message << " operation_join="
                << (operation.clusterJoinInfo.has_value() ? 1 : 0)
                << " operation_leave="
                << (operation.clusterLeaveInfo.has_value() ? 1 : 0)
                << " operation_breakup="
                << (operation.clusterBreakupInfo.has_value() ? 1 : 0)
                << " operation_id_change="
                << (operation.clusterIdChangeTimeInfo.has_value()
                        ? 1
                        : 0);
    }

    V2XWriteLog(
        logContext,
        V2XLogLevel::INFO,
        "VAM",
        "VAM_CLUSTER_TRANSITION",
        message.str());

    return result;
}


void
SimulationController::PruneRetiredVamVruEndpoints()
{
    const std::size_t released = m_vamVruEndpointStore.PruneRetired(
        [](const std::string& personId,
           vanetza_integration::vam::VamPersonPresenceEpoch presenceEpoch)
        {
            return m_vamGenerationScheduler &&
                m_vamGenerationScheduler->HasRetainedRuntimeForPresence(
                    personId, presenceEpoch);
        });

    if (released != 0)
    {
        NS_LOG_UNCOND(
            "[VAM_VRU_ENDPOINT] RETIRED_ENDPOINTS_PRUNED"
            << " released=" << released);
    }
}


void
SimulationController::RunVamGeneration(std::uint64_t referenceTimeUs)
{
    if (!m_vamGenerationScheduler)
    {
        return;
    }

    using namespace vanetza_integration::vam;

    VamGenerationContext context{};
    context.dccTGenVamMs = SimulationContext::vamDccTGenVamMs;
    context.trajectoryInterceptionProbabilityPercent =
        SimulationContext::vamTrajectoryInterceptionProbabilityPercent;
    std::vector<VamGenerationScheduledCandidate> candidates;
    VamGenerationSchedulerReport report{};
    std::string error;

    const bool evaluationAccepted = m_vamGenerationScheduler->EvaluateStep(
        referenceTimeUs,
        m_sumoPersonRegistry,
        m_sumoVruSubjectRegistry,
        VehicleRegistry::Instance(),
        SumoVehicleLifecycleRegistry::Instance(),
        context,
        candidates,
        report,
        error);

    // EvaluateStep may recover a retired abort before returning either a
    // cadence skip or a later evaluation error. Reconcile endpoint ownership
    // before every early return.
    PruneRetiredVamVruEndpoints();

    if (!evaluationAccepted)
    {
        NS_LOG_UNCOND(
            "[VAM_GENERATION] STEP_REJECTED"
            << " reference_sumo_us=" << referenceTimeUs
            << " reason=" << error);
        return;
    }

    if (report.skippedByCadence)
    {
        return;
    }

    NS_LOG_UNCOND(
        "[VAM_GENERATION] STEP_EVALUATED"
        << " reference_sumo_us=" << referenceTimeUs
        << " evaluated=" << report.evaluatedSubjects
        << " candidates=" << candidates.size()
        << " blocked_by_policy=" << report.blockedByPolicy
        << " not_due=" << report.notDue
        << " no_trigger=" << report.noTrigger
        << " suppressed_by_redundancy="
        << report.suppressedByRedundancy
        << " generation_candidates=" << report.generationCandidates
        << " missing_identity=" << report.skippedMissingIdentity
        << " missing_subject=" << report.skippedMissingSubject
        << " pending=" << report.skippedPendingTransactions);

    for (const auto& candidate : candidates)
    {
        if (!candidate.decision.transactionId.has_value())
        {
            continue;
        }

        const auto transactionId =
            *candidate.decision.transactionId;

        NS_LOG_UNCOND(
            "[VAM_GENERATION] CANDIDATE_EVALUATED"
            << " person_id=" << candidate.egoPersonId
            << " station_id=" << candidate.stationId.value
            << " transaction_id=" << transactionId
            << " reason=" << static_cast<unsigned>(candidate.decision.reason)
            << " generation_time_its_us="
            << candidate.input.generationTimeIts.count()

        << " reference_latitude_deg="
        << (candidate.input.referencePosition.latitudeDeg.has_value()
                ? std::to_string(
                      *candidate.input.referencePosition.latitudeDeg)
                : std::string("unavailable"))
        << " reference_longitude_deg="
        << (candidate.input.referencePosition.longitudeDeg.has_value()
                ? std::to_string(
                      *candidate.input.referencePosition.longitudeDeg)
                : std::string("unavailable"))
        << " role_on="
            << (candidate.input.vruRole.role ==
                        vanetza_integration::vru::role::VruRoleStatus::On
                    ? "true" : "false")
            << " vbs_active_standalone="
            << (candidate.input.vruRole.vbs ==
                        vanetza_integration::vru::role::VbsState::ActiveStandalone
                    ? "true" : "false"));

        if (!candidate.transactionHandle.has_value())
        {
            NS_LOG_UNCOND(
                "[VAM_GENERATION] CANDIDATE_HANDLE_MISSING"
                << " person_id=" << candidate.egoPersonId
                << " transaction_id=" << transactionId);
            continue;
        }

        const auto& handle = *candidate.transactionHandle;

        VamVruEmitterEndpoint* endpoint =
            m_vamVruEndpointStore.FindActive(candidate.egoPersonId);

        VamVruRuntime* runtime =
            endpoint == nullptr ? nullptr : endpoint->Runtime();

        if (runtime == nullptr || !runtime->IsInitialized())
        {
            NS_LOG_UNCOND(
                "[VAM_GENERATION] CANDIDATE_TRANSPORT_UNAVAILABLE"
                << " person_id=" << candidate.egoPersonId
                << " station_id=" << candidate.stationId.value
                << " transaction_id=" << transactionId
                << " reason=NO_INITIALIZED_VAM_RUNTIME");

            std::string abortError;

            if (!AbortVamGeneration(handle, abortError))
            {
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] CANDIDATE_ABORT_FAILED"
                    << " person_id=" << candidate.egoPersonId
                    << " station_id=" << candidate.stationId.value
                    << " transaction_id=" << transactionId
                    << " error=" << abortError);
            }
            else
            {
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] CANDIDATE_ABORTED"
                    << " person_id=" << candidate.egoPersonId
                    << " station_id=" << candidate.stationId.value
                    << " transaction_id=" << transactionId
                    << " reason=NO_INITIALIZED_VAM_RUNTIME");
            }

            continue;
        }

        std::string submitError;

        if (!m_vamGenerationScheduler->MarkGenerationSubmitted(
                handle,
                submitError))
        {
            NS_LOG_UNCOND(
                "[VAM_GENERATION] CANDIDATE_SUBMIT_REJECTED"
                << " person_id=" << candidate.egoPersonId
                << " station_id=" << candidate.stationId.value
                << " transaction_id=" << transactionId
                << " error=" << submitError);

            std::string abortError;

            if (!AbortVamGeneration(handle, abortError))
            {
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] CANDIDATE_ABORT_FAILED"
                    << " person_id=" << candidate.egoPersonId
                    << " station_id=" << candidate.stationId.value
                    << " transaction_id=" << transactionId
                    << " error=" << abortError);
            }
            else
            {
                NS_LOG_UNCOND(
                    "[VAM_GENERATION] CANDIDATE_ABORTED"
                    << " person_id=" << candidate.egoPersonId
                    << " station_id=" << candidate.stationId.value
                    << " transaction_id=" << transactionId
                    << " reason=SUBMIT_REJECTED");
            }

            continue;
        }

        auto context = std::make_shared<PacketContext>();
        context->simulationStep =
            static_cast<std::int64_t>(SimulationContext::simulationStep);
        context->simulationTime = Simulator::Now().GetSeconds();
        context->timestamp =
            static_cast<std::uint64_t>(Simulator::Now().GetMicroSeconds());

        context->senderVehId = candidate.egoPersonId;
        context->senderNodeId = endpoint->GetNode()->GetId();
        context->senderStationId = candidate.stationId.value;
        context->packetId =
            PacketIdManager::Instance().NextPacketId();
        context->sequenceId =
            PacketIdManager::Instance().NextSequenceId(
                candidate.egoPersonId,
                PayloadType::VAM);

        // The transport may resolve this completion after the controller has
        // replaced or released the scheduler. Retain only a weak lifetime
        // reference and resolve the transaction only while the originating
        // scheduler still exists.
        const std::weak_ptr<
            vanetza_integration::vam::VamGenerationScheduler>
            schedulerLifetime = m_vamGenerationScheduler;

        const std::int64_t submittedAtNs3Us =
            Simulator::Now().GetMicroSeconds();

        auto completion =
            std::make_shared<TxCompletion>(
                [schedulerLifetime, handle, referenceTimeUs, submittedAtNs3Us](
                    const TxCompletionResult& result)
                {
                    const auto scheduler = schedulerLifetime.lock();

                    if (!scheduler)
                    {
                        NS_LOG_UNCOND(
                            "[VAM_GENERATION] CANDIDATE_COMPLETE_SKIPPED"
                            << " person_id=" << handle.PersonId()
                            << " transaction_id="
                            << handle.TransactionId()
                            << " reason=SCHEDULER_LIFETIME_EXPIRED");
                        return;
                    }

                    bool success =
                        result.status == TxCompletionStatus::Success;
                    std::int64_t confirmedAtMs = 0;
                    std::string mappingError;

                    if (success &&
                        !VamLogicalClock::ResolveTxConfirmationTimeMs(
                            referenceTimeUs,
                            submittedAtNs3Us,
                            result.completedAtSimUs,
                            confirmedAtMs,
                            mappingError))
                    {
                        success = false;
                    }

                    const std::string terminalReason =
                        mappingError.empty()
                            ? result.reason
                            : "vam_tx_time_mapping_failed: " + mappingError;

                    std::string completionError;

                    if (scheduler->CompleteGeneration(
                            handle,
                            success,
                            confirmedAtMs,
                            completionError))
                    {
                        NS_LOG_UNCOND(
                            "[VAM_GENERATION] CANDIDATE_COMPLETED"
                            << " person_id=" << handle.PersonId()
                            << " transaction_id="
                            << handle.TransactionId()
                            << " result="
                            << (success ? "SUCCESS" : "FAILED")
                            << " confirmed_at_sumo_ms=" << confirmedAtMs
                            << " completed_at_ns3_us="
                            << result.completedAtSimUs
                            << " reason=" << terminalReason
                            << " baseline="
                            << (success ? "COMMITTED" : "UNCHANGED"));
                    }
                    else
                    {
                        NS_LOG_UNCOND(
                            "[VAM_GENERATION] CANDIDATE_COMPLETE_FAILED"
                            << " person_id=" << handle.PersonId()
                            << " transaction_id="
                            << handle.TransactionId()
                            << " result="
                            << (success ? "SUCCESS" : "FAILED")
                            << " reason=" << terminalReason
                            << " error=" << completionError);
                    }
                });

        // The selected traffic class is an explicit local configuration
        // choice; this value is not asserted to be a normative default.
        constexpr uint8_t vamTrafficClass = 0;

        const bool submitted =
            runtime->Send(
                context,
                candidate.input,
                candidate.decision.includeLowFrequencyContainer,
                vamTrafficClass,
                completion);

        if (!submitted)
        {
            // VamService reports encode and transport rejections through the
            // completion handle. Early runtime failures do not, so resolve the
            // submitted transaction here. Completion is exactly-once.
            completion->Complete({
                TxCompletionStatus::Failure,
                Simulator::Now().GetMicroSeconds(),
                context->reason.empty()
                    ? "vam_runtime_send_failed"
                    : context->reason});

            NS_LOG_UNCOND(
                "[VAM_GENERATION] CANDIDATE_TRANSPORT_FAILED"
                << " person_id=" << candidate.egoPersonId
                << " station_id=" << candidate.stationId.value
                << " transaction_id=" << transactionId
                << " packet_id=" << context->packetId
                << " reason=" << context->reason);
            continue;
        }

        NS_LOG_UNCOND(
            "[VAM_GENERATION] CANDIDATE_SUBMITTED"
            << " person_id=" << candidate.egoPersonId
            << " station_id=" << candidate.stationId.value
            << " transaction_id=" << transactionId
            << " packet_id=" << context->packetId
            << " sequence_id=" << context->sequenceId
            << " btp_port=" << kVamBtpPort
            << " its_aid=" << kVamItsAid
            << " include_low_frequency_container="
            << (candidate.decision.includeLowFrequencyContainer
                    ? "true" : "false")
            << " btp_tx=" << (submitted ? "ACCEPTED" : "FAILED"));
    }

    // Every accepted candidate now has a submitted VAM transaction whose
    // asynchronous completion commits or aborts the generation baseline.
}

void
SimulationController::HandleSumoStepComplete(std::uint64_t referenceTimeUs)
{
    RunCpmPerception(referenceTimeUs);

    std::string clockError;
    if (!VamLogicalClock::Instance().ObserveSumoStep(
            referenceTimeUs,
            Simulator::Now().GetMicroSeconds(),
            clockError))
    {
        NS_LOG_UNCOND(
            "[VAM_CLOCK] STEP_REJECTED reference_sumo_us="
            << referenceTimeUs
            << " reason=" << clockError);
        return;
    }

    RunVamGeneration(referenceTimeUs);
}


void
SimulationController::HandleDenmEventFromSumo(
    const DenmScenarioEvent& event)
{
    const uint64_t ingestSimUs =
        static_cast<uint64_t>(
            Simulator::Now().GetMicroSeconds());

    const uint64_t ingestMonotonicUs =
        static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());

    std::cout
        << "[DENM_EVENT_INGEST]"
        << " vehicle=" << event.vehicleId
        << " event=" << event.eventId
        << " trigger_us=" << event.triggerTimeUs
        << " ingest_sim_us=" << ingestSimUs
        << " ingest_monotonic_us=" << ingestMonotonicUs
        << '\n';

    DenmScenarioEvent resolvedEvent = event;
    std::optional<Wgs84Position> suppliedGeodetic =
        event.geodeticPosition;

    // The bridge publishes the vehicle state immediately before its DENM
    // event. Reuse it only when that projected sample matches the event.
    if (!suppliedGeodetic.has_value())
    {
        VehicleState* vehicle =
            VehicleRegistry::Instance().GetByVehId(event.vehicleId);

        if (vehicle != nullptr &&
            std::abs(vehicle->mobility.position.x - event.x) <= 0.002 &&
            std::abs(vehicle->mobility.position.y - event.y) <= 0.002 &&
            vehicle->mobility.geodeticPosition.has_value())
        {
            const auto& sample = *vehicle->mobility.geodeticPosition;
            suppliedGeodetic = Wgs84Position{
                sample.latitudeDeg,
                sample.longitudeDeg
            };
        }
    }

    Wgs84Position resolvedGeodetic{};
    std::string geodeticError;
    if (!SumoGeodeticTransform::ResolveWgs84(
            suppliedGeodetic,
            SimulationContext::sumoProjection,
            SumoProjectedPosition{event.x, event.y},
            resolvedGeodetic,
            geodeticError))
    {
        std::cout
            << "[DENM_EVENT_REJECTED]"
            << " vehicle=" << event.vehicleId
            << " event=" << event.eventId
            << " reason=INVALID_GEODETIC_POSITION"
            << " detail=" << geodeticError
            << '\n';
        return;
    }

    resolvedEvent.geodeticPosition = resolvedGeodetic;
    if (!m_denmScenarioEvents.AddEvent(resolvedEvent))
    {
        std::cout
            << "[DENM_EVENT_REJECTED]"
            << " vehicle=" << event.vehicleId
            << " event=" << event.eventId
            << " reason=EVENT_SOURCE_REJECTED"
            << '\n';
    }
}

std::size_t
SimulationController::DenmScenarioEventCount()
{
    return m_denmScenarioEvents.EventCount();
}

std::size_t
SimulationController::PendingDenmScenarioEventCount()
{
    return m_denmScenarioEvents.PendingEventCount();
}

void
SimulationController::ResetDenmScenarioEvents()
{
    m_denmScenarioEvents.Clear();
}

} // namespace ns3
