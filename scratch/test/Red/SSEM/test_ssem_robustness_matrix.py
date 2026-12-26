#!/usr/bin/env python3

"""Negative robustness matrix and closeout contract for SSEM (12.2.17)."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[4]
INTEGRATION = ROOT / "scratch/vanetza_integration"

DIRECT_SOURCE = r"""
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"
#include "vanetza_integration/ssem/replay/ssem_replay_protection.h"
#include "vanetza_integration/ssem/security/ssem_ssp_validator.h"
#include "vanetza_integration/ssem/types/ssem_message.h"

using namespace ns3;

namespace
{
bool passed = true;

void Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    passed = passed && condition;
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
        if (found == right.end() || !SameEntry(entry, found->second))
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

void CheckSemanticReason(
    const char* name,
    const SsemMessage& message,
    const char* expected)
{
    const char* reason = SsemSemanticValidationError(message);
    const bool matched =
        reason != nullptr && std::string(reason) == expected;
    if (!matched)
    {
        std::cerr << name << " expected=" << expected
                  << " actual=" << (reason ? reason : "<null>") << '\n';
    }
    Check(name, matched && !IsValidSsemMessage(message));
}

void TestHeaderCardinalityIdsLanesTimeDurationEnum()
{
    const auto valid = MakeSingleMessage(1);
    Check(
        "VALID_BASELINE_MESSAGE_ACCEPTED",
        IsValidSsemMessage(valid) &&
            SsemSemanticValidationError(valid) == nullptr);

    {
        auto missing = valid;
        missing.sequenceNumber.reset();
        CheckSemanticReason(
            "HEADER_SSM_SEQUENCE_MISSING_REJECTED",
            missing,
            "missing_ssem_sequence_number");
    }
    {
        auto message = valid;
        message.sequenceNumber = 128;
        CheckSemanticReason(
            "ID_SSM_SEQUENCE_128_REJECTED",
            message,
            "ssem_sequence_out_of_range");
    }
    {
        auto message = valid;
        message.stationId = 0;
        CheckSemanticReason(
            "ID_STATION_ZERO_REJECTED",
            message,
            "ssem_station_id_zero");
    }
    {
        auto message = valid;
        message.statuses.front().sequenceNumber = 128;
        CheckSemanticReason(
            "ID_STATUS_SEQUENCE_128_REJECTED",
            message,
            "ssem_status_sequence_out_of_range");
    }
    {
        auto message = valid;
        message.statuses.front().packages.front().requester =
            std::nullopt;
        CheckSemanticReason(
            "HEADER_REQUESTER_MISSING_REJECTED",
            message,
            "missing_ssem_requester");
    }
    {
        auto message = valid;
        message.statuses.front().packages.front().requester->stationId =
            0;
        CheckSemanticReason(
            "ID_REQUESTER_STATION_ZERO_REJECTED",
            message,
            "invalid_ssem_requester_station_id");
    }
    {
        auto message = valid;
        message.statuses.front()
            .packages.front()
            .requester->sequenceNumber = 128;
        CheckSemanticReason(
            "ID_REQUESTER_SEQUENCE_128_REJECTED",
            message,
            "ssem_requester_sequence_out_of_range");
    }
    {
        auto message = valid;
        message.timestamp.minuteOfYear = 527040;
        CheckSemanticReason(
            "TIME_MINUTE_OF_YEAR_INVALID_REJECTED",
            message,
            "invalid_ssem_timestamp");
    }
    {
        auto message = valid;
        message.timestamp.dSecond = 60000;
        CheckSemanticReason(
            "TIME_DSECOND_INVALID_REJECTED",
            message,
            "invalid_ssem_timestamp");
    }
    {
        auto message = valid;
        message.statuses.front()
            .packages.front()
            .estimatedArrival = SsemUtcTime{527040, 0};
        CheckSemanticReason(
            "TIME_ESTIMATED_ARRIVAL_MINUTE_INVALID_REJECTED",
            message,
            "invalid_ssem_estimated_arrival");
    }
    {
        auto message = valid;
        message.statuses.front()
            .packages.front()
            .estimatedArrival = SsemUtcTime{12346, 60000};
        CheckSemanticReason(
            "TIME_ESTIMATED_ARRIVAL_DSECOND_INVALID_REJECTED",
            message,
            "invalid_ssem_estimated_arrival");
    }
    {
        auto message = valid;
        message.statuses.clear();
        CheckSemanticReason(
            "CARDINALITY_EMPTY_STATUS_LIST_REJECTED",
            message,
            "invalid_ssem_status_list");
    }
    {
        auto message = valid;
        message.statuses.front().packages.clear();
        CheckSemanticReason(
            "CARDINALITY_EMPTY_PACKAGE_LIST_REJECTED",
            message,
            "invalid_ssem_status_package_list");
    }

    {
        auto one = valid;
        Check(
            "CARDINALITY_1X1_ACCEPTED",
            one.statuses.size() == 1 &&
                one.statuses.front().packages.size() == 1 &&
                IsValidSsemMessage(one));
    }
    {
        auto message = valid;
        message.statuses.clear();
        for (std::uint16_t id = 0; id < 32; ++id)
        {
            message.statuses.push_back(
                MakeStatus(id, 1, 3, SsemResponseStatus::Processing));
        }
        Check(
            "CARDINALITY_32_STATUSES_ACCEPTED",
            message.statuses.size() == 32 &&
                IsValidSsemMessage(message));
        message.statuses.push_back(MakeStatus(32));
        CheckSemanticReason(
            "CARDINALITY_33_STATUSES_REJECTED",
            message,
            "invalid_ssem_status_list");
    }
    {
        auto message = valid;
        for (std::uint8_t requestId = 1; requestId < 32; ++requestId)
        {
            auto package = MakePackage();
            package.requester = MakeRequester(
                9001, requestId, 5, 3);
            message.statuses.front().packages.push_back(package);
        }
        Check(
            "CARDINALITY_1X32_PACKAGES_ACCEPTED",
            message.statuses.size() == 1 &&
                message.statuses.front().packages.size() == 32 &&
                IsValidSsemMessage(message));
        message.statuses.front().packages.push_back(MakePackage());
        CheckSemanticReason(
            "CARDINALITY_33_PACKAGES_REJECTED",
            message,
            "invalid_ssem_status_package_list");
    }

    {
        auto message = valid;
        message.timestamp = SsemUtcTime{0, 0};
        message.sequenceNumber = 127;
        message.stationId = 0xFFFFFFFFU;
        auto& status = message.statuses.front();
        status.sequenceNumber = 127;
        status.intersection.id = 0;
        status.intersection.region = 65535;
        auto& package = status.packages.front();
        package.requester = MakeRequester(
            0xFFFFFFFFU, 255, 127, 65535);
        package.inbound.lane = 0;
        package.outbound = SsemLaneAccess{255};
        package.estimatedArrival = SsemUtcTime{527039, 59999};
        package.durationMs = 65535;
        Check(
            "BOUNDARY_IDS_LANES_TIME_DURATION_ACCEPTED",
            IsValidSsemMessage(message));
        package.durationMs = 0;
        Check(
            "BOUNDARY_DURATION_ZERO_ACCEPTED",
            IsValidSsemMessage(message));
    }

    bool allSupported = true;
    for (std::uint8_t value = 1; value <= 7; ++value)
    {
        auto message = valid;
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(value);
        allSupported = allSupported && IsValidSsemMessage(message);
    }
    Check("ENUM_ALL_SUPPORTED_STATUSES_1_TO_7_ACCEPTED", allSupported);

    {
        auto message = valid;
        message.statuses.front().packages.front().status =
            SsemResponseStatus::Unknown;
        CheckSemanticReason(
            "ENUM_UNKNOWN_STATUS_0_REJECTED",
            message,
            "unknown_ssem_status");
    }
    {
        auto message = valid;
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(8);
        CheckSemanticReason(
            "ENUM_EXTENSIBLE_STATUS_8_REJECTED",
            message,
            "unsupported_ssem_status");
    }
    {
        auto message = valid;
        message.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(255);
        CheckSemanticReason(
            "ENUM_EXTENSIBLE_STATUS_255_REJECTED",
            message,
            "unsupported_ssem_status");
    }
}

void TestSspNegativeMatrix()
{
    auto verdict = SsemSspValidator::Validate({0x01});
    Check(
        "SSP_01_AUTHORIZED",
        verdict.allowed && verdict.reason == "authorized");

    verdict = SsemSspValidator::Validate({});
    Check(
        "SSP_EMPTY_REJECTED",
        !verdict.allowed &&
            verdict.reason == "missing_ssem_ssp");

    verdict = SsemSspValidator::Validate({0x00});
    Check(
        "SSP_00_REJECTED",
        !verdict.allowed &&
            verdict.reason == "invalid_ssem_ssp_version");

    verdict = SsemSspValidator::Validate({0x02});
    Check(
        "SSP_02_REJECTED",
        !verdict.allowed &&
            verdict.reason == "invalid_ssem_ssp_version");

    verdict = SsemSspValidator::Validate({0x01, 0x00});
    Check(
        "SSP_0100_REJECTED",
        !verdict.allowed &&
            verdict.reason == "invalid_ssem_ssp_length");

    verdict = SsemSspValidator::Validate(
        {0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00});
    Check(
        "SSP_SREM_V3_REJECTED",
        !verdict.allowed &&
            verdict.reason == "invalid_ssem_ssp_length");
}

void TestReplayConcurrencyAndMultiIntersectionAtomic()
{
    const auto message = MakeSingleMessage(5);
    SsemReplayContext replay{};

    Check(
        "REPLAY_FIRST_ACCEPTED",
        SsemReplayProtection::Process(
            MakeContext(), message, replay, "ssem-cert-A") ==
            SsemReplayDecision::Accepted);
    Check(
        "REPLAY_CREATES_MESSAGE_AND_INTERSECTION_ENTRIES",
        replay.messages.count(MakeMessageKey()) == 1 &&
            replay.intersections.count(MakeIntersectionKey()) == 1);

    const auto before = replay;
    Check(
        "REPLAY_DUPLICATE_REJECTED",
        SsemReplayProtection::Process(
            MakeContext(2000000),
            message,
            replay,
            "ssem-cert-A") == SsemReplayDecision::Duplicate);
    Check(
        "REPLAY_DUPLICATE_DOES_NOT_MUTATE",
        SameReplay(before, replay));

    auto conflicted = message;
    conflicted.statuses.front().packages.front().status =
        SsemResponseStatus::Rejected;
    Check(
        "REPLAY_CONFLICT_REJECTED",
        SsemReplayProtection::Process(
            MakeContext(2000000),
            conflicted,
            replay,
            "ssem-cert-A") == SsemReplayDecision::Conflict);
    Check(
        "REPLAY_CONFLICT_DOES_NOT_MUTATE",
        SameReplay(before, replay));

    auto older = message;
    older.sequenceNumber = 4;
    older.statuses.front().sequenceNumber = 4;
    Check(
        "REPLAY_OUT_OF_ORDER_REJECTED",
        SsemReplayProtection::Process(
            MakeContext(2000000),
            older,
            replay,
            "ssem-cert-A") == SsemReplayDecision::OutOfOrder);
    Check(
        "REPLAY_OUT_OF_ORDER_DOES_NOT_MUTATE",
        SameReplay(before, replay));

    {
        SsemReplayContext wrapReplay{};
        auto seeded = MakeSingleMessage(127);
        seeded.statuses.front().sequenceNumber = 127;
        Check(
            "REPLAY_WRAP_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                seeded,
                wrapReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        auto wrapped = MakeSingleMessage(0);
        wrapped.statuses.front().sequenceNumber = 0;
        Check(
            "REPLAY_WRAP_127_TO_0_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                wrapped,
                wrapReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);

        SsemReplayContext backwards{};
        Check(
            "REPLAY_WRAP_BACKWARDS_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                wrapped,
                backwards,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        Check(
            "REPLAY_WRAP_0_TO_127_REJECTED",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                seeded,
                backwards,
                "ssem-cert-A") == SsemReplayDecision::OutOfOrder);
    }

    {
        SsemReplayContext distanceReplay{};
        const auto base = MakeSingleMessage(0);
        Check(
            "REPLAY_DISTANCE_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                base,
                distanceReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        auto distance63 = MakeSingleMessage(63);
        distance63.statuses.front().sequenceNumber = 63;
        Check(
            "REPLAY_DISTANCE_63_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                distance63,
                distanceReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);

        SsemReplayContext distance64Replay{};
        Check(
            "REPLAY_DISTANCE_64_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                base,
                distance64Replay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        const auto before64 = distance64Replay;
        auto distance64 = MakeSingleMessage(64);
        Check(
            "REPLAY_DISTANCE_64_REJECTED",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                distance64,
                distance64Replay,
                "ssem-cert-A") == SsemReplayDecision::OutOfOrder);
        Check(
            "REPLAY_DISTANCE_64_DOES_NOT_MUTATE",
            SameReplay(before64, distance64Replay));
    }

    {
        SsemReplayContext priorityReplay{};
        Check(
            "REPLAY_PRIORITY_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                message,
                priorityReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        auto olderConflict = message;
        olderConflict.sequenceNumber = 4;
        olderConflict.statuses.front().packages.front().status =
            SsemResponseStatus::Rejected;
        Check(
            "REPLAY_CONFLICT_BEATS_OUT_OF_ORDER",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                olderConflict,
                priorityReplay,
                "ssem-cert-A") == SsemReplayDecision::Conflict);
        auto olderDuplicate = message;
        olderDuplicate.sequenceNumber = 4;
        Check(
            "REPLAY_OUT_OF_ORDER_BEATS_DUPLICATE",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                olderDuplicate,
                priorityReplay,
                "ssem-cert-A") == SsemReplayDecision::OutOfOrder);
    }

    {
        SsemReplayContext multiReplay{};
        const auto multi = MakeMessage(
            {MakeStatus(42, 1, 1), MakeStatus(43, 1, 1)},
            1);
        Check(
            "MULTI_INTERSECTION_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                multi,
                multiReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        Check(
            "MULTI_INTERSECTION_ACCEPTED_CREATES_ALL_ENTRIES",
            multiReplay.messages.size() == 1 &&
                multiReplay.intersections.size() == 2 &&
                multiReplay.intersections.count(
                    MakeIntersectionKey(42)) == 1 &&
                multiReplay.intersections.count(
                    MakeIntersectionKey(43)) == 1);
    }

    {
        SsemReplayContext atomicReplay{};
        const auto seeded = MakeMessage(
            {MakeStatus(42, 1, 2)},
            1);
        Check(
            "MIXED_DUPLICATE_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                seeded,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        const auto beforeMixed = atomicReplay;
        const auto mixedDuplicate = MakeMessage(
            {MakeStatus(42, 1, 2), MakeStatus(43, 1, 1)},
            2);
        Check(
            "MIXED_DUPLICATE_AND_NEW_IS_ATOMIC",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                mixedDuplicate,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Duplicate);
        Check(
            "MIXED_DUPLICATE_REJECTION_DID_NOT_MUTATE",
            SameReplay(beforeMixed, atomicReplay) &&
                atomicReplay.intersections.count(
                    MakeIntersectionKey(43)) == 0);

        const auto mixedConflict = MakeMessage(
            {MakeStatus(42, 1, 2, SsemResponseStatus::Rejected),
             MakeStatus(43, 1, 1)},
            2);
        Check(
            "MIXED_CONFLICT_AND_NEW_IS_ATOMIC",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                mixedConflict,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Conflict);
        Check(
            "MIXED_CONFLICT_REJECTION_DID_NOT_MUTATE",
            SameReplay(beforeMixed, atomicReplay));

        auto mixedOutOfOrder = MakeMessage(
            {MakeStatus(42, 1, 1), MakeStatus(43, 1, 1)},
            2);
        Check(
            "MIXED_OUT_OF_ORDER_AND_NEW_IS_ATOMIC",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                mixedOutOfOrder,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::OutOfOrder);
        Check(
            "MIXED_OUT_OF_ORDER_REJECTION_DID_NOT_MUTATE",
            SameReplay(beforeMixed, atomicReplay));
    }

    {
        SsemReplayContext atomicReplay{};
        Check(
            "CONCURRENCY_ATOMIC_SEED_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                MakeSingleMessage(1),
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        const auto beforeInvalid = atomicReplay;
        const auto duplicateIdentity = MakeMessage(
            {MakeStatus(42, 1, 1), MakeStatus(42, 1, 1)},
            2);
        Check(
            "CONCURRENCY_DUPLICATE_INTERSECTION_IDENTITY_INVALID",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                duplicateIdentity,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Invalid);
        Check(
            "CONCURRENCY_DUPLICATE_IDENTITY_DID_NOT_MUTATE",
            SameReplay(beforeInvalid, atomicReplay));

        auto invalidSemantic = MakeSingleMessage(2);
        invalidSemantic.statuses.front().packages.front().status =
            SsemResponseStatus::Unknown;
        Check(
            "CONCURRENCY_INVALID_SEMANTIC_MESSAGE_REJECTED",
            SsemReplayProtection::Process(
                MakeContext(2000000),
                invalidSemantic,
                atomicReplay,
                "ssem-cert-A") == SsemReplayDecision::Invalid);
        Check(
            "CONCURRENCY_INVALID_SEMANTIC_DID_NOT_MUTATE",
            SameReplay(beforeInvalid, atomicReplay));
    }

    {
        SsemReplayContext identityReplay{};
        Check(
            "CONCURRENCY_BASELINE_STATION_ACCEPTED",
            SsemReplayProtection::Process(
                MakeContext(),
                MakeSingleMessage(1, SsemResponseStatus::Granted),
                identityReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        Check(
            "CONCURRENCY_OTHER_STATION_ACCEPTED_INDEPENDENTLY",
            SsemReplayProtection::Process(
                MakeContext(),
                MakeMessage({MakeStatus(42)}, 1, 9003),
                identityReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        Check(
            "CONCURRENCY_OTHER_CERTIFICATE_ACCEPTED_INDEPENDENTLY",
            SsemReplayProtection::Process(
                MakeContext(),
                MakeSingleMessage(1, SsemResponseStatus::Granted),
                identityReplay,
                "ssem-cert-B") == SsemReplayDecision::Accepted);
        Check(
            "CONCURRENCY_OTHER_REGION_ACCEPTED_INDEPENDENTLY",
            SsemReplayProtection::Process(
                MakeContext(),
                MakeMessage(
                    {MakeStatus(42, std::nullopt, 1)},
                    2,
                    9002),
                identityReplay,
                "ssem-cert-A") == SsemReplayDecision::Accepted);
        Check(
            "CONCURRENCY_IDENTITIES_DO_NOT_COLLIDE",
            identityReplay.messages.size() == 3 &&
                identityReplay.intersections.size() == 4);
    }
}

SremMessage MakeRequest()
{
    SremMessage request{};
    request.timestamp = {10000, 30000};
    request.sequenceNumber = 5;
    request.requestor.stationId = 4711;
    request.requestor.role = 10;

    SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = 7;
    package.requestType = SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = SremLaneAccess{10};
    package.estimatedArrival = SremUtcTime{10010, 5000};
    package.durationMs = 8000;
    request.requests = std::vector<SremRequestPackage>{package};
    return request;
}

SremRequestPackage MakeRequestPackage(std::uint8_t requestId = 8)
{
    SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = requestId;
    package.requestType = SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = SremLaneAccess{10};
    package.durationMs = 8000;
    return package;
}

SsemStatusPackage MakeResponsePackage(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    SsemResponseStatus status = SsemResponseStatus::Granted)
{
    SsemStatusPackage package{};
    package.requester = MakeRequester(
        request.requestor.stationId,
        requestPackage.requestId,
        static_cast<std::uint8_t>(*request.sequenceNumber),
        request.requestor.role);
    package.inbound.lane = requestPackage.inbound.lane;
    if (requestPackage.outbound)
    {
        package.outbound =
            SsemLaneAccess{requestPackage.outbound->lane};
    }
    if (requestPackage.durationMs)
    {
        package.durationMs =
            static_cast<std::uint16_t>(
                *requestPackage.durationMs - 3000U);
    }
    package.status = status;
    return package;
}

SsemMessage MakeResponse(
    const SremMessage& request,
    const SremRequestPackage& requestPackage,
    SsemResponseStatus status = SsemResponseStatus::Granted)
{
    SsemMessage response{};
    response.stationId = 9002;
    response.timestamp = {10000, 30000};
    response.sequenceNumber = 1;
    SsemStatus ssemStatus{};
    ssemStatus.sequenceNumber = 1;
    ssemStatus.intersection.region =
        requestPackage.intersection.region;
    ssemStatus.intersection.id = requestPackage.intersection.id;
    ssemStatus.packages.push_back(
        MakeResponsePackage(request, requestPackage, status));
    response.statuses.push_back(ssemStatus);
    return response;
}

SremMessage MakeCancellation(
    const SremMessage& request,
    const SremRequestPackage& requestPackage)
{
    SremMessage cancellation = request;
    cancellation.sequenceNumber = static_cast<std::uint8_t>(
        (*request.sequenceNumber + 1U) & 0x7FU);
    SremRequestPackage package = requestPackage;
    package.requestType = SremRequestType::PriorityCancellation;
    cancellation.requests =
        std::vector<SremRequestPackage>{package};
    return cancellation;
}

bool RemainingStatusesStayInEnum(const SsemMessage& response)
{
    for (const auto& status : response.statuses)
    {
        for (const auto& package : status.packages)
        {
            if (static_cast<std::uint8_t>(package.status) > 7U)
            {
                return false;
            }
        }
    }
    return true;
}

void TestCorrelationLaneDurationCancel()
{
    const auto request = MakeRequest();
    const auto& package = request.requests->front();

    Check(
        "CORRELATION_GRANTED_BASELINE_ACCEPTED",
        SsemCorrelation::Evaluate(
            request, package, MakeResponse(request, package)).matched);
    {
        const auto processing = SsemCorrelation::Evaluate(
            request,
            package,
            MakeResponse(
                request, package, SsemResponseStatus::Processing));
        Check(
            "CORRELATION_PROCESSING_IS_NOT_GRANTED",
            processing.matched &&
                !processing.terminal &&
                processing.reason == "processing");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().inbound.lane = 3;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "LANE_INBOUND_MISMATCH_REJECTED",
            !result.matched &&
                result.reason == "inbound_lane_mismatch");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().outbound =
            SsemLaneAccess{11};
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "LANE_OUTBOUND_MISMATCH_REJECTED",
            !result.matched &&
                result.reason == "outbound_lane_mismatch");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().outbound.reset();
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "LANE_OUTBOUND_MISSING_REJECTED",
            !result.matched &&
                result.reason == "outbound_lane_mismatch");
    }
    {
        auto requestWithoutOutbound = request;
        requestWithoutOutbound.requests->front().outbound.reset();
        auto response = MakeResponse(
            requestWithoutOutbound,
            requestWithoutOutbound.requests->front());
        response.statuses.front().packages.front().outbound =
            SsemLaneAccess{10};
        const auto result = SsemCorrelation::Evaluate(
            requestWithoutOutbound,
            requestWithoutOutbound.requests->front(),
            response);
        Check(
            "LANE_UNEXPECTED_OUTBOUND_REJECTED",
            !result.matched &&
                result.reason == "outbound_lane_mismatch");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().requester->role =
            std::nullopt;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "CORRELATION_ROLE_MISSING_REJECTED",
            !result.matched && result.reason == "role_missing");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().requester->role = 11;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "CORRELATION_ROLE_MISMATCH_REJECTED",
            !result.matched && result.reason == "role_mismatch");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().durationMs = 8001;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "DURATION_LONGER_REJECTED",
            !result.matched &&
                result.reason == "response_duration_exceeds_requested");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().durationMs = 7999;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "DURATION_SHORTER_ACCEPTED",
            result.matched && result.reason == "granted");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().durationMs.reset();
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "DURATION_MISSING_RESPONSE_ACCEPTED",
            result.matched && result.reason == "granted");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().status =
            SsemResponseStatus::Unknown;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "CORRELATION_UNKNOWN_STATUS_REJECTED",
            !result.matched && result.reason == "unknown_status");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().packages.front().status =
            static_cast<SsemResponseStatus>(8);
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "CORRELATION_EXTENSION_STATUS_REJECTED",
            !result.matched &&
                result.reason == "unsupported_ssem_status");
    }
    {
        auto response = MakeResponse(request, package);
        response.statuses.front().intersection.id = 43;
        const auto result =
            SsemCorrelation::Evaluate(request, package, response);
        Check(
            "CORRELATION_OTHER_INTERSECTION_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        const auto requestB = MakeRequest();
        const auto packageB = MakeRequestPackage(8);
        const auto requestC = MakeRequest();
        auto packageC = MakeRequestPackage(9);
        packageC.intersection.id = 43;

        auto response = MakeResponse(request, package);
        response.statuses.front().packages.push_back(
            MakeResponsePackage(
                requestB,
                packageB,
                SsemResponseStatus::Processing));
        SsemStatus secondIntersection{};
        secondIntersection.sequenceNumber = 2;
        secondIntersection.intersection.region = 1;
        secondIntersection.intersection.id = 43;
        secondIntersection.packages.push_back(
            MakeResponsePackage(
                requestC,
                packageC,
                SsemResponseStatus::Requested));
        response.statuses.push_back(secondIntersection);

        const auto cancellationA =
            MakeCancellation(request, package);
        bool suppressed = true;
        const bool removed = SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_REMOVES_ONLY_MATCHED_PACKAGE",
            removed && !suppressed &&
                response.statuses.size() == 2 &&
                response.statuses.front().packages.size() == 1 &&
                response.statuses.front()
                        .packages.front()
                        .requester->requestId == 8 &&
                response.statuses[1].packages.size() == 1 &&
                RemainingStatusesStayInEnum(response));

        const auto cancellationB =
            MakeCancellation(requestB, packageB);
        bool suppressedAfterB = false;
        const bool removedB = SsemCorrelation::ApplyCancellation(
            cancellationB,
            cancellationB.requests->front(),
            response,
            suppressedAfterB);
        Check(
            "CANCEL_OMITS_EMPTY_INTERSECTION",
            removedB && !suppressedAfterB &&
                response.statuses.size() == 1 &&
                response.statuses.front().intersection.id == 43);
    }

    {
        auto response = MakeResponse(request, package);
        const auto cancellation = MakeCancellation(request, package);
        bool suppressed = false;
        const bool removed = SsemCorrelation::ApplyCancellation(
            cancellation,
            cancellation.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_LAST_PACKAGE_SUPPRESSES_EMPTY_SSEM",
            removed && suppressed && response.statuses.empty());
    }
    {
        SsemMessage empty{};
        empty.stationId = 9002;
        empty.timestamp = {10000, 30000};
        empty.sequenceNumber = 1;
        const auto cancellation = MakeCancellation(request, package);
        bool suppressed = false;
        const bool removed = SsemCorrelation::ApplyCancellation(
            cancellation,
            cancellation.requests->front(),
            empty,
            suppressed);
        Check(
            "CANCEL_EMPTY_SSEM_IS_SUPPRESSED",
            !removed && suppressed && empty.statuses.empty());
    }
    {
        auto response = MakeResponse(request, package);
        auto wrongSequence = MakeCancellation(request, package);
        wrongSequence.sequenceNumber = 7;
        bool suppressed = true;
        const bool removed = SsemCorrelation::ApplyCancellation(
            wrongSequence,
            wrongSequence.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_WRONG_SEQUENCE_DOES_NOT_MUTATE",
            !removed && !suppressed &&
                response.statuses.size() == 1 &&
                response.statuses.front().packages.size() == 1);
    }
    {
        auto response = MakeResponse(request, package);
        auto wrongType = MakeCancellation(request, package);
        wrongType.requests->front().requestType =
            SremRequestType::PriorityRequest;
        bool suppressed = true;
        const bool removed = SsemCorrelation::ApplyCancellation(
            wrongType,
            wrongType.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_REQUIRES_CANCELLATION_REQUEST_TYPE",
            !removed && !suppressed &&
                response.statuses.size() == 1);
    }
    {
        auto response = MakeResponse(request, package);
        const auto cancellationB =
            MakeCancellation(request, MakeRequestPackage(8));
        bool suppressed = true;
        const bool removed = SsemCorrelation::ApplyCancellation(
            cancellationB,
            cancellationB.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_OTHER_REQUEST_ID_DOES_NOT_MUTATE",
            !removed && !suppressed &&
                response.statuses.size() == 1 &&
                response.statuses.front().packages.size() == 1);
    }
    {
        auto wrappedRequest = MakeRequest();
        wrappedRequest.sequenceNumber = 127;
        const auto wrappedPackage = wrappedRequest.requests->front();
        auto response = MakeResponse(
            wrappedRequest,
            wrappedPackage,
            SsemResponseStatus::Granted);
        const auto wrappedCancellation =
            MakeCancellation(wrappedRequest, wrappedPackage);
        bool suppressed = false;
        const bool removed = SsemCorrelation::ApplyCancellation(
            wrappedCancellation,
            wrappedCancellation.requests->front(),
            response,
            suppressed);
        Check(
            "CANCEL_HANDLES_SEQUENCE_WRAP_127_TO_0",
            wrappedCancellation.sequenceNumber.has_value() &&
                *wrappedCancellation.sequenceNumber == 0 &&
                removed && suppressed && response.statuses.empty());
    }
}

} // namespace

