#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "vanetza/common/clock.hpp"
#include "vanetza_integration/sumo_adapter/sumo_geodetic_transform.h"

namespace SimulationContext
{
    extern uint64_t simulationStep;

    extern uint64_t packetCounter;

    // Configured ITS absolute start time for the simulation.
    // Empty means no explicit ITS time has been configured.
    extern std::string itsStartTime;
    extern std::optional<vanetza::Clock::time_point> itsEpoch;

    bool ConfigureItsTime(const std::string& utc, std::string& error);
    void ClearItsTime() noexcept;
    extern std::string vehiclePkiRunDirectory;
    extern std::string cpmPkiDirectory;
    extern std::string spatemPkiDirectory;
    extern std::string vehicleRevocationDirectory;
    extern std::string spatemRevocationDirectory;
    extern std::string cpmRevocationDirectory;

    // Optional authoritative projection metadata loaded from SUMO <location>.
    extern std::optional<ns3::SumoUtmWgs84ProjectionConfig> sumoProjection;
}
