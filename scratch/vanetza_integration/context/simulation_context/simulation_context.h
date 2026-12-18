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
    // Explicit vehicle receive-only policy; disabled by default.
    extern bool vehicleRxOnly;
    // Explicit SSEM responder policy for validated SREM requests;
    // disabled by default.
    extern bool sremSsemResponderEnabled;
    extern std::optional<vanetza::Clock::time_point> itsEpoch;

    bool ConfigureItsTime(const std::string& utc, std::string& error);
    void ClearItsTime() noexcept;
    extern std::string vehiclePkiRunDirectory;
    extern std::string cpmPkiDirectory;
    extern std::string spatemPkiDirectory;
    extern std::string vamPkiDirectory;
    extern std::string vamCredentialMapFile;
    extern std::string vehicleRevocationDirectory;
    extern std::string spatemRevocationDirectory;
    extern std::string cpmRevocationDirectory;
    extern std::string vamRevocationDirectory;

    // Explicit scenario-owned inputs for the VBS generation context.
    // An unset value keeps the manager's own contract (no invented default).
    extern std::optional<std::uint32_t> vamDccTGenVamMs;
    extern std::optional<double>
        vamTrajectoryInterceptionProbabilityPercent;

    // Optional authoritative projection metadata loaded from SUMO <location>.
    extern std::optional<ns3::SumoUtmWgs84ProjectionConfig> sumoProjection;

    // Resolves a PKI run directory that may either be the runtime directory
    // itself or the generated run root containing it.
    //
    //   directory/requiredArtifact exists        -> directory
    //   directory/runtimeSubdir/requiredArtifact -> directory/runtimeSubdir
    //   otherwise                                -> directory (unchanged)
    //
    // The fallback is deliberate: callers keep their existing explicit
    // missing-artifact diagnostics instead of guessing a path. Empty input
    // stays empty.
    std::string ResolvePkiRunDirectory(
        const std::string& directory,
        const std::string& runtimeSubdirectory,
        const std::string& requiredArtifact);
}
