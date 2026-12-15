#include "vanetza_integration/srem/replay/srem_replay_protection.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace
{

using namespace ns3;

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';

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

SremRequestPackage MakeRequest(
    std::uint8_t requestId,
    std::uint16_t intersectionId,
    std::optional<std::uint16_t> region = std::nullopt,
    std::uint8_t inboundLane = 3)
{
    SremRequestPackage request{};
    request.intersection.region = region;
    request.intersection.id = intersectionId;
    request.requestId = requestId;
    request.requestType = SremRequestType::PriorityRequest;
    request.inbound.lane = inboundLane;
    return request;
}

SremMessage MakeMessage(
    std::vector<SremRequestPackage> requests,
    std::uint8_t sequence = 7)
{
    SremMessage message{};
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = sequence;
    message.requestor.stationId = 9001;
    message.requestor.role = 1;
    message.requests = std::move(requests);
    return message;
}

PacketContext MakeContext(std::uint64_t timestampUs = 1000000)
{
    PacketContext context{};
    context.timestamp = timestampUs;
    return context;
}

SremReplayKey MakeKey(
    const SremRequestPackage& request,
    const std::string& certificate = "certificate-A")
{
    SremReplayKey key{};
    key.certificateIdHex = certificate;
    key.request.requestorStationId = 9001;
    key.request.region = request.intersection.region;
    key.request.intersectionId = request.intersection.id;
    key.request.requestId = request.requestId;
    return key;
}

bool SameEntry(
    const SremReplayEntry& lhs,
    const SremReplayEntry& rhs)
{
    return lhs.hasSequence == rhs.hasSequence &&
           lhs.sequence == rhs.sequence &&
           lhs.timestampUs == rhs.timestampUs &&
           lhs.fingerprints == rhs.fingerprints;
}

bool SameDatabase(
    const SremReplayContext& lhs,
    const SremReplayContext& rhs)
{
    if (lhs.database.size() != rhs.database.size())
    {
        return false;
    }

    for (const auto& [key, entry] : lhs.database)
    {
        const auto found = rhs.database.find(key);

        if (found == rhs.database.end() ||
            !SameEntry(entry, found->second))
        {
            return false;
        }
    }

    return true;
}

bool SeedSingle(
    SremReplayContext& replay,
    const SremRequestPackage& request,
    std::uint8_t sequence = 7)
{
    auto context = MakeContext();

    return SremReplayProtection::Process(
        context,
        MakeMessage({request}, sequence),
        replay,
        "certificate-A") == SremReplayDecision::Accepted;
}

bool EntryMatches(
    const SremReplayContext& replay,
    const SremRequestPackage& request,
    std::uint8_t sequence)
{
    const auto found = replay.database.find(MakeKey(request));

    return found != replay.database.end() &&
           found->second.hasSequence &&
           found->second.sequence == sequence &&
           found->second.fingerprints.size() == 1;
}

void TestMultiRequestAccepted()
{
    const auto first = MakeRequest(42, 321);
    const auto second = MakeRequest(43, 322, 7, 10);

    auto context = MakeContext();
    SremReplayContext replay{};

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({first, second}, 7),
        replay,
        "certificate-A");

    Check(
        "MULTI_REQUEST_ACCEPTED",
        decision == SremReplayDecision::Accepted);

    Check(
        "MULTI_REQUEST_CREATES_TWO_INDEPENDENT_ENTRIES",
        replay.database.size() == 2 &&
            EntryMatches(replay, first, 7) &&
            EntryMatches(replay, second, 7));

    const auto firstEntry = replay.database.find(MakeKey(first));
    const auto secondEntry = replay.database.find(MakeKey(second));

    Check(
        "MULTI_REQUEST_FINGERPRINTS_ARE_PER_REQUEST",
        firstEntry != replay.database.end() &&
            secondEntry != replay.database.end() &&
            firstEntry->second.fingerprints.size() == 1 &&
            secondEntry->second.fingerprints.size() == 1 &&
            firstEntry->second.fingerprints.front() !=
                secondEntry->second.fingerprints.front());
}