int main()
{
    static_assert(
        static_cast<std::uint8_t>(SsemResponseStatus::ReserviceLocked) ==
            7,
        "SSEM enum must not define a synthetic cancelled status");

    TestHeaderCardinalityIdsLanesTimeDurationEnum();
    TestSspNegativeMatrix();
    TestReplayConcurrencyAndMultiIntersectionAtomic();
    TestCorrelationLaneDurationCancel();

    std::cout << "SSEM_ROBUSTNESS_DIRECT="
              << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}
"""

# Each category is backed by observable negative assertions from direct C++
# checks or existing SSEM/security tests. A test file is executed at most once;
# all required markers must appear in its output.
TEST_MATRIX = {
    "header": [
        (
            "Green/SSEM/test_ssem_uper_codec.py",
            (
                "SSEM_UPER_TRUNCATED_REJECTED",
                "SSEM_UPER_CODEC=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "MISSING_SSM_SEQUENCE_REJECTED",
                "STATION_ID_ZERO_REJECTED",
                "MISSING_REQUESTER_REJECTED",
                "SSEM_SEMANTIC_VALIDATION=PASS",
            ),
        ),
    ],
    "cardinality": [
        (
            "Green/SSEM/test_ssem_timing_policy.py",
            (
                "cardinality_1x1_sent_without_omissions",
                "cardinality_32x32_sent_without_omissions",
                "cardinality_32_responses_caps_33_and_reports_omission",
                "cardinality_32_intersections_caps_33_and_reports_omission",
                "SSEM_TIMING_POLICY=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "EMPTY_STATUS_LIST_REJECTED",
                "EMPTY_PACKAGES_REJECTED",
                "TOO_MANY_STATUSES_REJECTED",
                "TOO_MANY_PACKAGES_REJECTED",
                "BOUNDARY_IDS_LANES_AND_DURATION_ACCEPTED",
            ),
        ),
    ],
    "ids": [
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "STATION_ID_ZERO_REJECTED",
                "MISSING_SSM_SEQUENCE_REJECTED",
                "SSM_SEQUENCE_128_REJECTED",
                "STATUS_SEQUENCE_128_REJECTED",
                "REQUESTER_STATION_ZERO_REJECTED",
                "REQUESTER_SEQUENCE_128_REJECTED",
                "BOUNDARY_IDS_LANES_AND_DURATION_ACCEPTED",
            ),
        ),
        (
            "Green/SSEM/test_ssem_request_registry.py",
            (
                "SAME_REQUEST_ID_OTHER_REQUESTOR_IS_DISTINCT",
                "SAME_STATION_OTHER_REQUEST_ID_IS_DISTINCT",
                "SEQUENCE_WRAP_127_TO_0_IS_NEWER",
                "SEQUENCE_126_AFTER_0_IS_STALE",
                "NEW_ACTION_CANNOT_REUSE_ACTIVE_KEY",
                "SSEM_REQUEST_REGISTRY=PASS",
            ),
        ),
    ],
    "lanes": [
        (
            "Green/SSEM/test_ssem_srem_correlation.py",
            (
                "SSEM_INBOUND_LANE_MISMATCH_REJECTED",
                "SSEM_OUTBOUND_LANE_MISMATCH_REJECTED",
                "SSEM_OUTBOUND_LANE_MISSING_REJECTED",
                "SSEM_UNEXPECTED_OUTBOUND_LANE_REJECTED",
                "SSEM_SREM_CORRELATION=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_spatem_consistency.py",
            (
                "LANE_ID_IS_NOT_USED_AS_SIGNAL_GROUP",
                "INBOUND_LANE_WITHOUT_MAPPING_REJECTED",
                "OUTBOUND_LANE_WITHOUT_MAPPING_REJECTED",
                "MAPPED_SIGNAL_GROUP_MUST_EXIST_IN_SPATEM",
                "SSEM_SPATEM_CONSISTENCY=PASS",
            ),
        ),
        (
            "Red/SSEM/test_ssem_sumo_e2e.py",
            (
                "SUMO_EXPLICIT_MAP_LANES_2_10_TO_GROUPS_17_23",
                "SUMO_UNKNOWN_LANE_BLOCKS_GRANT",
                "SUMO_UNKNOWN_LINK_DIAGNOSED",
                "SSEM_SUMO_E2E=PASS",
            ),
        ),
    ],
    "time": [
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "INVALID_TIMESTAMP_MINUTE_REJECTED",
                "INVALID_TIMESTAMP_DSECOND_REJECTED",
                "INVALID_ESTIMATED_ARRIVAL_MINUTE_REJECTED",
                "INVALID_ESTIMATED_ARRIVAL_DSECOND_REJECTED",
                "SSEM_AT_MAXIMUM_AGE_ACCEPTED",
                "SSEM_AT_MAXIMUM_FUTURE_SKEW_ACCEPTED",
            ),
        ),
        (
            "Green/SSEM/test_ssem_spatem_consistency.py",
            (
                "STALE_SSEM_TIMESTAMP_REJECTED",
                "FUTURE_SSEM_TIMESTAMP_REJECTED",
                "STALE_SPATEM_TIMESTAMP_REJECTED",
                "FUTURE_SPATEM_TIMESTAMP_REJECTED",
                "INVALID_SSEM_TIMESTAMP_REJECTED",
            ),
        ),
    ],
    "duration": [
        (
            "Green/SSEM/test_ssem_srem_correlation.py",
            (
                "SSEM_LONGER_DURATION_REJECTED",
                "SSEM_SHORTER_DURATION_ACCEPTED",
                "SSEM_MISSING_RESPONSE_DURATION_ACCEPTED",
                "SSEM_SREM_CORRELATION=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "BOUNDARY_IDS_LANES_AND_DURATION_ACCEPTED",
                "SSEM_SEMANTIC_VALIDATION=PASS",
            ),
        ),
    ],
    "enum": [
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "ALL_SUPPORTED_STATUSES_1_TO_7_ACCEPTED",
                "UNKNOWN_STATUS_0_REJECTED",
                "EXTENSIBLE_STATUS_8_REJECTED",
                "EXTENSIBLE_STATUS_255_REJECTED",
                "UNKNOWN_STATUS_PIPELINE_REJECTED",
            ),
        ),
        (
            "Green/SSEM/test_ssem_srem_correlation.py",
            (
                "SSEM_UNKNOWN_STATUS_REJECTED",
                "SSEM_EXTENSION_STATUS_REJECTED",
                "SSEM_PROCESSING_IS_NOT_GRANTED",
                "SSEM_GRANTED_ACCEPTED",
            ),
        ),
    ],
    "ssp": [
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "SSP_01_ALLOWED",
                "SSP_EMPTY_REJECTED",
                "SSP_00_REJECTED",
                "SSP_02_REJECTED",
                "SSP_0100_REJECTED",
                "SSP_SREM_V3_REJECTED",
                "MISSING_AUTHENTICATED_SSP_REJECTED",
                "SSP_0_PIPELINE_REJECTED",
                "SSP_2_PIPELINE_REJECTED",
            ),
        ),
    ],
    "certificate": [
        (
            "Red/Security/test_ssem_v3_security_contract.py",
            (
                "test_aid_637_is_classified",
                "test_verifier_has_dedicated_ssem_profile",
            ),
        ),
        (
            "Red/Security/test_v3_pki_issuer.py",
            (
                "test_vehicle_ssem_profile",
                "test_vehicle_ssem_execute_issues_aid_637_with_ssp_01",
            ),
        ),
        (
            "Red/Security/test_ssem_v3_rx_e2e_runtime.py",
            (
                "SSEM_V3_VERIFICATION_SUCCESS",
                "SSEM_V3_EVIDENCE_PUBLISHED",
                "SSEM_AUTHENTICATED_SSP_01",
                "SSEM_V3_RX_E2E=PASS",
            ),
        ),
        (
            "Red/Security/test_srem_v3_sign_verify_runtime.py",
            (
                "SREM_WRONG_TRUST_ANCHOR_REJECTED=PASS",
                "SREM_ONLY_CAM_REJECTED=PASS",
                "VEHICLE_PROFILE_REJECTS_SREM_AID=PASS",
            ),
        ),
    ],
    "signature": [
        (
            "Red/SSEM/test_ssem_synthetic_e2e.py",
            (
                "SSEM_PROCESSING_SIGNED_AID_637",
                "SSEM_PROCESSING_RX_SECURITY_VERIFIED_AID_637",
                "SSEM_GRANTED_SIGNED_AID_637",
                "SSEM_GRANTED_RX_SECURITY_VERIFIED_AID_637",
                "SSEM_SYNTHETIC_E2E_SECURITY=PASS",
            ),
        ),
        (
            "Red/Security/test_ssem_v3_rx_e2e_runtime.py",
            (
                "SSEM_V3_SIGNING",
                "SSEM_V3_ENVELOPE_AID_637",
                "SSEM_V3_PAYLOAD_BYTE_EXACT",
            ),
        ),
        (
            "Red/Security/test_srem_v3_sign_verify_runtime.py",
            (
                "SREM_TAMPER_REJECTED=PASS",
                "SREM_TAMPER_FAILURE_EVIDENCE_CLEARED=PASS",
            ),
        ),
    ],
    "crl": [
        (
            "Red/Security/test_v3_crl_manager.py",
            (
                "test_expiry_recovery_invalid_replacement_and_scheduling",
                "Ran 1 test",
                "OK",
            ),
        ),
        (
            "Red/Security/test_v3_crl_service_wiring.py",
            (
                "test_dispatcher_forwards_each_domain_path_to_its_verifier",
                "test_every_profile_checks_crl_before_application_verification",
                "test_vehicle_profile_requires_pki_and_crl_as_a_pair",
                "test_lookup_lifetime_outlasts_validator",
            ),
        ),
    ],
    "replay": [
        (
            "Green/SSEM/test_ssem_replay_protection.py",
            (
                "REPEATED_MESSAGE_IS_DUPLICATE",
                "REPEATED_MESSAGE_DOES_NOT_MUTATE_STATE",
                "INTERSECTION_SAME_SEQUENCE_CHANGED_FINGERPRINT_CONFLICT",
                "INTERSECTION_OLDER_SEQUENCE_OUT_OF_ORDER",
                "SEQUENCE_127_TO_0_ACCEPTED_AT_BOTH_LEVELS",
                "SEQUENCE_0_TO_127_OUT_OF_ORDER",
                "SEQUENCE_DISTANCE_63_ACCEPTED",
                "SEQUENCE_DISTANCE_64_REJECTED_WITHOUT_MUTATION",
                "CONFLICT_BEATS_OUT_OF_ORDER",
                "CONFLICT_BEATS_DUPLICATE",
                "OUT_OF_ORDER_BEATS_DUPLICATE",
                "SSEM_REPLAY=PASS",
            ),
        ),
    ],
    "stale": [
        (
            "Green/SSEM/test_ssem_semantic_validation.py",
            (
                "STALE_SSEM_REJECTED",
                "FUTURE_SSEM_REJECTED",
                "MISSING_RX_ITS_TIME_REJECTED",
                "SSEM_AT_MAXIMUM_AGE_ACCEPTED",
                "SSEM_AT_MAXIMUM_FUTURE_SKEW_ACCEPTED",
                "SSEM_SEMANTIC_VALIDATION=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_spatem_consistency.py",
            (
                "STALE_SSEM_TIMESTAMP_REJECTED",
                "FUTURE_SSEM_TIMESTAMP_REJECTED",
                "STALE_SPATEM_TIMESTAMP_REJECTED",
                "FUTURE_SPATEM_TIMESTAMP_REJECTED",
            ),
        ),
        (
            "Red/SSEM/test_ssem_sumo_e2e.py",
            (
                "SUMO_STALE_SNAPSHOT_BLOCKS_GRANT",
                "SUMO_STALE_PDU_PROCESSING_NOT_GRANTED",
                "SUMO_REVISION_MISMATCH_BLOCKS_GRANT",
                "SSEM_SUMO_E2E=PASS",
            ),
        ),
    ],
    "cancel": [
        (
            "Green/SSEM/test_ssem_srem_correlation.py",
            (
                "SSEM_CANCEL_REMOVES_ONLY_MATCHED_PACKAGE",
                "SSEM_CANCEL_HANDLES_SEQUENCE_WRAP",
                "SSEM_CANCEL_LAST_PACKAGE_SUPPRESSES_EMPTY_SSEM",
                "SSEM_CANCEL_OMITS_EMPTY_INTERSECTION",
                "SSEM_CANCEL_WRONG_SEQUENCE_DOES_NOT_MUTATE",
                "SSEM_CANCEL_REQUIRES_CANCELLATION_REQUEST_TYPE",
                "SSEM_CANCEL_OTHER_REQUEST_ID_DOES_NOT_MUTATE",
                "SSEM_EMPTY_SSEM_IS_SUPPRESSED",
            ),
        ),
        (
            "Green/SSEM/test_ssem_request_registry.py",
            (
                "ADAPTER_CANCELLATION_REMOVES_REQUEST",
                "CANCELLATION_SAME_SEQUENCE_CONFLICTS",
                "CANCELLATION_WITH_HIGHER_SEQUENCE_REMOVES_KEY",
                "STALE_CANCELLATION_IS_IGNORED",
                "CANCELLATION_UNKNOWN_KEY_REJECTED",
                "SSEM_REQUEST_REGISTRY=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_synthetic_controller.py",
            (
                "synthetic_cancel_no_cancelled_enum",
                "synthetic_cancel_suppresses_empty_ssem",
                "SSEM_SYNTHETIC_CONTROLLER=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_sequence_numbers.py",
            (
                "cancel_last_request_suppresses_ssem",
                "cancel_keeps_only_remaining_intersection",
                "cancel_increments_message_sequence_only_for_changed_intersection",
                "SSEM_SEQUENCE_NUMBERS=PASS",
            ),
        ),
    ],
    "concurrency": [
        (
            "Green/SSEM/test_ssem_synthetic_controller.py",
            (
                "competition_bus_initial_processing",
                "competition_ambulance_granted",
                "competition_bus_watches_other_traffic",
                "competition_cancel_restores_bus_grant",
                "competition_priority_resolution_deterministic",
                "synthetic_decisions_reproducible_and_order_stable",
            ),
        ),
        (
            "Green/SSEM/test_ssem_request_registry.py",
            (
                "SAME_REQUEST_ID_OTHER_REQUESTOR_IS_DISTINCT",
                "SAME_STATION_OTHER_REQUEST_ID_IS_DISTINCT",
                "CONFLICT_DOES_NOT_MUTATE_STATE",
                "ADAPTER_AGGREGATE_REJECTS_CONFLICT",
                "INVALID_COMMANDS_DID_NOT_MUTATE",
            ),
        ),
    ],
    "multi_intersection_atomic": [
        (
            "Green/SSEM/test_ssem_replay_protection.py",
            (
                "MULTI_INTERSECTION_ACCEPTED_CREATES_ALL_ENTRIES",
                "MIXED_DUPLICATE_AND_NEW_IS_ATOMIC",
                "MIXED_OUT_OF_ORDER_AND_NEW_IS_ATOMIC",
                "MIXED_CONFLICT_AND_NEW_IS_ATOMIC",
                "DUPLICATE_INTERSECTION_IDENTITY_IN_MESSAGE_INVALID",
                "INVALID_MESSAGE_DOES_NOT_MUTATE_EXISTING_REPLAY",
                "SSEM_REPLAY=PASS",
            ),
        ),
        (
            "Green/SSEM/test_ssem_sequence_numbers.py",
            (
                "multi_initial_sent",
                "multi_update_sent",
                "multi_has_two_statuses",
                "multi_changed_intersection_increments_sequence",
                "multi_untouched_intersection_keeps_sequence",
                "multi_update_increments_message_sequence",
                "multi_changed_request_sequence_echoed",
                "multi_untouched_request_sequence_preserved",
            ),
        ),
    ],
}


def vanetza_root(root: Path) -> Path:
    configured = os.environ.get("V2X_VANETZA_ROOT")
    if configured:
        return Path(configured).expanduser().resolve()

    for cache in (
        root / "cmake-cache" / "CMakeCache.txt",
        root / "build" / "CMakeCache.txt",
    ):
        if cache.is_file():
            match = re.search(
                r"^V2X_VANETZA_ROOT:[^=]+=(.*)$",
                cache.read_text(errors="replace"),
                re.MULTILINE,
            )
            if match:
                return Path(match.group(1).strip()).expanduser().resolve()

    return (Path.home() / "opt" / "vanetza-cpm-gcc11").resolve()


class TestSsemRobustnessMatrix(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.compiler = shutil.which("g++-11") or shutil.which("g++")
        cls.env = os.environ.copy()
        cls.env["PYTHONDONTWRITEBYTECODE"] = "1"

    def test_direct_negative_matrix(self):
        self.assertIsNotNone(self.compiler, "g++ not found")
        vanetza = vanetza_root(ROOT)

        with tempfile.TemporaryDirectory(
            prefix="ssem-robustness-"
        ) as temporary:
            temporary = Path(temporary)
            source = temporary / "test_ssem_robustness_matrix.cc"
            binary = temporary / "test_ssem_robustness_matrix"
            source.write_text(DIRECT_SOURCE)

            command = [
                self.compiler,
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-pthread",
            ]
            for directory in (
                ROOT / "scratch",
                ROOT / "build/include",
                ROOT / "cmake-cache/include",
                vanetza / "include",
                vanetza / "include" / "vanetza",
            ):
                if directory.is_dir():
                    command.append(f"-I{directory}")
            command.extend([
                str(source),
                str(
                    INTEGRATION
                    / "ssem/security/ssem_ssp_validator.cc"
                ),
                str(
                    INTEGRATION
                    / "ssem/replay/ssem_replay_protection.cc"
                ),
                str(
                    INTEGRATION
                    / "ssem/consistency/ssem_spatem_consistency.cc"
                ),
                str(
                    INTEGRATION
                    / "context/its_time/its_time_converter.cc"
                ),
                str(
                    INTEGRATION
                    / "context/its_time/its_start_time_parser.cc"
                ),
            ])
            if (vanetza / "lib").is_dir():
                command.extend([
                    f"-L{vanetza / 'lib'}",
                    f"-Wl,-rpath,{vanetza / 'lib'}",
                ])
            command.extend([
                "-lvanetza_common",
                "-o",
                str(binary),
            ])
            build = subprocess.run(
                command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=180,
            )
            self.assertEqual(
                build.returncode,
                0,
                "SSEM_ROBUSTNESS_BUILD=FAIL\n"
                f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}",
            )

            run = subprocess.run(
                [str(binary)],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=60,
            )
            print(run.stdout, end="")
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn(
                "SSEM_ROBUSTNESS_DIRECT=PASS", run.stdout
            )

    def test_category_matrix(self):
        outputs = {}
        for category, entries in TEST_MATRIX.items():
            for relative_test, markers in entries:
                output = outputs.get(relative_test)
                if output is None:
                    test_path = ROOT / "scratch/test" / relative_test
                    self.assertTrue(
                        test_path.is_file(),
                        f"Robustness source test missing: {relative_test}",
                    )
                    run = subprocess.run(
                        [sys.executable, str(test_path)],
                        cwd=ROOT,
                        env=self.env,
                        capture_output=True,
                        text=True,
                        check=False,
                        timeout=600,
                    )
                    output = run.stdout + run.stderr
                    outputs[relative_test] = output
                    self.assertEqual(
                        run.returncode,
                        0,
                        f"{category}: {relative_test} failed\n{output}",
                    )

                for marker in markers:
                    self.assertIn(
                        marker,
                        output,
                        f"{category}: missing marker {marker} in "
                        f"{relative_test}",
                    )

            print(
                f"SSEM_ROBUSTNESS_CASE_{category.upper()}=PASS",
                flush=True,
            )

        self.assertEqual(
            set(TEST_MATRIX),
            {
                "header",
                "cardinality",
                "ids",
                "lanes",
                "time",
                "duration",
                "enum",
                "ssp",
                "certificate",
                "signature",
                "crl",
                "replay",
                "stale",
                "cancel",
                "concurrency",
                "multi_intersection_atomic",
            },
        )
        print(f"SSEM_ROBUSTNESS_CATEGORIES={len(TEST_MATRIX)}")
        print("SSEM_ROBUSTNESS_MATRIX=PASS")


if __name__ == "__main__":
    unittest.main(verbosity=2)
