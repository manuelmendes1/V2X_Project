#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/ssem/adapter/ssem_srem_adapter.h"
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

SsemRequestCommand MakeCommand(
    std::uint32_t stationId = 4711,
    std::uint8_t requestId = 7,
    std::uint8_t sequence = 5,
    SsemRequestAction action = SsemRequestAction::New,
    std::uint16_t role = 10,
    std::uint8_t inboundLane = 2,
    std::optional<std::uint8_t> outboundLane = 10)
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
    command.requestedDurationMs = 5000;
    command.requestTimestamp = SsemUtcTime{10000, 30000};
    command.requesterCertificateIdHex = "cert-4711";
    return command;
}

SsemReceiveMetadata MakeMetadata(
    std::uint64_t receivedAtUs = 1000000,
    std::uint32_t senderStationId = 4711)
{
    SsemReceiveMetadata metadata{};
    metadata.receivedAtSimUs = receivedAtUs;
    metadata.senderStationId = senderStationId;
    metadata.senderNodeId = 3;
    return metadata;
}

SremMessage MakeSrem(
    std::uint32_t stationId = 4711,
    std::uint8_t sequence = 5,
    SremRequestType type = SremRequestType::PriorityRequest,
    std::uint8_t requestId = 7,
    std::uint16_t role = 10,
    std::uint8_t inboundLane = 2,
    std::optional<std::uint8_t> outboundLane = 10,
    std::uint32_t minute = 10000,
    std::uint16_t second = 30000)
{
    SremRequestPackage package;
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = requestId;
    package.requestType = type;
    package.inbound.lane = inboundLane;
    if (outboundLane)
    {
        package.outbound = SremLaneAccess{*outboundLane};
    }
    package.estimatedArrival = SremUtcTime{10010, 5000};
    package.durationMs = 5000;

    SremMessage message{};
    message.timestamp = SremUtcTime{minute, second};
    message.sequenceNumber = sequence;
    message.requestor.stationId = stationId;
    message.requestor.role = role;
    message.requests = std::vector<SremRequestPackage>{package};
    return message;
}

SremReceiveMetadata MakeSremMetadata(
    std::uint64_t receivedAtUs = 1000000,
    std::uint32_t senderStationId = 4711)
{
    SremReceiveMetadata metadata{};
    metadata.receivedAtSimUs = receivedAtUs;
    metadata.senderStationId = senderStationId;
    metadata.senderNodeId = 3;
    metadata.securityVerified = true;
    metadata.itsAid = 140;
    metadata.btpDestinationPort = 2007;
    metadata.verifiedSsp = {3, 0x80, 0, 0, 0, 0, 0};
    metadata.verifiedCertificateIdHex = "cert-4711";
    return metadata;
}