void TestRepeatedMultiRequestIsDuplicate()
{
    const auto first = MakeRequest(42, 321);
    const auto second = MakeRequest(43, 322, 7, 10);
    const auto message = MakeMessage({first, second}, 7);

    SremReplayContext replay{};
    auto firstContext = MakeContext(1000000);

    const auto initial = SremReplayProtection::Process(
        firstContext, message, replay, "certificate-A");

    const SremReplayContext before = replay;
    auto duplicateContext = MakeContext(2000000);

    const auto duplicate = SremReplayProtection::Process(
        duplicateContext, message, replay, "certificate-A");

    Check(
        "MULTI_REQUEST_INITIAL_ACCEPTED",
        initial == SremReplayDecision::Accepted);

    Check(
        "REPEATED_MULTI_REQUEST_REJECTED_AS_DUPLICATE",
        duplicate == SremReplayDecision::Duplicate);

    Check(
        "REPEATED_MULTI_REQUEST_DOES_NOT_MUTATE_STATE",
        SameDatabase(before, replay));
}

void TestMixedDuplicateAndNewIsAtomic()
{
    const auto existing = MakeRequest(42, 321);
    const auto newRequest = MakeRequest(43, 322);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, existing, 7);
    const SremReplayContext before = replay;

    auto context = MakeContext(3000000);

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({existing, newRequest}, 7),
        replay,
        "certificate-A");

    Check("MIXED_DUPLICATE_BASELINE_SEEDED", seeded);

    Check(
        "MIXED_DUPLICATE_REJECTED_AS_DUPLICATE",
        decision == SremReplayDecision::Duplicate);

    Check(
        "MIXED_DUPLICATE_AND_NEW_IS_ATOMIC",
        SameDatabase(before, replay) &&
            replay.database.find(MakeKey(newRequest)) ==
                replay.database.end());
}

void TestMixedOutOfOrderAndNewIsAtomic()
{
    const auto existing = MakeRequest(42, 321);
    const auto newRequest = MakeRequest(43, 322);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, existing, 10);
    const SremReplayContext before = replay;

    auto context = MakeContext(3000000);

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({existing, newRequest}, 9),
        replay,
        "certificate-A");

    Check("MIXED_OUT_OF_ORDER_BASELINE_SEEDED", seeded);

    Check(
        "MIXED_OUT_OF_ORDER_REJECTED",
        decision == SremReplayDecision::OutOfOrder);

    Check(
        "MIXED_OUT_OF_ORDER_AND_NEW_IS_ATOMIC",
        SameDatabase(before, replay) &&
            replay.database.find(MakeKey(newRequest)) ==
                replay.database.end());
}

void TestMixedConflictAndNewIsAtomic()
{
    const auto existing = MakeRequest(42, 321, std::nullopt, 3);
    const auto changed = MakeRequest(42, 321, std::nullopt, 4);
    const auto newRequest = MakeRequest(43, 322);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, existing, 7);
    const SremReplayContext before = replay;

    auto context = MakeContext(3000000);

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({changed, newRequest}, 7),
        replay,
        "certificate-A");

    Check("MIXED_CONFLICT_BASELINE_SEEDED", seeded);

    Check(
        "MIXED_CONFLICT_REJECTED",
        decision == SremReplayDecision::Conflict);

    Check(
        "MIXED_CONFLICT_AND_NEW_IS_ATOMIC",
        SameDatabase(before, replay) &&
            replay.database.find(MakeKey(newRequest)) ==
                replay.database.end());
}

void TestRepeatedIdentityInSameMessageIsInvalid()
{
    const auto first = MakeRequest(42, 321, 5, 3);
    const auto second = MakeRequest(42, 321, 5, 4);

    SremReplayContext replay{};
    auto context = MakeContext();

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({first, second}, 7),
        replay,
        "certificate-A");

    Check(
        "DUPLICATE_REQUEST_IDENTITY_IN_MESSAGE_INVALID",
        decision == SremReplayDecision::Invalid);

    Check(
        "DUPLICATE_REQUEST_IDENTITY_DOES_NOT_MUTATE_REPLAY",
        replay.database.empty());
}

void TestDifferentRegionsHaveDifferentReplayIdentity()
{
    const auto regionFive = MakeRequest(42, 321, 5);
    const auto regionSix = MakeRequest(42, 321, 6);

    SremReplayContext replay{};
    auto context = MakeContext();

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({regionFive, regionSix}, 7),
        replay,
        "certificate-A");

    Check(
        "DIFFERENT_REGIONS_ACCEPTED_AS_DISTINCT_IDENTITIES",
        decision == SremReplayDecision::Accepted &&
            replay.database.size() == 2 &&
            replay.database.find(MakeKey(regionFive)) !=
                replay.database.end() &&
            replay.database.find(MakeKey(regionSix)) !=
                replay.database.end());
}

