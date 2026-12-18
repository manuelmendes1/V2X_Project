#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

#include "vanetza_integration/sumo_adapter/sumo_traffic_light_parser.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_batch_accumulator.h"

namespace
{
unsigned passed = 0;
unsigned failed = 0;

void Check(const char* name, bool result)
{
    std::cout << (result ? "[PASS] " : "[FAIL] ") << name << '\n';
    result ? ++passed : ++failed;
}

ns3::SumoTrafficLightState MakeState(
    uint32_t index,
    uint64_t timestampUs)
{
    ns3::SumoTrafficLightState state;
    state.trafficLightId = "tls0";
    state.linkIndex = index;
    state.rawState = index % 2 == 0 ? 'G' : 'r';
    state.phaseIndex = 2;
    state.phaseDuration = 5.0;
    state.nextSwitch = 10.0;
    state.programId = 3;
    state.simulationTime =
        static_cast<double>(timestampUs) / 1000000.0;
    return state;
}

ns3::SumoTrafficLightStepComplete MakeMarker(
    uint64_t timestampUs,
    uint32_t count)
{
    ns3::SumoTrafficLightStepComplete marker;
    marker.trafficLightId = "tls0";
    marker.timestampUs = timestampUs;
    marker.expectedLinkCount = count;
    return marker;
}

bool AddCompleteSet(
    ns3::SumoTrafficLightBatchAccumulator& accumulator,
    uint64_t timestampUs,
    uint32_t count)
{
    for (uint32_t index = 0; index < count; ++index)
    {
        std::string error;
        if (!accumulator.AddState(
                MakeState(index, timestampUs), error))
        {
            return false;
        }
    }
    return true;
}

bool CheckParserValid()
{
    const auto parsed =
        ns3::SumoTrafficLightParser::ParseStepComplete(
            "SUMO_TLS_STEP_END,tls0,100000,2");

    return parsed &&
           parsed->trafficLightId == "tls0" &&
           parsed->timestampUs == 100000 &&
           parsed->expectedLinkCount == 2;
}

bool CheckParserRejectsMalformed()
{
    const char* invalid[] = {
        "SUMO_TLS_STEP_END,tls0,100000",
        "SUMO_TLS_STEP_END,tls0,100000,0",
        "SUMO_TLS_STEP_END,tls0,100000,257",
        "SUMO_TLS_STEP_END,tls0,-1,2",
        "SUMO_TLS_STEP_END,tls0,18446744073709551616,2",
        "SUMO_TLS_STEP_END,,100000,2",
        "SUMO_TLS_STEP_END,tls0,100000,2,extra",
        "SUMO_STEP_END,100000"
    };

    for (const char* message : invalid)
    {
        if (ns3::SumoTrafficLightParser::ParseStepComplete(message))
        {
            return false;
        }
    }
    return true;
}

bool CheckCompleteTwoGroups()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    if (!error.empty() ||
        batch.timestampUs != 100000 ||
        batch.states.size() != 2 ||
        batch.states[0].linkIndex != 0 ||
        batch.states[1].linkIndex != 1)
        return false;

    return accumulator.Commit(100000, error) && error.empty();
}

bool CheckCompleteTwelveGroups()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 200000, 12))
        return false;

    if (!accumulator.Complete(
            MakeMarker(200000, 12), batch, error))
        return false;

    if (batch.states.size() != 12)
        return false;

    for (uint32_t index = 0; index < 12; ++index)
    {
        if (batch.states[index].linkIndex != index)
            return false;
    }

    return accumulator.Commit(200000, error);
}

bool CheckMissingGroupPreservesOutput()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    batch.timestampUs = 777;
    batch.states.push_back(MakeState(9, 777));

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    error.clear();
    const bool accepted = accumulator.Complete(
        MakeMarker(100000, 2), batch, error);

    return !accepted &&
           !error.empty() &&
           batch.timestampUs == 777 &&
           batch.states.size() == 1 &&
           batch.states[0].linkIndex == 9;
}

bool CheckDuplicateIndexRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    error.clear();
    accumulator.AddState(MakeState(0, 100000), error);

    error.clear();
    accumulator.AddState(MakeState(1, 100000), error);

    error.clear();
    return !accumulator.Complete(
        MakeMarker(100000, 2), batch, error);
}

bool CheckMixedTimestampRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    // A new timestamp supersedes the unterminated previous batch.
    error.clear();
    if (!accumulator.AddState(MakeState(1, 200000), error))
        return false;

    error.clear();
    return !accumulator.Complete(
        MakeMarker(200000, 2), batch, error);
}

bool CheckInconsistentPhaseRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    auto second = MakeState(1, 100000);
    second.phaseIndex++;

    error.clear();
    accumulator.AddState(second, error);

    error.clear();
    return !accumulator.Complete(
        MakeMarker(100000, 2), batch, error);
}

bool CheckIndex256Rejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    const bool added =
        accumulator.AddState(MakeState(256, 100000), error);

    error.clear();
    const bool completed = accumulator.Complete(
        MakeMarker(100000, 2), batch, error);

    return !added && !completed;
}

