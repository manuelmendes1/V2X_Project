#include "simulation_context.h"

namespace SimulationContext
{

    uint64_t simulationStep = 0;

    uint64_t packetCounter = 0;

    std::string itsStartTime;
    std::string vehiclePkiRunDirectory;
    std::string cpmPkiDirectory;
    std::string spatemPkiDirectory;
    std::string vehicleRevocationDirectory;
    std::string spatemRevocationDirectory;
    std::string cpmRevocationDirectory;
    std::optional<ns3::SumoUtmWgs84ProjectionConfig> sumoProjection;

}
