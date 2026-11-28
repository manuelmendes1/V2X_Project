#include "cam_builder.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/cam/validation/cam_validator.h"
#include "vanetza_integration/sumo_adapter/sumo_geodetic_transform.h"

#include "ns3/simulator.h"

#include <limits>
#include <memory>

namespace ns3 {

    std::optional<CamGenerationContext>
    CamBuilder::Build(const VehicleState& vehicle) {

        std::optional<Wgs84Position> suppliedGeodetic;
        if (vehicle.mobility.geodeticPosition.has_value())
        {
            const auto& sample = *vehicle.mobility.geodeticPosition;
            suppliedGeodetic = Wgs84Position{
                sample.latitudeDeg,
                sample.longitudeDeg
            };
        }

        Wgs84Position geodetic{};
        std::string geodeticError;
        if (!SumoGeodeticTransform::ResolveWgs84(
                suppliedGeodetic,
                SimulationContext::sumoProjection,
                SumoProjectedPosition{
                    vehicle.mobility.position.x,
                    vehicle.mobility.position.y
                },
                geodetic,
                geodeticError) ||
            !CamValidator::ValidateWgs84(
                geodetic.latitudeDeg,
                geodetic.longitudeDeg))
        {
            return std::nullopt;
        }

        CamGenerationContext ctx{};

        //=========================================================================
        // Packet Context
        //=========================================================================

        ctx.packetContext = std::make_shared<PacketContext>();

        PacketContext& pkt = *ctx.packetContext;

        //-------------------------------------------------------------------------
        // Identidade da simulação
        //-------------------------------------------------------------------------

        const auto now = Simulator::Now();

        pkt.simulationStep = SimulationContext::simulationStep;
        pkt.simulationTime = now.GetSeconds();

        // Timestamp temporal imutável do PacketContext.
        // A unidade é microssegundos do relógio de simulação ns-3.
        pkt.timestamp = now.GetMicroSeconds();

        //-------------------------------------------------------------------------
        // Identidade do pacote
        //-------------------------------------------------------------------------
        //
        // packetId / vehiclePacketId / sequenceId são atribuídos exclusivamente
        // pelo PacketIdManager em CamService::GenerateRawPayload().

        //-------------------------------------------------------------------------
        // Identidade do veículo
        //-------------------------------------------------------------------------

        pkt.senderVehId = vehicle.identity.vehId;
        pkt.senderNodeId = vehicle.identity.nodeId;
        pkt.senderStationId = vehicle.identity.stationId;

        //-------------------------------------------------------------------------
        // Estado inicial do contexto
        //
        // O CamBuilder apenas constrói o contexto. A pipeline é iniciada pelo
        // CamService através de PacketContext::AdvancePipeline().
        //-------------------------------------------------------------------------

        pkt.pipelineStep = 0;
        pkt.pipelineTotal = 0;
        pkt.pipelineStage = PipelineStage::NONE;
        pkt.pipelineResult = PipelineResult::NONE;

        pkt.reason.clear();
        pkt.durationUs = 0;

        //-------------------------------------------------------------------------
        // Payload
        //-------------------------------------------------------------------------

        pkt.payload.Clear();

        //=========================================================================
        // CAM Input
        //=========================================================================

        ctx.camInput.stationId = vehicle.identity.stationId;
        ctx.camInput.latitude = geodetic.latitudeDeg;
        ctx.camInput.longitude = geodetic.longitudeDeg;
        ctx.camInput.speed = vehicle.mobility.speed;
        ctx.camInput.heading = vehicle.mobility.heading;
        ctx.camInput.acceleration = vehicle.mobility.accel;

        //-------------------------------------------------------------------------
        // ETSI GenerationDeltaTime
        //
        // Tempo de geração da CAM em milissegundos (mod 65536),
        // conforme EN 302 637-2.
        //-------------------------------------------------------------------------

        ItsTimestamp itsTimestamp{};
        std::string itsTimeError;
        if (!SimulationContext::itsEpoch.has_value() ||
            now.GetMicroSeconds() > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            !ItsTimeConverter::Resolve(
                *SimulationContext::itsEpoch,
                static_cast<std::int64_t>(now.GetMicroSeconds()),
                itsTimestamp,
                itsTimeError))
        {
            pkt.MarkFailure();
            pkt.reason = "cam_its_time_unavailable";
            return std::nullopt;
        }

        pkt.itsTimestampMs = itsTimestamp.millisecondsIts;
        ctx.camInput.generationDeltaTime = itsTimestamp.generationDeltaTime;

        //=========================================================================
        // Security Context
        //=========================================================================

        ctx.security.privateKey = vehicle.security.privateKey;
        ctx.security.certificate = vehicle.security.certificate;

        return ctx;
    }

} // namespace ns3
