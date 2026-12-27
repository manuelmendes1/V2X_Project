#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/controller/ssem_controller.h"
#include "vanetza_integration/ssem/controller/ssem_synthetic_controller.h"
#include "vanetza_integration/ssem/lifecycle/ssem_timing_policy.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"
#include "vanetza_integration/ssem/types/ssem_request.h"

namespace
{

using namespace ns3;

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }
    return condition;
}

std::chrono::microseconds AtMs(std::int64_t milliseconds)
{
    return std::chrono::milliseconds(milliseconds);
}

std::uint64_t UsAtMs(std::int64_t milliseconds)
{
    return static_cast<std::uint64_t>(
        milliseconds > 0 ? milliseconds * 1000 : 0);
}

SsemUtcTime TestClock(const std::chrono::microseconds& now)
{
    const std::int64_t ms = now.count() / 1000;
    return SsemUtcTime{
        10000,
        static_cast<std::uint16_t>(30000 + (ms % 25000))};
}

SsemRequestCommand MakeCommand(
    std::uint32_t stationId,
    std::uint8_t requestId,
    std::uint8_t sequence,
    std::uint16_t role,
    SsemRequestAction action = SsemRequestAction::New,
    std::uint8_t inboundLane = 2,
    std::optional<std::uint8_t> outboundLane = 10,
    std::uint16_t requestedDurationMs = 8000)
{
    SsemRequestCommand command{};
    command.key.region = 1;
    command.key.intersectionId = 42;
    command.key.requesterStationId = stationId;
    command.key.requestId = requestId;
    command.action = action;
    command.requestSequence = sequence;
    command.role = role;
    command.inbound.lane = inboundLane;
    if (outboundLane)
    {
        command.outbound = SsemLaneAccess{*outboundLane};
    }
    command.estimatedArrival = SsemUtcTime{10010, 5000};
    command.requestedDurationMs = requestedDurationMs;
    command.requestTimestamp = SsemUtcTime{10000, 30000};
    command.requesterCertificateIdHex =
        "cert-" + std::to_string(stationId);
    return command;
}

SsemReceiveMetadata MakeMetadata(
    std::int64_t receivedAtMs,
    std::uint32_t senderStationId)
{
    SsemReceiveMetadata metadata{};
    metadata.receivedAtSimUs = UsAtMs(receivedAtMs);
    metadata.senderStationId = senderStationId;
    metadata.senderNodeId = 3;
    return metadata;
}

const SsemStatusPackage* FindPackage(
    const SsemMessage& message,
    std::uint32_t stationId,
    std::uint8_t requestId)
{
    for (const auto& status : message.statuses)
    {
        for (const auto& package : status.packages)
        {
            if (package.requester &&
                package.requester->stationId == stationId &&
                package.requester->requestId == requestId)
            {
                return &package;
            }
        }
    }
    return nullptr;
}

void TestFixtureScenarioContract()
{
    const auto scenario = SsemSyntheticController::FixtureScenario();
    Check(
        "fixture_scenario_identity",
        scenario.region == 1 && scenario.intersectionId == 42 &&
            scenario.inboundLane == 2 && scenario.outboundLane == 10);
    Check(
        "fixture_scenario_duration_and_roles",
        scenario.durationMs == 8000 &&
            scenario.publicTransportRole == 10 &&
            scenario.ambulanceRole == 5 &&
            scenario.publicTransportRole != scenario.ambulanceRole);
}