bool CheckWrongTlsRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    auto state = MakeState(0, 100000);
    state.trafficLightId = "other-tls";

    const bool added = accumulator.AddState(state, error);

    error.clear();
    const bool completed = accumulator.Complete(
        MakeMarker(100000, 1), batch, error);

    return !added && !completed;
}

bool CheckRepeatedTimestampRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    if (!accumulator.Commit(100000, error))
        return false;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    error.clear();
    return !accumulator.Complete(
        MakeMarker(100000, 2), batch, error);
}

bool CheckRegressiveTimestampRejected()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 200000, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(200000, 2), batch, error))
        return false;

    if (!accumulator.Commit(200000, error))
        return false;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    error.clear();
    return !accumulator.Complete(
        MakeMarker(100000, 2), batch, error);
}


bool CheckResetClearsCommittedTimestamp()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 200000, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(200000, 2), batch, error))
        return false;

    if (!accumulator.Commit(200000, error))
        return false;

    accumulator.Reset();

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    error.clear();
    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    return accumulator.Commit(100000, error);
}

bool CheckResetDiscardsPendingBatch()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    accumulator.Reset();

    error.clear();
    if (accumulator.Complete(
            MakeMarker(100000, 1), batch, error))
        return false;

    error.clear();
    if (!AddCompleteSet(accumulator, 200000, 2))
        return false;

    error.clear();
    return accumulator.Complete(
        MakeMarker(200000, 2), batch, error);
}


bool CheckInitialZeroTimestampAccepted()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 0, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(0, 2), batch, error))
        return false;

    if (batch.timestampUs != 0 || batch.states.size() != 2)
        return false;

    if (!accumulator.Commit(0, error))
        return false;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    error.clear();
    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    return accumulator.Commit(100000, error);
}

bool CheckAbortDoesNotConsumeTimestamp()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    // Simulate failure while constructing the SPATEM candidate.
    accumulator.Abort();

    if (!AddCompleteSet(accumulator, 100000, 2))
        return false;

    error.clear();
    if (!accumulator.Complete(
            MakeMarker(100000, 2), batch, error))
        return false;

    return accumulator.Commit(100000, error);
}

bool CheckNewBatchRecoversAfterMissingMarker()
{
    ns3::SumoTrafficLightBatchAccumulator accumulator("tls0");
    ns3::SumoTrafficLightBatch batch;
    std::string error;

    if (!accumulator.AddState(MakeState(0, 100000), error))
        return false;

    // First cycle's completion marker was lost. A new timestamp
    // must not be combined with the old partial state.
    error.clear();
    if (!accumulator.AddState(MakeState(0, 200000), error))
        return false;

    error.clear();
    if (!accumulator.AddState(MakeState(1, 200000), error))
        return false;

    error.clear();
    if (!accumulator.Complete(
            MakeMarker(200000, 2), batch, error))
        return false;

    return batch.timestampUs == 200000 &&
           batch.states.size() == 2 &&
           batch.states[0].linkIndex == 0 &&
           batch.states[1].linkIndex == 1;
}

} // namespace

int main()
{
    Check("valid_tls_step_marker", CheckParserValid());
    Check("malformed_tls_step_markers_rejected",
          CheckParserRejectsMalformed());
    Check("complete_two_group_batch", CheckCompleteTwoGroups());
    Check("complete_twelve_group_batch", CheckCompleteTwelveGroups());
    Check("missing_group_rejected_and_output_preserved",
          CheckMissingGroupPreservesOutput());
    Check("duplicate_link_index_rejected", CheckDuplicateIndexRejected());
    Check("mixed_timestamp_batch_rejected", CheckMixedTimestampRejected());
    Check("inconsistent_phase_rejected", CheckInconsistentPhaseRejected());
    Check("link_index_256_rejected", CheckIndex256Rejected());
    Check("wrong_traffic_light_rejected", CheckWrongTlsRejected());
    Check("repeated_committed_timestamp_rejected",
          CheckRepeatedTimestampRejected());
    Check("regressive_committed_timestamp_rejected",
          CheckRegressiveTimestampRejected());
    Check("new_batch_recovers_after_missing_marker",
          CheckNewBatchRecoversAfterMissingMarker());

    Check("reset_clears_committed_timestamp",
          CheckResetClearsCommittedTimestamp());
    Check("reset_discards_pending_batch",
          CheckResetDiscardsPendingBatch());

    Check("initial_zero_timestamp_accepted",
          CheckInitialZeroTimestampAccepted());
    Check("abort_does_not_consume_timestamp",
          CheckAbortDoesNotConsumeTimestamp());

    std::cout << "SPATEM_TLS_BATCH_CASES=" << passed + failed << '\n';
    std::cout << "SPATEM_TLS_BATCH_PASSED=" << passed << '\n';
    std::cout << "SPATEM_TLS_BATCH_FAILED=" << failed << '\n';
    std::cout << "SPATEM_TLS_BATCH_TESTS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
