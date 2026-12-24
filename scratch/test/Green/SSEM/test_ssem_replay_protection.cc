#include "vanetza_integration/ssem/replay/ssem_replay_protection.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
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

SsemRequester MakeRequester(
    std::uint32_t stationId = 9001,
    std::uint8_t requestId = 7,
    std::uint8_t sequenceNumber = 5,
    std::optional<std::uint16_t> role = 3)
{
    SsemRequester requester{};
    requester.stationId = stationId;
    requester.requestId = requestId;
    requester.sequenceNumber = sequenceNumber;
    requester.role = role;
    return requester;
}

SsemStatusPackage MakePackage(
    SsemResponseStatus status = SsemResponseStatus::Granted)
{
    SsemStatusPackage package{};
    package.requester = MakeRequester();
    package.inbound.lane = 4;
    package.outbound = SsemLaneAccess{8};
    package.estimatedArrival = SsemUtcTime{12346, 100};
    package.durationMs = 5000;
    package.status = status;
    return package;
}

SsemStatus MakeStatus(
    std::uint16_t intersectionId = 42,
    std::optional<std::uint16_t> region = 1,
    std::uint8_t sequenceNumber = 3,
    SsemResponseStatus status = SsemResponseStatus::Granted)
{
    SsemStatus result{};
    result.sequenceNumber = sequenceNumber;
    result.intersection.id = intersectionId;
    result.intersection.region = region;
    result.packages.push_back(MakePackage(status));
    return result;
}

SsemMessage MakeMessage(
    std::vector<SsemStatus> statuses,
    std::uint8_t sequenceNumber = 1,
    std::uint32_t stationId = 9002)
{
    SsemMessage message{};
    message.stationId = stationId;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = sequenceNumber;
    message.statuses = std::move(statuses);
    return message;
}

SsemMessage MakeSingleMessage(
    std::uint8_t sequenceNumber = 1,
    SsemResponseStatus status = SsemResponseStatus::Granted)
{
    return MakeMessage(
        {MakeStatus(42, 1, 3, status)},
        sequenceNumber);
}

PacketContext MakeContext(
    std::uint64_t timestampUs = 1000000,
    const std::string& certificate = "ssem-cert-A")
{
    PacketContext context{};
    context.timestamp = timestampUs;
    context.verifiedCertificateIdHex = certificate;
    return context;
}

SsemMessageReplayKey MakeMessageKey(
    const std::string& certificate = "ssem-cert-A",
    std::uint32_t stationId = 9002)
{
    SsemMessageReplayKey key{};
    key.certificateIdHex = certificate;
    key.senderStationId = stationId;
    return key;
}

SsemReplayKey MakeIntersectionKey(
    std::uint16_t intersectionId = 42,
    std::optional<std::uint16_t> region = 1,
    const std::string& certificate = "ssem-cert-A",
    std::uint32_t stationId = 9002)
{
    SsemReplayKey key{};
    key.certificateIdHex = certificate;
    key.senderStationId = stationId;
    key.region = region;
    key.intersectionId = intersectionId;
    return key;
}

bool SameEntry(
    const SsemReplayEntry& left,
    const SsemReplayEntry& right)
{
    return left.hasSequence == right.hasSequence &&
           left.sequence == right.sequence &&
           left.fingerprints == right.fingerprints;
}

template <typename Map>
bool SameMap(const Map& left, const Map& right)
{
    if (left.size() != right.size())
    {
        return false;
    }

    for (const auto& [key, entry] : left)
    {
        const auto found = right.find(key);
        if (found == right.end() ||
            !SameEntry(entry, found->second))
        {
            return false;
        }
    }
    return true;
}

bool SameReplay(
    const SsemReplayContext& left,
    const SsemReplayContext& right)
{
    return SameMap(left.messages, right.messages) &&
           SameMap(left.intersections, right.intersections);
}

bool Seed(
    SsemReplayContext& replay,
    const SsemMessage& message,
    const std::string& certificate = "ssem-cert-A")
{
    auto context = MakeContext(1000000, certificate);
    return SsemReplayProtection::Process(
               context,
               message,
               replay,
               certificate) == SsemReplayDecision::Accepted;
}