void TestKeyIsolationRetryConflictAndUpdate()
{
    SsemTimingPolicy policy;
    policy.requestTtl = std::chrono::milliseconds(30000);
    SsemRequestRegistry registry(policy);

    const auto metadata = MakeMetadata(1000000, 4711);

    auto newVerdict = registry.Upsert(MakeCommand(), metadata);
    Check(
        "NEW_REQUEST_ACCEPTED_CHANGED",
        newVerdict.accepted && newVerdict.changed &&
        newVerdict.reason == "new_request");

    auto snapshot = registry.Snapshot();
    Check(
        "NEW_REQUEST_SNAPSHOT_RECORD",
        snapshot.size() == 1 &&
        snapshot[0].command.key.requesterStationId == 4711 &&
        snapshot[0].command.key.requestId == 7 &&
        snapshot[0].command.key.intersectionId == 42 &&
        snapshot[0].command.key.region == std::optional<std::uint16_t>{1} &&
        snapshot[0].command.requestSequence == 5 &&
        snapshot[0].command.role == 10 &&
        snapshot[0].command.inbound.lane == 2 &&
        snapshot[0].command.outbound &&
        snapshot[0].command.outbound->lane == 10 &&
        snapshot[0].status == SsemResponseStatus::Requested &&
        snapshot[0].lastChangedAtSimUs == 1000000 &&
        snapshot[0].lastSeenAtSimUs == 1000000);

    // Two requestors may use the same requestId without colliding.
    auto otherRequestor = registry.Upsert(
        MakeCommand(4712, 7, 5), MakeMetadata(1000000, 4712));
    Check(
        "SAME_REQUEST_ID_OTHER_REQUESTOR_IS_DISTINCT",
        otherRequestor.accepted && otherRequestor.changed &&
        otherRequestor.reason == "new_request" &&
        registry.Snapshot().size() == 2);

    // Same station can use another requestId.
    auto otherRequestId = registry.Upsert(
        MakeCommand(4711, 8, 5), metadata);
    Check(
        "SAME_STATION_OTHER_REQUEST_ID_IS_DISTINCT",
        otherRequestId.accepted && otherRequestId.changed &&
        registry.Snapshot().size() == 3);

    // Retry with a new SREM timestamp is still the same content.
    auto retry = MakeCommand();
    retry.requestTimestamp = SsemUtcTime{10000, 31000};
    auto retryVerdict = registry.Upsert(retry, MakeMetadata(1200000, 4711));
    Check(
        "RETRY_SAME_SEQUENCE_AND_CONTENT_IS_DUPLICATE",
        retryVerdict.accepted && !retryVerdict.changed &&
        retryVerdict.reason == "duplicate_request");

    auto afterRetry = registry.Snapshot();
    bool retryRecordKeptOriginal = false;
    for (const auto& record : afterRetry)
    {
        if (record.command.key.requesterStationId == 4711 &&
            record.command.key.requestId == 7)
        {
            retryRecordKeptOriginal =
                record.lastChangedAtSimUs == 1000000 &&
                record.lastSeenAtSimUs == 1200000 &&
                record.command.requestTimestamp.dSecond == 30000;
        }
    }
    Check(
        "RETRY_UPDATES_LAST_SEEN_WITHOUT_CHANGING_CONTENT",
        retryRecordKeptOriginal);

    // Same key and sequence with different content is a conflict.
    auto conflict = MakeCommand(
        4711, 7, 5, SsemRequestAction::New, 10, 3, 10);
    auto conflictVerdict = registry.Upsert(conflict, MakeMetadata(1300000, 4711));
    Check(
        "SAME_SEQUENCE_DIFFERENT_CONTENT_CONFLICTS",
        !conflictVerdict.accepted && !conflictVerdict.changed &&
        conflictVerdict.reason == "srem_sequence_conflict");

    bool conflictDidNotMutate = false;
    for (const auto& record : registry.Snapshot())
    {
        if (record.command.key.requesterStationId == 4711 &&
            record.command.key.requestId == 7)
        {
            conflictDidNotMutate =
                record.command.inbound.lane == 2 &&
                record.lastSeenAtSimUs == 1200000;
        }
    }
    Check("CONFLICT_DOES_NOT_MUTATE_STATE", conflictDidNotMutate);

    // Older sequence is ignored without rollback.
    auto stale = MakeCommand(
        4711, 7, 4, SsemRequestAction::Update, 10, 4, 10);
    auto staleVerdict = registry.Upsert(stale, MakeMetadata(1400000, 4711));
    Check(
        "OLDER_SEQUENCE_IS_IGNORED",
        !staleVerdict.accepted && !staleVerdict.changed &&
        staleVerdict.reason == "stale_request_sequence");

    // New action cannot reuse an active key with a higher sequence.
    auto reuse = MakeCommand(
        4711, 7, 6, SsemRequestAction::New, 10, 3, 10);
    auto reuseVerdict = registry.Upsert(reuse, MakeMetadata(1500000, 4711));
    Check(
        "NEW_ACTION_CANNOT_REUSE_ACTIVE_KEY",
        !reuseVerdict.accepted && !reuseVerdict.changed &&
        reuseVerdict.reason == "request_key_in_use");

    // Explicit update replaces content and marks state changed.
    auto update = MakeCommand(
        4711, 7, 6, SsemRequestAction::Update, 11, 3, 11);
    update.requestedDurationMs = 6000;
    auto updateVerdict = registry.Upsert(update, MakeMetadata(1600000, 4711));
    Check(
        "UPDATE_WITH_HIGHER_SEQUENCE_REPLACES_RECORD",
        updateVerdict.accepted && updateVerdict.changed &&
        updateVerdict.reason == "request_updated");

    bool updateApplied = false;
    for (const auto& record : registry.Snapshot())
    {
        if (record.command.key.requesterStationId == 4711 &&
            record.command.key.requestId == 7)
        {
            updateApplied =
                record.command.requestSequence == 6 &&
                record.command.role == 11 &&
                record.command.inbound.lane == 3 &&
                record.command.outbound &&
                record.command.outbound->lane == 11 &&
                record.command.requestedDurationMs == 6000 &&
                record.status == SsemResponseStatus::Requested &&
                record.lastChangedAtSimUs == 1600000 &&
                record.lastSeenAtSimUs == 1600000;
        }
    }
    Check("UPDATE_CONTENT_AND_TIMESTAMPS_APPLIED", updateApplied);

    auto updateRetry = update;
    updateRetry.requestTimestamp = SsemUtcTime{10000, 32000};
    auto updateRetryVerdict = registry.Upsert(
        updateRetry, MakeMetadata(1700000, 4711));
    Check(
        "UPDATE_RETRY_IS_DUPLICATE",
        updateRetryVerdict.accepted && !updateRetryVerdict.changed &&
        updateRetryVerdict.reason == "duplicate_request");

    auto updateConflict = MakeCommand(
        4711, 7, 6, SsemRequestAction::Update, 11, 4, 11);
    auto updateConflictVerdict = registry.Upsert(
        updateConflict, MakeMetadata(1800000, 4711));
    Check(
        "UPDATE_SAME_SEQUENCE_DIFFERENT_CONTENT_CONFLICTS",
        !updateConflictVerdict.accepted &&
        updateConflictVerdict.reason == "srem_sequence_conflict");

    auto updateStale = MakeCommand(
        4711, 7, 5, SsemRequestAction::Update, 10, 2, 10);
    auto updateStaleVerdict = registry.Upsert(
        updateStale, MakeMetadata(1900000, 4711));
    Check(
        "UPDATE_OLDER_SEQUENCE_IS_IGNORED",
        !updateStaleVerdict.accepted &&
        updateStaleVerdict.reason == "stale_request_sequence");
}

