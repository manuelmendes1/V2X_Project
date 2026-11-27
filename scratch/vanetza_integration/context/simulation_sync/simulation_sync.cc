#include "simulation_sync.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/vehicle_factory/vehicle_factory.h"
#include "vanetza_integration/context/vehicle_mobility/vehicle_mobility_updater/vehicle_mobility_updater.h"
#include "vanetza_integration/context/vehicle_registry/vehicle_registry.h"
#include "vanetza_integration/context/vehicle_state_updater/vehicle_state_updater.h"

namespace ns3{

bool SimulationSync::m_pendingStep = false;

void SimulationSync::ProcessVehicle(const VehicleState& parsedVs){
    auto& registry = VehicleRegistry::Instance();

    // Capture lifecycle state before CreateOrGet materializes a new entry.
    const bool vehicleAlreadyExists =
        registry.Exists(parsedVs.identity.vehId);

    // Obtain the persistent state before provisioning the runtime.
    VehicleState* state = registry.CreateOrGet(
        SimulationContext::simulationStep,
        parsedVs.identity.vehId);

    if (!state){
        return;
    }

    // Apply the first SUMO observation, including WGS84, before
    // VehicleBuilder initializes VanetzaRuntime and its position provider.
    VehicleStateUpdater::Apply(*state, parsedVs);

    // The persistent state now contains the first mobility observation.
    // VehicleBuilder reuses this same registry entry.
    if (!vehicleAlreadyExists){
        VehicleFactory::CreateVehicle(parsedVs.identity.vehId);
    }

    // Apply the accepted position to the ns-3 mobility model.
    VehicleMobilityUpdater::Apply(*state);

    // At least one SUMO update is now ready.
    NotifyStepReceived();
}

void SimulationSync::NotifyStepReceived()
{
    m_pendingStep = true;
}

bool SimulationSync::HasPendingStep()
{
    return m_pendingStep;
}

void SimulationSync::ClearPendingStep()
{
    m_pendingStep = false;
}

} // namespace ns3