bool EntryMatches(
    const SsemReplayContext& replay,
    const SsemMessageReplayKey& messageKey,
    const SsemReplayKey& intersectionKey,
    std::uint8_t messageSequence,
    std::uint8_t intersectionSequence)
{
    const auto messageEntry = replay.messages.find(messageKey);
    const auto intersectionEntry =
        replay.intersections.find(intersectionKey);
    return messageEntry != replay.messages.end() &&
           intersectionEntry != replay.intersections.end() &&
           messageEntry->second.hasSequence &&
           messageEntry->second.sequence == messageSequence &&
           intersectionEntry->second.hasSequence &&
           intersectionEntry->second.sequence ==
               intersectionSequence &&
           !messageEntry->second.fingerprints.empty() &&
           !intersectionEntry->second.fingerprints.empty();
}

bool ExpectConflictWithoutMutation(
    const SsemMessage& original,
    const SsemMessage& changed)
{
    SsemReplayContext replay{};
    if (!Seed(replay, original))
    {
        return false;
    }

    const SsemReplayContext before = replay;
    auto context = MakeContext(2000000, "ssem-cert-A");
    const auto decision = SsemReplayProtection::Process(
        context, changed, replay, "ssem-cert-A");
    return decision == SsemReplayDecision::Conflict &&
           SameReplay(before, replay);
}

bool ExpectDuplicateWithoutMutation(
    const SsemMessage& original,
    const SsemMessage& repeated)
{
    SsemReplayContext replay{};
    if (!Seed(replay, original))
    {
        return false;
    }

    const SsemReplayContext before = replay;
    auto context = MakeContext(2000000, "ssem-cert-A");
    const auto decision = SsemReplayProtection::Process(
        context, repeated, replay, "ssem-cert-A");
    return decision == SsemReplayDecision::Duplicate &&
           SameReplay(before, replay);
}

void TestAcceptedCreatesBothLevels()
{
    SsemReplayContext replay{};
    const auto message = MakeSingleMessage(1);
    const auto decision = SsemReplayProtection::Process(
        MakeContext(), message, replay);

    Check(
        "ACCEPTED_DECISION",
        decision == SsemReplayDecision::Accepted);

    Check(
        "ACCEPTED_CREATES_MESSAGE_AND_INTERSECTION_ENTRIES",
        EntryMatches(
            replay,
            MakeMessageKey(),
            MakeIntersectionKey(),
            1,
            3));

    Check(
        "KEYS_ARE_LOOKUPABLE_BY_EQUALITY_AND_HASH",
        replay.messages.count(MakeMessageKey()) == 1 &&
            replay.intersections.count(MakeIntersectionKey()) == 1 &&
            SsemReplayKeyHash{}(MakeIntersectionKey()) ==
                SsemReplayKeyHash{}(MakeIntersectionKey()) &&
            SsemMessageReplayKeyHash{}(MakeMessageKey()) ==
                SsemMessageReplayKeyHash{}(MakeMessageKey()));

    const auto& messageEntry = replay.messages.at(MakeMessageKey());
    const auto& intersectionEntry =
        replay.intersections.at(MakeIntersectionKey());
    Check(
        "FINGERPRINTS_ARE_CANONICAL_TOKEN_VECTORS",
        messageEntry.fingerprints.size() > 1 &&
            intersectionEntry.fingerprints.size() > 1);
}

void TestRepeatedMessageIsDuplicateWithoutMutation()
{
    SsemReplayContext replay{};
    const auto message = MakeSingleMessage(1);
    Check("REPEATED_BASELINE_SEEDED", Seed(replay, message));

    const SsemReplayContext before = replay;
    const auto decision = SsemReplayProtection::Process(
        MakeContext(2000000), message, replay);

    Check(
        "REPEATED_MESSAGE_IS_DUPLICATE",
        decision == SsemReplayDecision::Duplicate);
    Check(
        "REPEATED_MESSAGE_DOES_NOT_MUTATE_STATE",
        SameReplay(before, replay));
}

