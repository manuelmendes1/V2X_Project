#include "cam_reception.h"

#include "vanetza_integration/context/neighbor/neighbor_manager.h"
#include "vanetza_integration/core/v2x_log.h"

namespace ns3 {

    void CamReception::Process(PacketContext& ctx, const CamMessage& msg, VehicleState& receiver, const VehicleState& sender) {
        //======================================================================
        // RECEPTION
        //======================================================================

        //======================================================================
        // Update neighbour table
        //
        // Every delivered CAM refreshes the receiver's view of the sender.
        // The table stores the CAM position as reported on the wire; the
        // observer label identifies the station that owns the table.
        //======================================================================

        NeighborManager::UpdateNeighbor(
            receiver.neighbors,
            msg.stationId,
            msg.latitude,
            msg.longitude,
            msg.speed,
            msg.heading,
            ctx.simulationStep,
            receiver.identity.vehId);
    }

} // namespace ns3
