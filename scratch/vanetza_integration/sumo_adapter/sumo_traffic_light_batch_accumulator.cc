#include "sumo_traffic_light_batch_accumulator.h"

#include <cmath>
#include <cctype>
#include <limits>
#include <utility>

namespace ns3
{

SumoTrafficLightBatchAccumulator::
    SumoTrafficLightBatchAccumulator(
        std::string expectedTrafficLightId)
    : m_expectedTrafficLightId(
          std::move(expectedTrafficLightId))
{
}

bool
SumoTrafficLightBatchAccumulator::ResolveTimestamp(
    double simulationTime,
    uint64_t& timestampUs)
{
    if (!std::isfinite(simulationTime) ||
        simulationTime < 0.0)
    {
        return false;
    }

    const long double exact =
        static_cast<long double>(simulationTime) * 1000000.0L;

    const long double maximum =
        static_cast<long double>(
            std::numeric_limits<uint64_t>::max());

    if (!std::isfinite(exact) ||
        exact < 0.0L ||
        exact > maximum - 0.5L)
    {
        return false;
    }

    const long double rounded = std::round(exact);

    // SUMO_TLS serializes simulationTime with microsecond precision.
    // Allow only floating-point representation error, not a different
    // logical simulation timestamp.
    if (std::fabs(exact - rounded) > 0.25L ||
        rounded > maximum)
    {
        return false;
    }

    timestampUs = static_cast<uint64_t>(rounded);
    return true;
}

bool
SumoTrafficLightBatchAccumulator::SameMetadata(
    const BatchMetadata& left,
    const BatchMetadata& right)
{
    return left.phaseIndex == right.phaseIndex &&
           left.phaseDuration == right.phaseDuration &&
           left.nextSwitch == right.nextSwitch &&
           left.programId == right.programId;
}

void
SumoTrafficLightBatchAccumulator::ClearPending()
{
    m_pendingTimestamp.reset();
    m_pendingMetadata.reset();
    m_pendingStates.clear();
    m_pendingInvalid = false;
    m_completedTimestamp.reset();
}

bool
SumoTrafficLightBatchAccumulator::AddState(
    const SumoTrafficLightState& state,
    std::string& error)
{
    uint64_t timestampUs = 0;

    if (!ResolveTimestamp(state.simulationTime, timestampUs))
    {
        if (m_pendingTimestamp)
        {
            m_pendingInvalid = true;
        }

        error = "invalid_or_unrepresentable_simulation_timestamp";
        return false;
    }

    // A new SUMO timestamp starts a new batch. An unterminated previous
    // batch is discarded; states from different cycles are never combined.
    if (!m_pendingTimestamp ||
        timestampUs != *m_pendingTimestamp)
    {
        ClearPending();
        m_pendingTimestamp = timestampUs;
    }

    if (m_expectedTrafficLightId.empty())
    {
        m_pendingInvalid = true;
        error = "expected_traffic_light_id_is_empty";
        return false;
    }

    if (state.trafficLightId != m_expectedTrafficLightId)
    {
        m_pendingInvalid = true;
        error = "unexpected_traffic_light_id";
        return false;
    }

    if (state.linkIndex > 255U)
    {
        m_pendingInvalid = true;
        error = "link_index_out_of_spatem_signal_group_range";
        return false;
    }

    if (state.rawState == '\0' ||
        std::isspace(static_cast<unsigned char>(state.rawState)) ||
        !std::isfinite(state.phaseDuration) ||
        state.phaseDuration < 0.0 ||
        !std::isfinite(state.nextSwitch) ||
        state.nextSwitch < 0.0 ||
        state.programId < 0)
    {
        m_pendingInvalid = true;
        error = "invalid_traffic_light_state_metadata";
        return false;
    }

    const BatchMetadata metadata{
        state.phaseIndex,
        state.phaseDuration,
        state.nextSwitch,
        state.programId
    };

    if (!m_pendingMetadata)
    {
        m_pendingMetadata = metadata;
    }
    else if (!SameMetadata(*m_pendingMetadata, metadata))
    {
        m_pendingInvalid = true;
        error = "inconsistent_traffic_light_batch_metadata";
        return false;
    }

    const auto insertion =
        m_pendingStates.emplace(state.linkIndex, state);

    if (!insertion.second)
    {
        m_pendingInvalid = true;
        error = "duplicate_link_index";
        return false;
    }

    error.clear();
    return true;
}

bool
SumoTrafficLightBatchAccumulator::Complete(
    const SumoTrafficLightStepComplete& marker,
    SumoTrafficLightBatch& output,
    std::string& error)
{
    const auto reject =
        [this, &error](const char* reason)
        {
            error = reason;
            ClearPending();
            return false;
        };

    if (marker.trafficLightId != m_expectedTrafficLightId)
    {
        return reject("step_marker_traffic_light_id_mismatch");
    }

    if (marker.expectedLinkCount == 0 ||
        marker.expectedLinkCount > 256U)
    {
        return reject("invalid_expected_link_count");
    }

    if (!m_pendingTimestamp)
    {
        return reject("no_pending_traffic_light_batch");
    }

    if (marker.timestampUs != *m_pendingTimestamp)
    {
        return reject("step_marker_timestamp_mismatch");
    }

    if (m_lastCommittedTimestamp &&
        marker.timestampUs <= *m_lastCommittedTimestamp)
    {
        return reject("traffic_light_batch_timestamp_not_monotonic");
    }

    if (m_pendingInvalid)
    {
        return reject("pending_traffic_light_batch_is_invalid");
    }

    if (!m_pendingMetadata)
    {
        return reject("pending_traffic_light_batch_has_no_metadata");
    }

    if (m_pendingStates.size() != marker.expectedLinkCount)
    {
        return reject("traffic_light_batch_link_count_mismatch");
    }

    SumoTrafficLightBatch candidate;
    candidate.timestampUs = marker.timestampUs;
    candidate.states.reserve(marker.expectedLinkCount);

    for (uint32_t index = 0;
         index < marker.expectedLinkCount;
         ++index)
    {
        const auto found = m_pendingStates.find(index);

        if (found == m_pendingStates.end())
        {
            return reject("traffic_light_batch_link_index_missing");
        }

        candidate.states.push_back(found->second);
    }

    // Publish output only after every validation succeeds.
    output = std::move(candidate);
    m_completedTimestamp = marker.timestampUs;

    error.clear();
    return true;
}

bool
SumoTrafficLightBatchAccumulator::Commit(
    uint64_t timestampUs,
    std::string& error)
{
    if (!m_completedTimestamp ||
        timestampUs != *m_completedTimestamp)
    {
        error = "no_matching_completed_batch_to_commit";
        return false;
    }

    if (m_lastCommittedTimestamp &&
        timestampUs <= *m_lastCommittedTimestamp)
    {
        error = "committed_timestamp_not_monotonic";
        return false;
    }

    m_lastCommittedTimestamp = timestampUs;
    ClearPending();

    error.clear();
    return true;
}

void
SumoTrafficLightBatchAccumulator::Abort()
{
    ClearPending();
}

void
SumoTrafficLightBatchAccumulator::Reset()
{
    ClearPending();
    m_lastCommittedTimestamp.reset();
}

} // namespace ns3
