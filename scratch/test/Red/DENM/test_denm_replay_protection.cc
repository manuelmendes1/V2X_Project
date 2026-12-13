#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/denm/replay/denm_replay_context.h"
#include "vanetza_integration/denm/replay/denm_replay_protection.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "[PASS] " : "[FAIL] ")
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

ns3::PacketContext MakeContext(
    std::uint64_t timestampUs,
    std::uint8_t payloadByte)
{
    ns3::PacketContext context{};
    context.timestamp = timestampUs;
    context.packetId = timestampUs;
    context.senderVehId = "sender";
    context.senderNodeId = 1;
    context.senderStationId = 9001;
    context.receiverVehId = "receiver";
    context.receiverNodeId = 2;
    context.receiverStationId = 9002;
    context.btpDestinationPort = 2002;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = 37;
    context.itsTimestampMs =
        static_cast<std::int64_t>(timestampUs / 1000);
    context.payload.type = ns3::PayloadType::DENM;
    context.payload.bytes = {payloadByte};
    return context;
}

DenmMessage MakeMessage(
    DenmManagementAction action,
    std::uint16_t sequenceNumber)
{
    DenmMessage message{};
    message.action = action;
    message.actionId.originatingStationId = 9001;
    message.actionId.sequenceNumber = sequenceNumber;
    message.validityDurationMs = 10000;
    return message;
}

bool RunCase(
    const char* name,
    DenmManagementAction action,
    std::uint16_t sequenceNumber,
    std::uint64_t timestampUs,
    std::uint8_t payloadByte,
    ns3::DenmReplayContext& replay,
    bool expectedAccepted,
    const char* expectedReason = nullptr)
{
    auto context = MakeContext(timestampUs, payloadByte);
    const DenmMessage message =
        MakeMessage(action, sequenceNumber);

    const bool accepted =
        ns3::DenmReplayProtection::Process(
            context,
            message,
            replay);

    bool condition = accepted == expectedAccepted;

    if (!expectedAccepted && expectedReason != nullptr)
    {
        condition =
            condition &&
            context.reason == expectedReason;
    }

    return Check(name, condition);
}

} // namespace