void TestRefreshedTimestampKeepsDuplicate()
{
    const auto original = MakeSingleMessage(1);
    auto refreshed = original;
    refreshed.timestamp.dSecond = 679;

    Check(
        "MESSAGE_TIMESTAMP_REFRESH_SAME_SEQUENCE_IS_DUPLICATE",
        ExpectDuplicateWithoutMutation(original, refreshed));
}

void TestFingerprintCoversSemanticFields()
{
    const auto original = MakeSingleMessage(1);

    auto changed = original;
    changed.statuses.front().packages.front().status =
        SsemResponseStatus::Rejected;
    Check(
        "FINGERPRINT_STATUS_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().requester->requestId = 8;
    Check(
        "FINGERPRINT_REQUEST_ID_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().requester->sequenceNumber = 6;
    Check(
        "FINGERPRINT_REQUEST_SEQUENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().requester->role = 4;
    Check(
        "FINGERPRINT_ROLE_VALUE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().requester->role =
        std::nullopt;
    Check(
        "FINGERPRINT_ROLE_PRESENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().inbound.lane = 5;
    Check(
        "FINGERPRINT_INBOUND_LANE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().outbound =
        SsemLaneAccess{9};
    Check(
        "FINGERPRINT_OUTBOUND_LANE_VALUE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().outbound =
        std::nullopt;
    Check(
        "FINGERPRINT_OUTBOUND_LANE_PRESENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().estimatedArrival =
        SsemUtcTime{12346, 101};
    Check(
        "FINGERPRINT_ESTIMATED_ARRIVAL_VALUE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().estimatedArrival =
        std::nullopt;
    Check(
        "FINGERPRINT_ESTIMATED_ARRIVAL_PRESENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().durationMs = 5001;
    Check(
        "FINGERPRINT_DURATION_VALUE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.front().durationMs =
        std::nullopt;
    Check(
        "FINGERPRINT_DURATION_PRESENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().packages.push_back(MakePackage());
    Check(
        "FINGERPRINT_RESPONSE_LIST_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.front().sequenceNumber = 4;
    Check(
        "FINGERPRINT_INTERSECTION_SEQUENCE_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));

    changed = original;
    changed.statuses.push_back(
        MakeStatus(43, 1, 4, SsemResponseStatus::Processing));
    Check(
        "FINGERPRINT_MULTI_INTERSECTION_CHANGE_CONFLICTS",
        ExpectConflictWithoutMutation(original, changed));
}

void TestIntersectionLevelReplay()
{
    const auto original = MakeSingleMessage(5);

    {
        SsemReplayContext replay{};
        if (!Seed(replay, original))
        {
            Check("INTERSECTION_DUPLICATE_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto repeatedIntersection = original;
        repeatedIntersection.sequenceNumber = 6;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), repeatedIntersection, replay);
        Check(
            "INTERSECTION_SAME_SEQUENCE_SAME_FINGERPRINT_DUPLICATE",
            decision == SsemReplayDecision::Duplicate &&
                SameReplay(before, replay));
    }

    {
        SsemReplayContext replay{};
        if (!Seed(replay, original))
        {
            Check("INTERSECTION_CONFLICT_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto changedIntersection = original;
        changedIntersection.sequenceNumber = 6;
        changedIntersection.statuses.front().packages.front().status =
            SsemResponseStatus::Rejected;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), changedIntersection, replay);
        Check(
            "INTERSECTION_SAME_SEQUENCE_CHANGED_FINGERPRINT_CONFLICT",
            decision == SsemReplayDecision::Conflict &&
                SameReplay(before, replay));
    }

    {
        SsemReplayContext replay{};
        if (!Seed(replay, original))
        {
            Check("INTERSECTION_OUT_OF_ORDER_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto olderIntersection = original;
        olderIntersection.sequenceNumber = 6;
        olderIntersection.statuses.front().sequenceNumber = 2;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), olderIntersection, replay);
        Check(
            "INTERSECTION_OLDER_SEQUENCE_OUT_OF_ORDER",
            decision == SsemReplayDecision::OutOfOrder &&
                SameReplay(before, replay));
    }

    {
        SsemReplayContext replay{};
        if (!Seed(replay, original))
        {
            Check("INTERSECTION_FORWARD_BASELINE_SEEDED", false);
            return;
        }
        auto newerIntersection = original;
        newerIntersection.sequenceNumber = 6;
        newerIntersection.statuses.front().sequenceNumber = 8;
        newerIntersection.statuses.front().packages.front().status =
            SsemResponseStatus::Rejected;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), newerIntersection, replay);
        Check(
            "INTERSECTION_NEWER_SEQUENCE_UPDATES_VIEW",
            decision == SsemReplayDecision::Accepted &&
                EntryMatches(
                    replay,
                    MakeMessageKey(),
                    MakeIntersectionKey(),
                    6,
                    8));
    }
}

void TestSequenceArithmeticAndWrap()
{
    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 127)},
            127);
        auto wrapped = MakeMessage(
            {MakeStatus(42, 1, 0)},
            0);
        Check("WRAP_127_TO_0_BASELINE_SEEDED", Seed(replay, seeded));
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), wrapped, replay);
        Check(
            "SEQUENCE_127_TO_0_ACCEPTED_AT_BOTH_LEVELS",
            decision == SsemReplayDecision::Accepted &&
                EntryMatches(
                    replay,
                    MakeMessageKey(),
                    MakeIntersectionKey(),
                    0,
                    0));
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 0)},
            0);
        auto backwards = MakeMessage(
            {MakeStatus(42, 1, 127)},
            127);
        Check("WRAP_BACKWARDS_BASELINE_SEEDED", Seed(replay, seeded));
        const SsemReplayContext before = replay;
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), backwards, replay);
        Check(
            "SEQUENCE_0_TO_127_OUT_OF_ORDER",
            decision == SsemReplayDecision::OutOfOrder &&
                SameReplay(before, replay));
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 0)},
            0);
        auto forward63 = MakeMessage(
            {MakeStatus(42, 1, 63)},
            63);
        Check("DISTANCE_63_BASELINE_SEEDED", Seed(replay, seeded));
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), forward63, replay);
        Check(
            "SEQUENCE_DISTANCE_63_ACCEPTED",
            decision == SsemReplayDecision::Accepted &&
                EntryMatches(
                    replay,
                    MakeMessageKey(),
                    MakeIntersectionKey(),
                    63,
                    63));
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 0)},
            0);
        auto forward64 = MakeMessage(
            {MakeStatus(42, 1, 64)},
            64);
        Check("DISTANCE_64_BASELINE_SEEDED", Seed(replay, seeded));
        const SsemReplayContext before = replay;
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), forward64, replay);
        Check(
            "SEQUENCE_DISTANCE_64_REJECTED_WITHOUT_MUTATION",
            decision == SsemReplayDecision::OutOfOrder &&
                SameReplay(before, replay));
    }
}

