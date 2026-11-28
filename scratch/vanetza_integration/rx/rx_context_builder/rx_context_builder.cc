#include "rx_context_builder.h"

#include "vanetza_integration/context/vehicle_state.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"

#include <ns3/simulator.h>

using namespace ns3;

PacketContext RxContextBuilder::Build(uint16_t destinationPort, const VehicleState& receiver) {

    PacketContext ctx;

    // ------------------------------------------------------------------
    // Simulation
    // ------------------------------------------------------------------

    const auto now = Simulator::Now();

    ctx.simulationStep = SimulationContext::simulationStep;
    ctx.simulationTime = now.GetSeconds();

    // Timestamp temporal imutável do PacketContext RX.
    // A unidade é microssegundos do relógio de simulação ns-3.
    ctx.timestamp = now.GetMicroSeconds();

    ItsTimestamp itsTimestamp{};
    std::string itsTimeError;
    const auto nowUs = now.GetMicroSeconds();
    if (!SimulationContext::itsEpoch.has_value() || nowUs < 0 ||
        !ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch,
            nowUs,
            itsTimestamp,
            itsTimeError))
    {
        ctx.itsTimestampMs = -1;
        ctx.MarkFailure();
        ctx.reason = "rx_its_time_unavailable";
        return ctx;
    }
    ctx.itsTimestampMs = itsTimestamp.millisecondsIts;

    // ------------------------------------------------------------------
    // Receiver
    // ------------------------------------------------------------------

    // receiverNodeId is routing/input information used by RxContext to
    // resolve the authoritative receiver identity. The remaining receiver
    // identity fields are established and validated exclusively by RxContext.
    ctx.receiverNodeId = receiver.identity.nodeId;

    // ------------------------------------------------------------------
    // Informação disponível proveniente do BTP
    // ------------------------------------------------------------------

    ctx.btpDestinationPort = destinationPort;
    ctx.reason = "BTP dst_port=" + std::to_string(destinationPort);

    return ctx;
}