void TestCancellationExpiryAndWrap()
{
    SsemTimingPolicy policy;
    policy.requestTtl = std::chrono::milliseconds(1000);
    SsemRequestRegistry registry(policy);

    registry.Upsert(MakeCommand(4711, 7, 5), MakeMetadata(1000000, 4711));
    registry.Upsert(MakeCommand(4712, 7, 5), MakeMetadata(1000000, 4712));

    // Cancellation with an older sequence is ignored.
    auto staleCancel = MakeCommand(
        4711, 7, 4, SsemRequestAction::Cancellation, 10, 2, 10);
    auto staleCancelVerdict = registry.Upsert(
        staleCancel, MakeMetadata(1050000, 4711));
    Check(
        "STALE_CANCELLATION_IS_IGNORED",
        !staleCancelVerdict.accepted &&
        staleCancelVerdict.reason == "stale_request_sequence" &&
        registry.Snapshot().size() == 2);

    // Cancellation with same sequence conflicts with the active request.
    auto sameSeqCancel = MakeCommand(
        4711, 7, 5, SsemRequestAction::Cancellation, 10, 2, 10);
    auto sameSeqCancelVerdict = registry.Upsert(
        sameSeqCancel, MakeMetadata(1060000, 4711));
    Check(
        "CANCELLATION_SAME_SEQUENCE_CONFLICTS",
        !sameSeqCancelVerdict.accepted &&
        sameSeqCancelVerdict.reason == "srem_sequence_conflict" &&
        registry.Snapshot().size() == 2);

    // Cancellation with a higher sequence removes only the matching key.
    auto cancel = MakeCommand(
        4711, 7, 6, SsemRequestAction::Cancellation, 10, 2, 10);
    auto cancelVerdict = registry.Upsert(cancel, MakeMetadata(1100000, 4711));
    Check(
        "CANCELLATION_WITH_HIGHER_SEQUENCE_REMOVES_KEY",
        cancelVerdict.accepted && cancelVerdict.changed &&
        cancelVerdict.reason == "request_cancelled");
    auto afterCancel = registry.Snapshot();
    Check(
        "CANCELLATION_KEEPS_OTHER_REQUESTOR",
        afterCancel.size() == 1 &&
        afterCancel[0].command.key.requesterStationId == 4712);

    // Cancelling an unknown key is rejected.
    auto unknownCancel = MakeCommand(
        4711, 7, 7, SsemRequestAction::Cancellation, 10, 2, 10);
    auto unknownCancelVerdict = registry.Upsert(
        unknownCancel, MakeMetadata(1110000, 4711));
    Check(
        "CANCELLATION_UNKNOWN_KEY_REJECTED",
        !unknownCancelVerdict.accepted &&
        unknownCancelVerdict.reason == "unknown_request");

    // The remaining record is still alive before TTL...
    registry.Tick(std::chrono::microseconds{1999999});
    Check("RECORD_ALIVE_BEFORE_TTL", registry.Snapshot().size() == 1);

    // ...and expires at lastSeen + TTL.
    registry.Tick(std::chrono::microseconds{2000000});
    Check("RECORD_EXPIRES_AT_TTL", registry.Snapshot().empty());

    // A retry refreshes lastSeen and postpones expiry.
    registry.Upsert(MakeCommand(4711, 7, 5), MakeMetadata(3000000, 4711));
    auto retry = MakeCommand(4711, 7, 5);
    retry.requestTimestamp = SsemUtcTime{10000, 31000};
    registry.Upsert(retry, MakeMetadata(3400000, 4711));
    registry.Tick(std::chrono::microseconds{4200000});
    Check("RETRY_REFRESHES_EXPIRY", registry.Snapshot().size() == 1);
    registry.Tick(std::chrono::microseconds{4400000});
    Check("REFRESHED_RECORD_EXPIRES_AFTER_RETRY_TTL",
          registry.Snapshot().empty());

    // Wrap 127 -> 0 is newer under serial arithmetic modulo 128.
    SsemRequestRegistry wrapRegistry(policy);
    auto seq127 = MakeCommand(4711, 9, 127, SsemRequestAction::New);
    auto wrapNew = wrapRegistry.Upsert(seq127, MakeMetadata(1000000, 4711));
    auto seq0 = MakeCommand(4711, 9, 0, SsemRequestAction::Update, 12, 3, 11);
    auto wrapUpdate = wrapRegistry.Upsert(seq0, MakeMetadata(1010000, 4711));
    bool wrapApplied = false;
    for (const auto& record : wrapRegistry.Snapshot())
    {
        if (record.command.key.requesterStationId == 4711 &&
            record.command.key.requestId == 9)
        {
            wrapApplied =
                record.command.requestSequence == 0 &&
                record.command.role == 12;
        }
    }
    Check(
        "SEQUENCE_WRAP_127_TO_0_IS_NEWER",
        wrapNew.accepted && wrapUpdate.accepted &&
        wrapUpdate.changed &&
        wrapUpdate.reason == "request_updated" &&
        wrapApplied);

    // Sequence 127 -> 126 is older, not a wrap conflict.
    auto seq126 = MakeCommand(4711, 9, 126, SsemRequestAction::Update);
    auto wrapStale = wrapRegistry.Upsert(seq126, MakeMetadata(1020000, 4711));
    Check(
        "SEQUENCE_126_AFTER_0_IS_STALE",
        !wrapStale.accepted &&
        wrapStale.reason == "stale_request_sequence");
}