void TestDecisionPriority()
{
    const auto seeded = MakeSingleMessage(5);

    // OutOfOrder at message level beats Duplicate at intersection level.
    {
        SsemReplayContext replay{};
        if (!Seed(replay, seeded))
        {
            Check("PRIORITY_OOD_DUP_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto incoming = seeded;
        incoming.sequenceNumber = 4;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "OUT_OF_ORDER_BEATS_DUPLICATE",
            decision == SsemReplayDecision::OutOfOrder &&
                SameReplay(before, replay));
    }

    // Conflict at intersection level beats OutOfOrder at message level.
    {
        SsemReplayContext replay{};
        if (!Seed(replay, seeded))
        {
            Check("PRIORITY_CONFLICT_OOD_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto incoming = seeded;
        incoming.sequenceNumber = 4;
        incoming.statuses.front().packages.front().status =
            SsemResponseStatus::Rejected;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "CONFLICT_BEATS_OUT_OF_ORDER",
            decision == SsemReplayDecision::Conflict &&
                SameReplay(before, replay));
    }

    // Conflict in one intersection beats Duplicate in another.
    {
        SsemReplayContext replay{};
        const auto twoIntersections = MakeMessage(
            {MakeStatus(42, 1, 7),
             MakeStatus(43, 1, 9)},
            5);
        if (!Seed(replay, twoIntersections))
        {
            Check("PRIORITY_CONFLICT_DUP_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto incoming = twoIntersections;
        incoming.sequenceNumber = 6;
        incoming.statuses[1].packages.front().status =
            SsemResponseStatus::Rejected;

        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "CONFLICT_BEATS_DUPLICATE",
            decision == SsemReplayDecision::Conflict &&
                SameReplay(before, replay));
    }
}

void TestMultiIntersectionAtomicity()
{
    {
        SsemReplayContext replay{};
        const auto message = MakeMessage(
            {MakeStatus(42, 1, 2),
             MakeStatus(43, 2, 5)},
            3);
        const auto decision = SsemReplayProtection::Process(
            MakeContext(), message, replay);
        Check(
            "MULTI_INTERSECTION_ACCEPTED_CREATES_ALL_ENTRIES",
            decision == SsemReplayDecision::Accepted &&
                replay.messages.size() == 1 &&
                replay.intersections.size() == 2 &&
                EntryMatches(
                    replay,
                    MakeMessageKey(),
                    MakeIntersectionKey(42, 1),
                    3,
                    2) &&
                EntryMatches(
                    replay,
                    MakeMessageKey(),
                    MakeIntersectionKey(43, 2),
                    3,
                    5));
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 2)},
            1);
        if (!Seed(replay, seeded))
        {
            Check("MIXED_DUPLICATE_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        const auto incoming = MakeMessage(
            {MakeStatus(42, 1, 2),
             MakeStatus(43, 1, 1)},
            2);
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "MIXED_DUPLICATE_AND_NEW_IS_ATOMIC",
            decision == SsemReplayDecision::Duplicate &&
                SameReplay(before, replay) &&
                replay.intersections.find(
                    MakeIntersectionKey(43, 1)) ==
                    replay.intersections.end());
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 10)},
            1);
        if (!Seed(replay, seeded))
        {
            Check("MIXED_OUT_OF_ORDER_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        const auto incoming = MakeMessage(
            {MakeStatus(42, 1, 9),
             MakeStatus(43, 1, 1)},
            2);
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "MIXED_OUT_OF_ORDER_AND_NEW_IS_ATOMIC",
            decision == SsemReplayDecision::OutOfOrder &&
                SameReplay(before, replay) &&
                replay.intersections.find(
                    MakeIntersectionKey(43, 1)) ==
                    replay.intersections.end());
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 2)},
            1);
        if (!Seed(replay, seeded))
        {
            Check("MIXED_CONFLICT_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto incoming = MakeMessage(
            {MakeStatus(42, 1, 2),
             MakeStatus(43, 1, 1)},
            2);
        incoming.statuses.front().packages.front().status =
            SsemResponseStatus::Rejected;
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), incoming, replay);
        Check(
            "MIXED_CONFLICT_AND_NEW_IS_ATOMIC",
            decision == SsemReplayDecision::Conflict &&
                SameReplay(before, replay) &&
                replay.intersections.find(
                    MakeIntersectionKey(43, 1)) ==
                    replay.intersections.end());
    }
}

