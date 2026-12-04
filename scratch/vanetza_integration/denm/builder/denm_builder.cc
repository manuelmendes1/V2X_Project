#include "denm_builder.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/sumo_adapter/sumo_geodetic_transform.h"
#include "vanetza_integration/core/v2x_log.h"

#include "ns3/simulator.h"

#include <limits>

namespace ns3
{

DenmGenerationContext
DenmBuilder::Build(
    VehicleState& vehicle,
    const DenmTriggerRequest& request,
    const DenmLifecycleResult& lifecycleResult)
{
    DenmGenerationContext context{};

    context.packetContext =
        std::make_shared<PacketContext>();

    PacketContext& pkt =
        *context.packetContext;

    const auto now =
        Simulator::Now();

    pkt.simulationStep =
        SimulationContext::simulationStep;

    pkt.simulationTime =
        now.GetSeconds();

    pkt.timestamp =
        now.GetMicroSeconds();

    pkt.senderVehId =
        vehicle.identity.vehId;

    pkt.senderNodeId =
        vehicle.identity.nodeId;

    pkt.senderStationId =
        vehicle.identity.stationId;

    pkt.ClearExecutionState();
    pkt.payload.Clear();

    //----------------------------------------------------------------------
    // DENM lifecycle is decided before generation.
    //
    // Builder MUST NOT allocate ActionID.
    // DenmLifecycleManager is the lifecycle authority.
    //----------------------------------------------------------------------

    if (request.vehicleId != vehicle.identity.vehId ||
        lifecycleResult.actionId.originatingStationId !=
            vehicle.identity.stationId ||
        lifecycleResult.actionId.sequenceNumber == 0)
    {
        V2XWriteLog(
            pkt,
            V2XLogLevel::ERROR,
            "DENM",
            "LIFECYCLE_INPUT_FAIL",
            "trigger/lifecycle identity mismatch");

        return context;
    }

    context.denmInput.action =
        lifecycleResult.action;

    context.denmInput.actionId =
        lifecycleResult.actionId;

    ItsTimestamp detection{};
    ItsTimestamp reference{};
    std::string itsTimeError;
    const auto nowUs = now.GetMicroSeconds();
    if (!SimulationContext::itsEpoch.has_value() || nowUs < 0 ||
        request.triggerTimestampUs > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        !ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch,
            static_cast<std::int64_t>(request.triggerTimestampUs),
            detection,
            itsTimeError) ||
        !ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch,
            nowUs,
            reference,
            itsTimeError))
    {
        V2XWriteLog(
            pkt,
            V2XLogLevel::ERROR,
            "DENM",
            "TRIGGER_TIME_FAIL",
            "ITS time unavailable: " + itsTimeError);

        pkt.MarkFailure();
        pkt.reason = "denm_its_time_unavailable";
        context.denmInput.actionId.sequenceNumber = 0;
        return context;
    }

    if (detection.millisecondsIts > reference.millisecondsIts)
    {
        V2XWriteLog(
            pkt,
            V2XLogLevel::ERROR,
            "DENM",
            "TRIGGER_TIME_FAIL",
            "DENM detection time follows its reference time");

        pkt.MarkFailure();
        pkt.reason = "denm_detection_after_reference";
        context.denmInput.actionId.sequenceNumber = 0;
        return context;
    }

    pkt.itsTimestampMs = reference.millisecondsIts;
    context.denmInput.detectionTimeItsMs =
        static_cast<std::uint64_t>(detection.millisecondsIts);
    context.denmInput.referenceTimeItsMs =
        static_cast<std::uint64_t>(reference.millisecondsIts);

    //----------------------------------------------------------------------
    // Event position.
    //
    // This follows the same simulation-coordinate contract already used
    // by CAM. Conversion/quantization into ETSI ASN.1 belongs to the codec.
    //----------------------------------------------------------------------

    // Resolve the event using the same WGS84 authority as CAM and
    // GeoNetworking. Local Cartesian metres must never be treated as degrees.
    Wgs84Position geodetic{};
    std::string geodeticError;
    if (!SumoGeodeticTransform::ResolveWgs84(
            request.geodeticPosition,
            SimulationContext::sumoProjection,
            SumoProjectedPosition{request.x, request.y},
            geodetic,
            geodeticError))
    {
        pkt.MarkFailure();
        pkt.reason = "invalid_event_geodetic_position";
        context.denmInput.actionId.sequenceNumber = 0;

        V2XWriteLog(
            pkt,
            V2XLogLevel::ERROR,
            "DENM",
            "POSITION_RESOLUTION_FAIL",
            geodeticError);
        return context;
    }

    context.denmInput.eventPosition.latitude = geodetic.latitudeDeg;
    context.denmInput.eventPosition.longitude = geodetic.longitudeDeg;

    //----------------------------------------------------------------------
    // Minimal valid SituationContainer baseline.
    //----------------------------------------------------------------------

    context.denmInput.informationQuality = 1;

    context.denmInput.eventType.causeCode =
        static_cast<uint16_t>(request.causeCode);

    context.denmInput.eventType.subCauseCode =
        0;

    // The trigger/lifecycle layer owns the validity duration in
    // milliseconds. Preserve it in the neutral model; the DENM codec
    // converts it to the ETSI ValidityDuration unit (whole seconds) and
    // validates the 0..86400 s ASN.1 range.
    constexpr uint64_t kMaxValidityDurationMs = 86400ULL * 1000ULL;
    if (request.validityDurationMs > kMaxValidityDurationMs)
    {
        pkt.MarkFailure();
        pkt.reason = "denm_validity_duration_out_of_range";
        context.denmInput.actionId.sequenceNumber = 0;

        V2XWriteLog(
            pkt,
            V2XLogLevel::ERROR,
            "DENM",
            "VALIDITY_DURATION_FAIL",
            "validityDurationMs exceeds 86400 seconds");

        return context;
    }

    if (request.validityDurationMs > 0)
    {
        context.denmInput.validityDurationMs =
            static_cast<uint32_t>(request.validityDurationMs);
    }

    //----------------------------------------------------------------------
    // ETSI StationType: passengerCar = 5.
    //----------------------------------------------------------------------

    context.denmInput.stationType = 5;

    return context;
}

} // namespace ns3
