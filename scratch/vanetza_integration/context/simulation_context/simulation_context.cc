#include "simulation_context.h"

#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <filesystem>

namespace SimulationContext
{

    uint64_t simulationStep = 0;

    uint64_t packetCounter = 0;

    std::string itsStartTime;
    bool vehicleRxOnly = false;
    bool sremSsemResponderEnabled = false;
    std::optional<vanetza::Clock::time_point> itsEpoch;
    std::string vehiclePkiRunDirectory;
    std::string cpmPkiDirectory;
    std::string spatemPkiDirectory;
    std::string vamPkiDirectory;
    std::string vamCredentialMapFile;
    std::string vehicleRevocationDirectory;
    std::string spatemRevocationDirectory;
    std::string cpmRevocationDirectory;
    std::string vamRevocationDirectory;
    std::optional<std::uint32_t> vamDccTGenVamMs;
    std::optional<double> vamTrajectoryInterceptionProbabilityPercent;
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

    std::string ResolvePkiRunDirectory(
        const std::string& directory,
        const std::string& runtimeSubdirectory,
        const std::string& requiredArtifact)
    {
        if (directory.empty() ||
            runtimeSubdirectory.empty() ||
            requiredArtifact.empty())
        {
            return directory;
        }

        namespace fs = std::filesystem;

        std::error_code ec;
        const fs::path configured(directory);

        if (fs::is_regular_file(configured / requiredArtifact, ec))
        {
            return directory;
        }

        const fs::path runtimeDirectory =
            configured / runtimeSubdirectory;

        ec.clear();

        if (fs::is_regular_file(
                runtimeDirectory / requiredArtifact,
                ec))
        {
            return runtimeDirectory.string();
        }

        // Do not guess: the caller's validator reports the missing artifact
        // against the configured path.
        return directory;
    }

}
