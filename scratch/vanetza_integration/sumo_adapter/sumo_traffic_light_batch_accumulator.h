#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sumo_traffic_light_parser.h"

namespace ns3
{

struct SumoTrafficLightBatch
{
    uint64_t timestampUs = 0;
    std::vector<SumoTrafficLightState> states;
};

class SumoTrafficLightBatchAccumulator
{
public:
    explicit SumoTrafficLightBatchAccumulator(
        std::string expectedTrafficLightId);

    bool AddState(
        const SumoTrafficLightState& state,
        std::string& error);

    // Builds output transactionally. On failure, output is unchanged.
    // A successful Complete() must be followed by Commit() only after
    // the SPATEM candidate builder has also been constructed successfully.
    bool Complete(
        const SumoTrafficLightStepComplete& marker,
        SumoTrafficLightBatch& output,
        std::string& error);

    bool Commit(
        uint64_t timestampUs,
        std::string& error);

    // Abandon the current staged/completed batch without changing the
    // last successfully committed timestamp.
    void Abort();

    // Start a new simulation epoch while retaining the configured TLS.
    void Reset();

private:
    struct BatchMetadata
    {
        uint32_t phaseIndex = 0;
        double phaseDuration = 0.0;
        double nextSwitch = 0.0;
        int32_t programId = 0;
    };

    static bool ResolveTimestamp(
        double simulationTime,
        uint64_t& timestampUs);

    static bool SameMetadata(
        const BatchMetadata& left,
        const BatchMetadata& right);

    void ClearPending();

    std::string m_expectedTrafficLightId;

    std::optional<uint64_t> m_pendingTimestamp;
    std::optional<BatchMetadata> m_pendingMetadata;
    std::map<uint32_t, SumoTrafficLightState> m_pendingStates;

    bool m_pendingInvalid = false;
    std::optional<uint64_t> m_completedTimestamp;
    std::optional<uint64_t> m_lastCommittedTimestamp;
};

} // namespace ns3