void TestProcessingNeverAutoGranted()
{
    SsemSyntheticController policy;
    const auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    const auto key = MakeCommand(4711, 7, 5, 10).key;
    registry.Upsert(MakeCommand(4711, 7, 5, 10), MakeMetadata(0, 4711));

    const auto pending = controller.Poll(AtMs(0));
    Check(
        "synthetic_initial_poll_pending",
        pending.action == SsemGenerationDecision::Action::Suppress &&
            pending.reason == "initial_delay_pending");

    const auto first = controller.Poll(AtMs(50));
    Check(
        "synthetic_first_response_processing",
        first.action == SsemGenerationDecision::Action::Send &&
            first.message && first.message->statuses.size() == 1 &&
            first.message->statuses[0].packages.size() == 1 &&
            first.message->statuses[0].packages[0].status ==
                SsemResponseStatus::Processing &&
            first.message->statuses[0].packages[0].inbound.lane == 2 &&
            first.message->statuses[0].packages[0].outbound &&
            first.message->statuses[0].packages[0].outbound->lane == 10 &&
            first.message->statuses[0].packages[0].requester &&
            first.message->statuses[0].packages[0].requester->requestId == 7 &&
            first.message->statuses[0].packages[0].requester->stationId ==
                4711 &&
            first.message->statuses[0].packages[0].requester->sequenceNumber ==
                5);

    // Time passing and decisionTimeout do not promote processing to granted.
    const auto laterDecision = policy.Decide(
        SsemTrafficSnapshot{},
        registry.Snapshot(),
        timing);
    Check(
        "synthetic_processing_not_auto_granted_after_timeout",
        laterDecision.responses.size() == 1 &&
            laterDecision.responses[0].status ==
                SsemResponseStatus::Processing &&
            !laterDecision.responses[0].durationMs.has_value());

    const auto repeat = controller.Poll(AtMs(1050));
    Check(
        "synthetic_repeat_stays_processing",
        repeat.action == SsemGenerationDecision::Action::Send &&
            repeat.message && repeat.message->statuses[0].packages[0].status ==
                SsemResponseStatus::Processing);

    policy.SetDirective(key, SsemResponseStatus::Granted);
    const auto granted = controller.Poll(AtMs(1100));
    Check(
        "synthetic_explicit_decision_grants",
        granted.action == SsemGenerationDecision::Action::Send &&
            granted.message && granted.message->statuses.size() == 1 &&
            granted.message->statuses[0].packages.size() == 1 &&
            granted.message->statuses[0].packages[0].status ==
                SsemResponseStatus::Granted &&
            granted.message->statuses[0].packages[0].durationMs == 8000 &&
            IsValidSsemMessage(*granted.message));

    policy.ClearDirective(key);
    const auto revokedDecision = policy.Decide(
        SsemTrafficSnapshot{},
        registry.Snapshot(),
        timing);
    Check(
        "synthetic_grant_requires_active_directive",
        revokedDecision.responses.size() == 1 &&
            revokedDecision.responses[0].status ==
                SsemResponseStatus::Processing &&
            !revokedDecision.responses[0].durationMs.has_value());
}

void TestAllStatesAndUnknownNegative()
{
    const auto timing = MakeSsemFixtureTimingPolicy();
    const auto key = MakeCommand(4711, 7, 5, 10).key;
    const std::vector<SsemResponseStatus> states = {
        SsemResponseStatus::Requested,
        SsemResponseStatus::Processing,
        SsemResponseStatus::WatchOtherTraffic,
        SsemResponseStatus::Granted,
        SsemResponseStatus::Rejected,
        SsemResponseStatus::MaxPresence,
        SsemResponseStatus::ReserviceLocked};

    for (const auto status : states)
    {
        SsemSyntheticController policy;
        SsemRequestRegistry registry(timing);
        SsemController controller(registry, policy, timing, 1, TestClock);
        registry.Upsert(MakeCommand(4711, 7, 5, 10), MakeMetadata(0, 4711));
        policy.SetDirective(key, status);
        const auto decision = controller.Poll(AtMs(50));
        const auto state = static_cast<unsigned>(status);
        const std::string label =
            "synthetic_state_" + std::to_string(state);
        const bool stateOk = decision.action ==
                SsemGenerationDecision::Action::Send &&
            decision.message && decision.message->statuses.size() == 1 &&
            decision.message->statuses[0].packages.size() == 1 &&
            decision.message->statuses[0].packages[0].status == status &&
            IsValidSsemMessage(*decision.message);
        Check(label.c_str(), stateOk);
        if (decision.message)
        {
            const auto& package =
                decision.message->statuses[0].packages[0];
            if (status == SsemResponseStatus::Granted)
            {
                Check(
                    "synthetic_granted_duration_fixture",
                    package.durationMs && *package.durationMs == 8000);
            }
            else
            {
                Check(
                    "synthetic_non_granted_has_no_grant_duration",
                    !package.durationMs.has_value());
            }
        }
    }

    // Unknown is not an admissible controller output; it is rejected at the
    // SSEM semantic boundary.
    SsemSyntheticController policy;
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);
    registry.Upsert(MakeCommand(4711, 7, 5, 10), MakeMetadata(0, 4711));
    policy.SetDirective(key, SsemResponseStatus::Unknown);
    const auto decision = controller.Poll(AtMs(50));
    Check(
        "synthetic_unknown_directive_not_emitted",
        decision.action == SsemGenerationDecision::Action::Send &&
            decision.message &&
            decision.message->statuses[0].packages[0].status !=
                SsemResponseStatus::Unknown &&
            IsValidSsemMessage(*decision.message));

    SsemMessage invalid;
    invalid.stationId = 1;
    invalid.timestamp = SsemUtcTime{10000, 30000};
    invalid.sequenceNumber = 0;
    SsemStatus status;
    status.sequenceNumber = 0;
    status.intersection = SsemIntersectionReference{1, 42};
    SsemStatusPackage package;
    package.requester = SsemRequester{4711, 7, 5, 10};
    package.inbound = SsemLaneAccess{2};
    package.status = SsemResponseStatus::Unknown;
    status.packages.push_back(package);
    invalid.statuses.push_back(status);
    Check(
        "unknown_rejected_by_semantic_validation",
        !IsValidSsemMessage(invalid) &&
            std::string(SsemSemanticValidationError(invalid)) ==
                "unknown_ssem_status");
}