void TestSequenceForwardAndWrap()
{
    const auto request = MakeRequest(42, 321);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, request, 127);

    auto context = MakeContext(2000000);
    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({request}, 0),
        replay,
        "certificate-A");

    Check("SEQUENCE_WRAP_BASELINE_SEEDED", seeded);

    Check(
        "SEQUENCE_127_TO_0_ACCEPTED",
        decision == SremReplayDecision::Accepted &&
            EntryMatches(replay, request, 0));
}

void TestSequenceDistance63Accepted()
{
    const auto request = MakeRequest(42, 321);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, request, 0);

    auto context = MakeContext(2000000);
    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({request}, 63),
        replay,
        "certificate-A");

    Check("SEQUENCE_DISTANCE_63_BASELINE_SEEDED", seeded);

    Check(
        "SEQUENCE_DISTANCE_63_ACCEPTED",
        decision == SremReplayDecision::Accepted &&
            EntryMatches(replay, request, 63));
}

void TestSequenceDistance64RejectedWithoutMutation()
{
    const auto request = MakeRequest(42, 321);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, request, 0);
    const SremReplayContext before = replay;

    auto context = MakeContext(2000000);
    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({request}, 64),
        replay,
        "certificate-A");

    Check("SEQUENCE_DISTANCE_64_BASELINE_SEEDED", seeded);

    Check(
        "SEQUENCE_DISTANCE_64_REJECTED",
        decision == SremReplayDecision::OutOfOrder);

    Check(
        "SEQUENCE_DISTANCE_64_DOES_NOT_MUTATE_STATE",
        SameDatabase(before, replay));
}

void TestSameSequenceChangedContentConflicts()
{
    const auto original = MakeRequest(42, 321, std::nullopt, 3);
    const auto changed = MakeRequest(42, 321, std::nullopt, 4);

    SremReplayContext replay{};
    const bool seeded = SeedSingle(replay, original, 7);
    const SremReplayContext before = replay;

    auto context = MakeContext(2000000);
    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage({changed}, 7),
        replay,
        "certificate-A");

    Check("SAME_SEQUENCE_CONFLICT_BASELINE_SEEDED", seeded);

    Check(
        "SAME_SEQUENCE_CHANGED_CONTENT_IS_CONFLICT",
        decision == SremReplayDecision::Conflict);

    Check(
        "SAME_SEQUENCE_CONFLICT_DOES_NOT_MUTATE_STATE",
        SameDatabase(before, replay));
}


bool ExpectConflictWithoutMutation(
    const SremMessage& original,
    const SremMessage& changed)
{
    SremReplayContext replay{};

    auto initialContext = MakeContext(1000000);
    const auto initial = SremReplayProtection::Process(
        initialContext,
        original,
        replay,
        "certificate-A");

    if (initial != SremReplayDecision::Accepted)
    {
        return false;
    }

    const SremReplayContext before = replay;
    auto changedContext = MakeContext(2000000);

    const auto decision = SremReplayProtection::Process(
        changedContext,
        changed,
        replay,
        "certificate-A");

    return decision == SremReplayDecision::Conflict &&
           SameDatabase(before, replay);
}