void TestInvalidMessages()
{
    {
        SsemReplayContext replay{};
        auto message = MakeMessage(
            {MakeStatus(42, 1, 2),
             MakeStatus(42, 1, 3)},
            1);
        const auto decision = SsemReplayProtection::Process(
            MakeContext(), message, replay);
        Check(
            "DUPLICATE_INTERSECTION_IDENTITY_IN_MESSAGE_INVALID",
            decision == SsemReplayDecision::Invalid &&
                replay.messages.empty() &&
                replay.intersections.empty());
    }

    {
        SsemReplayContext replay{};
        const auto seeded = MakeSingleMessage(1);
        if (!Seed(replay, seeded))
        {
            Check("INVALID_EXISTING_REPLAY_BASELINE_SEEDED", false);
            return;
        }
        const SsemReplayContext before = replay;
        auto invalid = MakeMessage(
            {MakeStatus(42, 1, 2),
             MakeStatus(42, 1, 3)},
            2);
        const auto decision = SsemReplayProtection::Process(
            MakeContext(2000000), invalid, replay);
        Check(
            "INVALID_MESSAGE_DOES_NOT_MUTATE_EXISTING_REPLAY",
            decision == SsemReplayDecision::Invalid &&
                SameReplay(before, replay));
    }

    {
        SsemReplayContext replay{};
        auto missingRequester = MakeSingleMessage(1);
        missingRequester.statuses.front().packages.front().requester =
            std::nullopt;
        Check(
            "MISSING_REQUESTER_IS_INVALID",
            SsemReplayProtection::Process(
                MakeContext(), missingRequester, replay) ==
                SsemReplayDecision::Invalid &&
                replay.messages.empty());

        auto unknownStatus = MakeSingleMessage(
            1, SsemResponseStatus::Unknown);
        Check(
            "UNKNOWN_STATUS_IS_INVALID",
            SsemReplayProtection::Process(
                MakeContext(), unknownStatus, replay) ==
                SsemReplayDecision::Invalid &&
                replay.messages.empty());

        auto unsupportedStatus = MakeSingleMessage(
            1, static_cast<SsemResponseStatus>(8));
        Check(
            "UNSUPPORTED_STATUS_IS_INVALID",
            SsemReplayProtection::Process(
                MakeContext(), unsupportedStatus, replay) ==
                SsemReplayDecision::Invalid &&
                replay.messages.empty());
    }
}

