#include "simulation_context.h"

#include "vanetza_integration/context/its_time/its_start_time_parser.h"

namespace SimulationContext
{

    uint64_t simulationStep = 0;

    uint64_t packetCounter = 0;

    std::string itsStartTime;
    std::optional<vanetza::Clock::time_point> itsEpoch;
    std::string vehiclePkiRunDirectory;
    std::string cpmPkiDirectory;
    std::string spatemPkiDirectory;
    std::string vehicleRevocationDirectory;
    std::string spatemRevocationDirectory;
    std::string cpmRevocationDirectory;
    std::optional<ns3::SumoUtmWgs84ProjectionConfig> sumoProjection;

    bool ConfigureItsTime(const std::string& utc, std::string& error)
    {
        if (utc.empty())
        {
            itsStartTime.clear();
            itsEpoch.reset();
            error.clear();
            return true;
        }

        vanetza::Clock::time_point parsed{};
        if (!ItsStartTimeParser::ParseUtc(utc, parsed, error))
        {
            return false;
        }

        itsStartTime = utc;
        itsEpoch = parsed;
        error.clear();
        return true;
    }

    void ClearItsTime() noexcept
    {
        itsStartTime.clear();
        itsEpoch.reset();
    }

}