void TestFingerprintCoversMessageTimestamp()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changed = original;
    changed.timestamp.dSecond = 679;

    Check(
        "FINGERPRINT_MESSAGE_TIMESTAMP_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestFingerprintCoversOutboundLane()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changedPresence = original;
    changedPresence.requests->front().outbound =
        SremLaneAccess{0};

    Check(
        "FINGERPRINT_OUTBOUND_PRESENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changedPresence));

    original.requests->front().outbound = SremLaneAccess{4};

    auto changedValue = original;
    changedValue.requests->front().outbound = SremLaneAccess{5};

    Check(
        "FINGERPRINT_OUTBOUND_VALUE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changedValue));
}

void TestFingerprintCoversEstimatedArrival()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changedPresence = original;
    changedPresence.requests->front().estimatedArrival =
        SremUtcTime{12345, 1000};

    Check(
        "FINGERPRINT_ESTIMATED_ARRIVAL_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changedPresence));

    original.requests->front().estimatedArrival =
        SremUtcTime{12345, 1000};

    auto changedValue = original;
    changedValue.requests->front().estimatedArrival->dSecond = 1001;

    Check(
        "FINGERPRINT_ESTIMATED_ARRIVAL_VALUE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changedValue));
}

void TestFingerprintCoversRequestorVehicleType()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changed = original;
    changed.requestor.vehicleType = 2;

    Check(
        "FINGERPRINT_VEHICLE_TYPE_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original.requestor.vehicleType = 2;
    changed = original;
    changed.requestor.vehicleType = 3;

    Check(
        "FINGERPRINT_VEHICLE_TYPE_VALUE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestFingerprintCoversServiceProvider()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changed = original;
    changed.requestor.serviceProvider =
        SremServiceProvider{"PT", 17};

    Check(
        "FINGERPRINT_SERVICE_PROVIDER_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original.requestor.serviceProvider =
        SremServiceProvider{"PT", 17};

    changed = original;
    changed.requestor.serviceProvider->countryCode = "ES";

    Check(
        "FINGERPRINT_SERVICE_PROVIDER_COUNTRY_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.requestor.serviceProvider->identifier = 18;

    Check(
        "FINGERPRINT_SERVICE_PROVIDER_IDENTIFIER_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestFingerprintCoversRequestorNames()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changed = original;
    changed.requestor.name = "ambulance";

    Check(
        "FINGERPRINT_REQUESTOR_NAME_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original.requestor.name = "ambulance";
    changed = original;
    changed.requestor.name = "fire-engine";

    Check(
        "FINGERPRINT_REQUESTOR_NAME_VALUE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    changed = original;
    changed.requestor.routeName = "route-A";

    Check(
        "FINGERPRINT_ROUTE_NAME_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original.requestor.routeName = "route-A";
    changed = original;
    changed.requestor.routeName = "route-B";

    Check(
        "FINGERPRINT_ROUTE_NAME_VALUE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestFingerprintCoversRequestPackageFields()
{
    auto original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    auto changed = original;
    changed.requests->front().requestType =
        SremRequestType::PriorityRequestUpdate;

    Check(
        "FINGERPRINT_REQUEST_TYPE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original = MakeMessage(
        {MakeRequest(42, 321, 5)}, 7);

    changed = original;
    changed.requests->front().durationMs = 0;

    Check(
        "FINGERPRINT_DURATION_PRESENCE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    original.requests->front().durationMs = 100;
    changed = original;
    changed.requests->front().durationMs = 101;

    Check(
        "FINGERPRINT_DURATION_VALUE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestMaximumRequestListSize()
{
    std::vector<SremRequestPackage> requests;
    requests.reserve(32);

    for (std::uint16_t i = 0; i < 32; ++i)
    {
        requests.push_back(
            MakeRequest(
                static_cast<std::uint8_t>(i),
                static_cast<std::uint16_t>(1000 + i)));
    }

    SremReplayContext replay{};
    auto context = MakeContext();

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage(requests, 7),
        replay,
        "certificate-A");

    Check(
        "MAXIMUM_32_REQUESTS_ACCEPTED",
        decision == SremReplayDecision::Accepted &&
            replay.database.size() == 32);
}

void TestRequestListAboveMaximumIsInvalid()
{
    std::vector<SremRequestPackage> requests;
    requests.reserve(33);

    for (std::uint16_t i = 0; i < 33; ++i)
    {
        requests.push_back(
            MakeRequest(
                static_cast<std::uint8_t>(i),
                static_cast<std::uint16_t>(1000 + i)));
    }

    SremReplayContext replay{};
    auto context = MakeContext();

    const auto decision = SremReplayProtection::Process(
        context,
        MakeMessage(requests, 7),
        replay,
        "certificate-A");

    Check(
        "REQUEST_LIST_ABOVE_32_IS_INVALID",
        decision == SremReplayDecision::Invalid &&
            replay.database.empty());
}

} // namespace

int main()
{
    TestMultiRequestAccepted();
    TestRepeatedMultiRequestIsDuplicate();
    TestMixedDuplicateAndNewIsAtomic();
    TestMixedOutOfOrderAndNewIsAtomic();
    TestMixedConflictAndNewIsAtomic();
    TestRepeatedIdentityInSameMessageIsInvalid();
    TestDifferentRegionsHaveDifferentReplayIdentity();
    TestSequenceForwardAndWrap();
    TestSequenceDistance63Accepted();
    TestSequenceDistance64RejectedWithoutMutation();
    TestSameSequenceChangedContentConflicts();
    TestFingerprintCoversMessageTimestamp();
    TestFingerprintCoversOutboundLane();
    TestFingerprintCoversEstimatedArrival();
    TestFingerprintCoversRequestorVehicleType();
    TestFingerprintCoversServiceProvider();
    TestFingerprintCoversRequestorNames();
    TestFingerprintCoversRequestPackageFields();

    TestMaximumRequestListSize();
    TestRequestListAboveMaximumIsInvalid();

    std::cout << "SREM_REPLAY_PASSED=" << passed << '\n';
    std::cout << "SREM_REPLAY_FAILED=" << failed << '\n';
    std::cout << "SREM_REPLAY="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