void TestValidationDeterminismAndInvalidInputs()
{
    SsemTimingPolicy policy;
    SsemRequestRegistry registry(policy);

    auto invalidStation = registry.Upsert(
        MakeCommand(0, 7, 5), MakeMetadata(1000000, 0));
    Check(
        "INVALID_REQUESTOR_STATION_REJECTED",
        !invalidStation.accepted &&
        invalidStation.reason == "invalid_request_command");

    auto invalidSequence = MakeCommand(4711, 7, 128);
    auto invalidSequenceVerdict = registry.Upsert(
        invalidSequence, MakeMetadata(1000000, 4711));
    Check(
        "OUT_OF_RANGE_REQUEST_SEQUENCE_REJECTED",
        !invalidSequenceVerdict.accepted &&
        invalidSequenceVerdict.reason == "invalid_request_command");

    auto invalidTimestamp = MakeCommand(4711, 7, 5);
    invalidTimestamp.requestTimestamp = SsemUtcTime{10000, 60000};
    auto invalidTimestampVerdict = registry.Upsert(
        invalidTimestamp, MakeMetadata(1000000, 4711));
    Check(
        "INVALID_REQUEST_TIMESTAMP_REJECTED",
        !invalidTimestampVerdict.accepted &&
        invalidTimestampVerdict.reason == "invalid_request_command");

    auto invalidArrival = MakeCommand(4711, 7, 5);
    invalidArrival.estimatedArrival = SsemUtcTime{527040, 0};
    auto invalidArrivalVerdict = registry.Upsert(
        invalidArrival, MakeMetadata(1000000, 4711));
    Check(
        "INVALID_ESTIMATED_ARRIVAL_REJECTED",
        !invalidArrivalVerdict.accepted &&
        invalidArrivalVerdict.reason == "invalid_request_command");

    Check(
        "INVALID_COMMANDS_DID_NOT_MUTATE",
        registry.Snapshot().empty());

    // Snapshot ordering is deterministic regardless of insertion order.
    SsemRequestRegistry ordered(policy);
    ordered.Upsert(MakeCommand(4712, 8, 1), MakeMetadata(1000000, 4712));
    ordered.Upsert(MakeCommand(4711, 9, 1), MakeMetadata(1000000, 4711));
    ordered.Upsert(MakeCommand(4711, 7, 1), MakeMetadata(1000000, 4711));
    auto keys = MakeCommand(4712, 8, 1);
    keys.key.region = std::nullopt;
    ordered.Upsert(keys, MakeMetadata(1000000, 4712));

    const auto snapshot = ordered.Snapshot();
    Check(
        "SNAPSHOT_ORDER_IS_DETERMINISTIC",
        snapshot.size() == 4 &&
        !snapshot[0].command.key.region.has_value() &&
        snapshot[1].command.key.requestId == 7 &&
        snapshot[2].command.key.requestId == 9 &&
        snapshot[3].command.key.requestId == 8);

    // Update and cancellation for a missing key are rejected.
    auto unknownUpdate = ordered.Upsert(
        MakeCommand(9999, 1, 5, SsemRequestAction::Update),
        MakeMetadata(1000000, 9999));
    Check(
        "UNKNOWN_UPDATE_REJECTED",
        !unknownUpdate.accepted &&
        unknownUpdate.reason == "unknown_request");
}