void TestCompetitionUpdateAndCancel()
{
    SsemSyntheticController policy;
    const auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    const auto busKey = MakeCommand(4711, 7, 5, 10).key;
    const auto ambulanceKey = MakeCommand(4712, 8, 1, 5).key;

    registry.Upsert(MakeCommand(4711, 7, 5, 10), MakeMetadata(0, 4711));
    const auto busInitial = controller.Poll(AtMs(50));
    Check(
        "competition_bus_initial_processing",
        busInitial.message &&
            FindPackage(*busInitial.message, 4711, 7) &&
            FindPackage(*busInitial.message, 4711, 7)->status ==
                SsemResponseStatus::Processing);

    registry.Upsert(
        MakeCommand(4712, 8, 1, 5, SsemRequestAction::New, 2, 10, 8000),
        MakeMetadata(200, 4712));
    policy.SetDirective(ambulanceKey, SsemResponseStatus::Granted);
    const auto competing = controller.Poll(AtMs(250));
    Check(
        "competition_revision_sent",
        competing.action == SsemGenerationDecision::Action::Send &&
            competing.message && competing.message->statuses.size() == 1 &&
            competing.message->statuses[0].packages.size() == 2);
    if (competing.message)
    {
        const auto* bus = FindPackage(*competing.message, 4711, 7);
        const auto* ambulance = FindPackage(*competing.message, 4712, 8);
        Check(
            "competition_bus_watches_other_traffic",
            bus && bus->status == SsemResponseStatus::WatchOtherTraffic &&
                bus->requester && bus->requester->sequenceNumber == 5);
        Check(
            "competition_ambulance_granted",
            ambulance && ambulance->status == SsemResponseStatus::Granted &&
                ambulance->durationMs && *ambulance->durationMs == 8000 &&
                ambulance->requester &&
                ambulance->requester->sequenceNumber == 1);
        Check(
            "competition_message_semantically_valid",
            IsValidSsemMessage(*competing.message));
    }

    policy.SetDirective(busKey, SsemResponseStatus::Granted);
    const auto directorDecision = policy.Decide(
        SsemTrafficSnapshot{},
        registry.Snapshot(),
        timing);
    bool busWatches = false;
    bool ambulanceGranted = false;
    for (const auto& response : directorDecision.responses)
    {
        if (response.key == busKey)
        {
            busWatches =
                response.status == SsemResponseStatus::WatchOtherTraffic;
        }
        if (response.key == ambulanceKey)
        {
            ambulanceGranted =
                response.status == SsemResponseStatus::Granted;
        }
    }
    Check(
        "competition_priority_resolution_deterministic",
        busWatches && ambulanceGranted);

    // Cancel emergency traffic: bus grant becomes active again.
    registry.Upsert(
        MakeCommand(
            4712,
            8,
            2,
            5,
            SsemRequestAction::Cancellation,
            2,
            10,
            8000),
        MakeMetadata(300, 4712));
    const auto busRegranted = controller.Poll(AtMs(350));
    Check(
        "competition_cancel_restores_bus_grant",
        busRegranted.action == SsemGenerationDecision::Action::Send &&
            busRegranted.message &&
            busRegranted.message->statuses.size() == 1 &&
            busRegranted.message->statuses[0].packages.size() == 1 &&
            FindPackage(*busRegranted.message, 4711, 7) &&
            FindPackage(*busRegranted.message, 4711, 7)->status ==
                SsemResponseStatus::Granted);

    // SREM update replaces the version and echoes the new sequence.
    registry.Upsert(
        MakeCommand(
            4711,
            7,
            6,
            10,
            SsemRequestAction::Update,
            3,
            11,
            4000),
        MakeMetadata(1000, 4711));
    const auto updated = controller.Poll(AtMs(1050));
    Check(
        "synthetic_update_sent",
        updated.action == SsemGenerationDecision::Action::Send &&
            updated.message);
    if (updated.message)
    {
        const auto* bus = FindPackage(*updated.message, 4711, 7);
        Check(
            "synthetic_update_echoes_new_sequence_and_lanes",
            bus && bus->status == SsemResponseStatus::Granted &&
                bus->requester && bus->requester->sequenceNumber == 6 &&
                bus->inbound.lane == 3 && bus->outbound &&
                bus->outbound->lane == 11);
        Check(
            "synthetic_update_caps_duration",
            bus && bus->durationMs && *bus->durationMs == 4000);
    }

    registry.Upsert(
        MakeCommand(
            4711,
            7,
            7,
            10,
            SsemRequestAction::Cancellation,
            3,
            11,
            4000),
        MakeMetadata(1200, 4711));
    const auto cancelled = controller.Poll(AtMs(1250));
    Check(
        "synthetic_cancel_suppresses_empty_ssem",
        cancelled.action == SsemGenerationDecision::Action::Suppress &&
            !cancelled.message && cancelled.reason == "empty_ssem");
    Check(
        "synthetic_cancel_no_cancelled_enum",
        registry.Snapshot().empty());
}