int main()
{
    bool ok = true;

    // Basic duplicate detection and non-terminal TTL expiry.
    {
        ns3::DenmReplayContext replay{};

        ok &= RunCase(
            "denm_new_accepted",
            DenmManagementAction::NEW,
            1,
            1000000,
            0x10,
            replay,
            true);

        ok &= RunCase(
            "denm_duplicate_rejected",
            DenmManagementAction::NEW,
            1,
            1100000,
            0x10,
            replay,
            false,
            "denm_replay_detected");

        ok &= RunCase(
            "denm_duplicate_accepted_after_ttl",
            DenmManagementAction::NEW,
            1,
            1000000 +
                ns3::DenmReplayContext::kEntryTtlUs +
                1000,
            0x10,
            replay,
            true);
    }

    // An entry expires at its exact deadline, not one tick later.
    {
        ns3::DenmReplayContext replay{};
        constexpr std::uint64_t firstArrivalUs = 1500000;

        ok &= RunCase(
            "denm_exact_ttl_first_accepted",
            DenmManagementAction::NEW,
            3,
            firstArrivalUs,
            0x30,
            replay,
            true);

        ok &= RunCase(
            "denm_duplicate_accepted_at_exact_ttl",
            DenmManagementAction::NEW,
            3,
            firstArrivalUs +
                ns3::DenmReplayContext::kEntryTtlUs,
            0x30,
            replay,
            true);
    }

    // Terminal actions keep the ActionID blocked for the long TTL.
    {
        ns3::DenmReplayContext replay{};

        ok &= RunCase(
            "denm_terminal_new_accepted",
            DenmManagementAction::NEW,
            2,
            2000000,
            0x20,
            replay,
            true);

        ok &= RunCase(
            "denm_cancellation_accepted",
            DenmManagementAction::CANCELLATION,
            2,
            2100000,
            0x21,
            replay,
            true);

        ok &= RunCase(
            "denm_new_after_cancellation_rejected",
            DenmManagementAction::NEW,
            2,
            2100000 +
                ns3::DenmReplayContext::kEntryTtlUs +
                1000,
            0x22,
            replay,
            false,
            "denm_replay_detected");

        ok &= RunCase(
            "denm_terminal_ttl_expiry",
            DenmManagementAction::NEW,
            2,
            2100000 +
                ns3::DenmReplayContext::kTerminalEntryTtlUs +
                1000,
            0x23,
            replay,
            true);
    }

    // ActionID cardinality is capped and the soonest-expiring entry is
    // evicted when a new ActionID arrives at capacity.
    {
        ns3::DenmReplayContext replay{};
        bool insertsAccepted = true;

        for (std::size_t i = 0;
             i < ns3::DenmReplayContext::kMaximumActions;
             ++i)
        {
            const auto sequence =
                static_cast<std::uint16_t>(i + 1);
            const auto timestamp =
                3000000ULL + i * 1000ULL;
            const auto byte =
                static_cast<std::uint8_t>(i & 0xFFu);

            auto context = MakeContext(timestamp, byte);
            const DenmMessage message =
                MakeMessage(
                    DenmManagementAction::NEW,
                    sequence);

            insertsAccepted =
                ns3::DenmReplayProtection::Process(
                    context,
                    message,
                    replay) &&
                insertsAccepted;
        }

        ok &= Check(
            "denm_capacity_all_inserted",
            insertsAccepted);

        const auto overflowSequence =
            static_cast<std::uint16_t>(
                ns3::DenmReplayContext::kMaximumActions + 1);

        ok &= RunCase(
            "denm_capacity_overflow_accepted",
            DenmManagementAction::NEW,
            overflowSequence,
            3000000ULL +
                ns3::DenmReplayContext::kMaximumActions * 1000ULL,
            0xFE,
            replay,
            true);

        ok &= Check(
            "denm_capacity_bounded",
            replay.database.size() ==
                ns3::DenmReplayContext::kMaximumActions);

        ok &= RunCase(
            "denm_capacity_oldest_evicted",
            DenmManagementAction::NEW,
            1,
            3000000ULL +
                (ns3::DenmReplayContext::kMaximumActions + 1) *
                    1000ULL,
            0x00,
            replay,
            true);
    }

    // Per-action fingerprint storage is capped; the oldest fingerprint is
    // evicted, so a replay older than the cap is no longer recognised.
    {
        ns3::DenmReplayContext replay{};

        ok &= RunCase(
            "denm_fingerprint_new_accepted",
            DenmManagementAction::NEW,
            100,
            4000000,
            0xA0,
            replay,
            true);

        bool updatesAccepted = true;
        for (std::size_t i = 1;
             i <= ns3::DenmReplayContext::
                      kMaximumFingerprintsPerAction;
             ++i)
        {
            const auto timestamp =
                4000000ULL + i * 1000ULL;
            const auto byte =
                static_cast<std::uint8_t>(0xA0u + i);

            auto context = MakeContext(timestamp, byte);
            const DenmMessage message =
                MakeMessage(
                    DenmManagementAction::UPDATE,
                    100);

            updatesAccepted =
                ns3::DenmReplayProtection::Process(
                    context,
                    message,
                    replay) &&
                updatesAccepted;
        }

        ok &= Check(
            "denm_fingerprint_updates_accepted",
            updatesAccepted);

        ok &= Check(
            "denm_fingerprint_bounded",
            replay.database.size() == 1 &&
                replay.database.begin()
                        ->second.fingerprints.size() ==
                    ns3::DenmReplayContext::
                        kMaximumFingerprintsPerAction);

        ok &= RunCase(
            "denm_fingerprint_recent_duplicate_rejected",
            DenmManagementAction::UPDATE,
            100,
            4100000,
            0xE0,
            replay,
            false,
            "denm_replay_detected");

        ok &= RunCase(
            "denm_fingerprint_oldest_evicted",
            DenmManagementAction::UPDATE,
            100,
            4101000,
            0xA0,
            replay,
            true);
    }

    std::cout << "DENM_REPLAY_PASSED=" << passed << '\n';
    std::cout << "DENM_REPLAY_FAILED=" << failed << '\n';
    std::cout << "DENM_REPLAY_PROTECTION="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