void TestIndependentIdentities()
{
    const auto message = MakeSingleMessage(1);

    SsemReplayContext replay{};
    auto certA = MakeContext(1000000, "cert-A");
    auto certB = MakeContext(1000000, "cert-B");
    Check(
        "DIFFERENT_CERTIFICATES_ACCEPTED_INDEPENDENTLY",
        SsemReplayProtection::Process(
            certA, message, replay, "cert-A") ==
            SsemReplayDecision::Accepted &&
            SsemReplayProtection::Process(
                certB, message, replay, "cert-B") ==
                SsemReplayDecision::Accepted &&
            replay.messages.size() == 2 &&
            replay.intersections.size() == 2);

    auto otherStation = message;
    otherStation.stationId = 9003;
    Check(
        "DIFFERENT_SENDER_STATION_ACCEPTED_INDEPENDENTLY",
        SsemReplayProtection::Process(
            MakeContext(), otherStation, replay) ==
            SsemReplayDecision::Accepted &&
            replay.messages.size() == 3);

    auto regionSix = MakeSingleMessage(2);
    regionSix.statuses.front().intersection.region = 6;
    Check(
        "DIFFERENT_REGION_ACCEPTED_AS_DISTINCT_IDENTITY",
        SsemReplayProtection::Process(
            MakeContext(), regionSix, replay) ==
            SsemReplayDecision::Accepted &&
            replay.intersections.count(
                MakeIntersectionKey(42, 6)) == 1);

    auto noRegion = MakeSingleMessage(3);
    noRegion.statuses.front().intersection.region = std::nullopt;
    Check(
        "ABSENT_REGION_ACCEPTED_AS_DISTINCT_IDENTITY",
        SsemReplayProtection::Process(
            MakeContext(), noRegion, replay) ==
            SsemReplayDecision::Accepted &&
            replay.intersections.count(
                MakeIntersectionKey(42, std::nullopt)) == 1);
}

} // namespace

int main()
{
    TestAcceptedCreatesBothLevels();
    TestRepeatedMessageIsDuplicateWithoutMutation();
    TestRefreshedTimestampKeepsDuplicate();
    TestFingerprintCoversSemanticFields();
    TestIntersectionLevelReplay();
    TestSequenceArithmeticAndWrap();
    TestDecisionPriority();
    TestMultiIntersectionAtomicity();
    TestInvalidMessages();
    TestIndependentIdentities();

    std::cout << "SSEM_REPLAY_PASSED=" << passed << '\n';
    std::cout << "SSEM_REPLAY_FAILED=" << failed << '\n';
    std::cout << "SSEM_REPLAY="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';
    return failed == 0 ? 0 : 1;
}