void TestInvalidRoleAndDeterminism()
{
    SsemSyntheticController policy;
    const auto timing = MakeSsemFixtureTimingPolicy();
    SsemRequestRegistry registry(timing);
    SsemController controller(registry, policy, timing, 1, TestClock);

    registry.Upsert(MakeCommand(4711, 7, 5, 99), MakeMetadata(0, 4711));
    const auto rejected = controller.Poll(AtMs(50));
    Check(
        "synthetic_invalid_role_rejected",
        rejected.action == SsemGenerationDecision::Action::Send &&
            rejected.message &&
            rejected.message->statuses[0].packages[0].status ==
                SsemResponseStatus::Rejected &&
            !rejected.message->statuses[0].packages[0].durationMs.has_value() &&
            IsValidSsemMessage(*rejected.message));

    SsemSyntheticController deterministic;
    SsemRequestRegistry deterministicRegistry(timing);
    deterministicRegistry.Upsert(
        MakeCommand(4711, 7, 5, 10),
        MakeMetadata(0, 4711));
    deterministicRegistry.Upsert(
        MakeCommand(4712, 8, 1, 5),
        MakeMetadata(0, 4712));
    deterministic.SetDirective(
        MakeCommand(4712, 8, 1, 5).key,
        SsemResponseStatus::Granted);
    const auto snapshot = deterministicRegistry.Snapshot();
    const auto first = deterministic.Decide(SsemTrafficSnapshot{}, snapshot, timing);
    std::vector<SsemRequestRecord> reversed(snapshot.rbegin(), snapshot.rend());
    const auto second =
        deterministic.Decide(SsemTrafficSnapshot{}, reversed, timing);
    bool equal = first.responses.size() == second.responses.size() &&
        first.responses.size() == 2;
    if (equal)
    {
        for (std::size_t index = 0; index < first.responses.size(); ++index)
        {
            equal = equal &&
                first.responses[index].key == second.responses[index].key &&
                first.responses[index].status ==
                    second.responses[index].status &&
                first.responses[index].priorityRank ==
                    second.responses[index].priorityRank &&
                first.responses[index].durationMs ==
                    second.responses[index].durationMs;
        }
    }
    Check("synthetic_decisions_reproducible_and_order_stable", equal);
}

} // namespace

int
main()
{
    TestFixtureScenarioContract();
    TestProcessingNeverAutoGranted();
    TestAllStatesAndUnknownNegative();
    TestCompetitionUpdateAndCancel();
    TestInvalidRoleAndDeterminism();

    std::cout << "SSEM_SYNTHETIC_CONTROLLER="
              << (failed == 0 ? "PASS" : "FAIL")
              << " passed=" << passed << " failed=" << failed << '\n';
    return failed == 0 ? 0 : 1;
}