void TestSremAdapterDefenseInDepth()
{
    SsemTimingPolicy policy;
    SsemRequestRegistry registry(policy);
    SsemSremAdapter adapter(registry);

    const auto validMetadata = MakeSremMetadata();

    auto invalidSrem = MakeSrem();
    invalidSrem.requests.reset();
    auto invalidVerdict = adapter.Submit(invalidSrem, validMetadata);
    Check(
        "ADAPTER_REJECTS_INVALID_SREM_MESSAGE",
        !invalidVerdict.accepted &&
        invalidVerdict.reason == "invalid_srem_request" &&
        registry.Snapshot().empty());

    auto unverified = validMetadata;
    unverified.securityVerified = false;
    auto unverifiedVerdict =
        adapter.Submit(MakeSrem(), unverified);
    Check(
        "ADAPTER_REJECTS_UNVERIFIED_SREM",
        !unverifiedVerdict.accepted &&
        unverifiedVerdict.reason ==
            "srem_security_verification_required" &&
        registry.Snapshot().empty());

    auto wrongAid = validMetadata;
    wrongAid.itsAid = 141;
    auto wrongAidVerdict = adapter.Submit(MakeSrem(), wrongAid);
    Check(
        "ADAPTER_REJECTS_WRONG_SREM_AID",
        !wrongAidVerdict.accepted &&
        wrongAidVerdict.reason == "srem_its_aid_mismatch");

    auto wrongPort = validMetadata;
    wrongPort.btpDestinationPort = 2008;
    auto wrongPortVerdict = adapter.Submit(MakeSrem(), wrongPort);
    Check(
        "ADAPTER_REJECTS_WRONG_SREM_BTP_PORT",
        !wrongPortVerdict.accepted &&
        wrongPortVerdict.reason == "srem_btp_port_mismatch");

    auto missingCert = validMetadata;
    missingCert.verifiedCertificateIdHex.clear();
    auto missingCertVerdict = adapter.Submit(MakeSrem(), missingCert);
    Check(
        "ADAPTER_REJECTS_MISSING_VERIFIED_CERTIFICATE",
        !missingCertVerdict.accepted &&
        missingCertVerdict.reason ==
            "srem_verified_certificate_missing");

    auto unauthorizedSsp = validMetadata;
    unauthorizedSsp.verifiedSsp = {3, 0x00, 0, 0, 0, 0, 0};
    auto sspVerdict = adapter.Submit(MakeSrem(), unauthorizedSsp);
    Check(
        "ADAPTER_REJECTS_UNAUTHORIZED_SREM_SSP",
        !sspVerdict.accepted &&
        sspVerdict.reason == "srem_requests_not_authorized" &&
        registry.Snapshot().empty());

    auto mismatchedSender = validMetadata;
    mismatchedSender.senderStationId = 9999;
    auto senderVerdict = adapter.Submit(MakeSrem(), mismatchedSender);
    Check(
        "ADAPTER_REJECTS_REQUESTOR_STATION_MISMATCH",
        !senderVerdict.accepted &&
        senderVerdict.reason == "srem_requestor_station_mismatch" &&
        registry.Snapshot().empty());

    // Valid request becomes a neutral registry command with all fields.
    auto submitVerdict = adapter.Submit(MakeSrem(), validMetadata);
    Check(
        "ADAPTER_ACCEPTS_VALID_SREM",
        submitVerdict.accepted && submitVerdict.changed &&
        submitVerdict.reason == "new_request");

    auto snapshot = registry.Snapshot();
    Check(
        "ADAPTER_MAPS_NEUTRAL_COMMAND_FIELDS",
        snapshot.size() == 1 &&
        snapshot[0].command.key.requesterStationId == 4711 &&
        snapshot[0].command.key.requestId == 7 &&
        snapshot[0].command.key.intersectionId == 42 &&
        snapshot[0].command.key.region ==
            std::optional<std::uint16_t>{1} &&
        snapshot[0].command.action == SsemRequestAction::New &&
        snapshot[0].command.requestSequence == 5 &&
        snapshot[0].command.role == 10 &&
        snapshot[0].command.inbound.lane == 2 &&
        snapshot[0].command.outbound &&
        snapshot[0].command.outbound->lane == 10 &&
        snapshot[0].command.estimatedArrival &&
        snapshot[0].command.estimatedArrival->minuteOfYear == 10010 &&
        snapshot[0].command.estimatedArrival->dSecond == 5000 &&
        snapshot[0].command.requestedDurationMs == 5000 &&
        snapshot[0].command.requestTimestamp.minuteOfYear == 10000 &&
        snapshot[0].command.requestTimestamp.dSecond == 30000 &&
        snapshot[0].command.requesterCertificateIdHex == "cert-4711" &&
        snapshot[0].lastChangedAtSimUs == 1000000 &&
        snapshot[0].lastSeenAtSimUs == 1000000);

    // Duplicate SREM retry through the adapter is accepted but unchanged.
    auto retryMessage = MakeSrem(4711, 5, SremRequestType::PriorityRequest,
                                 7, 10, 2, 10, 10000, 31000);
    auto retryVerdict = adapter.Submit(
        retryMessage, MakeSremMetadata(1100000, 4711));
    Check(
        "ADAPTER_RETRY_IS_ACCEPTED_DUPLICATE",
        retryVerdict.accepted && !retryVerdict.changed &&
        retryVerdict.reason == "duplicate_request");

    // ISremRequestConsumer boundary reflects registry acceptance.
    auto acceptedByConsumer = adapter.OnSrem(
        MakeSrem(4711, 6, SremRequestType::PriorityRequestUpdate,
                 7, 12, 3, 11),
        MakeSremMetadata(1200000, 4711));
    Check("ADAPTER_ONSREM_ACCEPTS_UPDATE", acceptedByConsumer);
    Check(
        "ADAPTER_UPDATE_MAPS_TO_UPDATE_ACTION",
        registry.Snapshot().size() == 1 &&
        registry.Snapshot()[0].command.action ==
            SsemRequestAction::Update &&
        registry.Snapshot()[0].command.requestSequence == 6 &&
        registry.Snapshot()[0].command.role == 12 &&
        registry.Snapshot()[0].command.inbound.lane == 3 &&
        registry.Snapshot()[0].command.outbound &&
        registry.Snapshot()[0].command.outbound->lane == 11);

    auto rejectedByConsumer = adapter.OnSrem(
        MakeSrem(), validMetadata);
    Check(
        "ADAPTER_ONSREM_REJECTS_STALE_SEQUENCE",
        !rejectedByConsumer);

    auto cancelAccepted = adapter.OnSrem(
        MakeSrem(4711, 7, SremRequestType::PriorityCancellation,
                 7, 12, 3, 11),
        MakeSremMetadata(1300000, 4711));
    Check(
        "ADAPTER_CANCELLATION_REMOVES_REQUEST",
        cancelAccepted && registry.Snapshot().empty());

    // One SREM with two request packages registers both keys.
    auto multiple = MakeSrem();
    auto second = multiple.requests->front();
    second.requestId = 8;
    second.inbound.lane = 4;
    second.outbound = SremLaneAccess{12};
    multiple.requests->push_back(second);
    SsemRequestRegistry multiRegistry(policy);
    SsemSremAdapter multiAdapter(multiRegistry);
    auto multiVerdict = multiAdapter.Submit(
        multiple,
        MakeSremMetadata(2000000, 4711));
    Check(
        "ADAPTER_MULTI_REQUEST_SREM_REGISTERS_ALL",
        multiVerdict.accepted && multiVerdict.changed &&
        multiRegistry.Snapshot().size() == 2);

    // Any rejected request makes the aggregate verdict reject.
    SsemRequestRegistry mixedRegistry(policy);
    SsemSremAdapter mixedAdapter(mixedRegistry);
    mixedAdapter.Submit(MakeSrem(), MakeSremMetadata(2000000, 4711));
    auto mixed = MakeSrem(4711, 5, SremRequestType::PriorityRequest,
                          7, 10, 4, 10);
    auto extra = mixed.requests->front();
    extra.requestId = 9;
    extra.inbound.lane = 5;
    mixed.requests->push_back(extra);
    auto mixedVerdict = mixedAdapter.Submit(
        mixed, MakeSremMetadata(2100000, 4711));
    Check(
        "ADAPTER_AGGREGATE_REJECTS_CONFLICT",
        !mixedVerdict.accepted &&
        mixedVerdict.reason == "srem_sequence_conflict");
}

} // namespace

int
main()
{
    TestKeyIsolationRetryConflictAndUpdate();
    TestCancellationExpiryAndWrap();
    TestValidationDeterminismAndInvalidInputs();
    TestSremAdapterDefenseInDepth();

    std::cout << "SSEM_REQUEST_REGISTRY_TESTS passed=" << passed
              << " failed=" << failed << '\n';

    if (failed != 0)
    {
        return 1;
    }

    std::cout << "SSEM_REQUEST_REGISTRY=PASS\n";
    return 0;
}
