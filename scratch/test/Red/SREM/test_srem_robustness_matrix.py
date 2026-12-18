#!/usr/bin/env python3

"""Negative robustness matrix and closeout contract for SREM (12.1.16)."""

import os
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
#include <string>
#include <vector>

#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"
#include "vanetza_integration/srem/replay/srem_replay_protection.h"
#include "vanetza_integration/srem/security/srem_ssp_validator.h"
#include "vanetza_integration/srem/types/srem_message.h"

using namespace ns3;

namespace
{
bool passed = true;

void Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    passed = passed && condition;
}

SremRequestPackage MakeRequest(std::uint8_t requestId)
{
    SremRequestPackage request{};
    request.intersection.region = 1;
    request.intersection.id = 42;
    request.requestId = requestId;
    request.requestType = SremRequestType::PriorityRequest;
    request.inbound.lane = 2;
    request.outbound = SremLaneAccess{10};
    request.durationMs = 8000;
    return request;
}

SremMessage MakeMessage(
    std::vector<SremRequestPackage> requests,
    std::uint8_t sequence = 7)
{
    SremMessage message{};
    message.timestamp = {10000, 30000};
    message.sequenceNumber = sequence;
    message.requestor.stationId = 4711;
    message.requestor.role = 10;
    message.requests = std::move(requests);
    return message;
}

SremRequestCommand MakeCommand()
{
    SremRequestCommand command{};
    command.requestorStationId = 4711;
    command.role = 10;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = {2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 8000;
    command.timestamp = {10000, 30000};
    return command;
}

SremRequestKey MakeKey(const SremMessage& message)
{
    const auto& request = message.requests->front();
    SremRequestKey key{};
    key.requestorStationId = message.requestor.stationId;
    key.region = request.intersection.region;
    key.intersectionId = request.intersection.id;
    key.requestId = request.requestId;
    return key;
}

SremStatusView MakeStatus(const SremMessage& message, std::uint16_t status)
{
    const auto& request = message.requests->front();
    SremStatusView view{};
    view.region = request.intersection.region;
    view.intersectionId = request.intersection.id;
    view.requesterStationId = message.requestor.stationId;
    view.requestId = request.requestId;
    view.requestSequence = *message.sequenceNumber;
    view.role = message.requestor.role;
    view.inbound = request.inbound;
    view.outbound = request.outbound;
    view.durationMs = request.durationMs;
    view.status = status;
    view.timestamp = message.timestamp;
    view.statusSequence = 1;
    return view;
}

PacketContext MakeContext()
{
    PacketContext context{};
    context.timestamp = 1000000;
    return context;
}

void TestModelValidation()
{
    auto valid = MakeMessage({MakeRequest(42)});
    Check("VALID_BASELINE_MESSAGE", IsValidSremMessage(valid));

    auto missingSequence = valid;
    missingSequence.sequenceNumber.reset();
    Check("HEADER_SEQUENCE_MISSING_REJECTED",
          !IsValidSremMessage(missingSequence));

    auto missingRequests = valid;
    missingRequests.requests.reset();
    Check("HEADER_REQUESTS_MISSING_REJECTED",
          !IsValidSremMessage(missingRequests));

    auto zeroStation = valid;
    zeroStation.requestor.stationId = 0;
    Check("ID_ZERO_STATION_REJECTED", !IsValidSremMessage(zeroStation));

    auto maximumSequence = valid;
    maximumSequence.sequenceNumber = 127;
    Check("ID_MAXIMUM_SEQUENCE_ACCEPTED",
          IsValidSremMessage(maximumSequence));

    auto excessiveSequence = valid;
    excessiveSequence.sequenceNumber = 128;
    Check("ID_EXCESSIVE_SEQUENCE_REJECTED",
          !IsValidSremMessage(excessiveSequence));

    auto emptyList = valid;
    emptyList.requests = std::vector<SremRequestPackage>{};
    Check("CARDINALITY_EMPTY_REQUEST_LIST_REJECTED",
          !IsValidSremMessage(emptyList));

    std::vector<SremRequestPackage> maximumList;
    for (std::uint8_t id = 0; id < 32; ++id)
    {
        maximumList.push_back(MakeRequest(id));
    }
    auto thirtyTwo = valid;
    thirtyTwo.requests = maximumList;
    Check("CARDINALITY_MAXIMUM_32_REQUESTS_ACCEPTED",
          IsValidSremMessage(thirtyTwo));

    maximumList.push_back(MakeRequest(32));
    auto thirtyThree = valid;
    thirtyThree.requests = maximumList;
    Check("CARDINALITY_33_REQUESTS_REJECTED",
          !IsValidSremMessage(thirtyThree));

    auto maximumTime = valid;
    maximumTime.timestamp = {527039, 59999};
    Check("TIME_MAXIMUM_VALID_UTC_ACCEPTED",
          IsValidSremMessage(maximumTime));

    auto invalidMinute = valid;
    invalidMinute.timestamp = {527040, 0};
    Check("TIME_INVALID_MINUTE_OF_YEAR_REJECTED",
          !IsValidSremMessage(invalidMinute));

    auto invalidSecond = valid;
    invalidSecond.timestamp = {0, 60000};
    Check("TIME_INVALID_DSECOND_REJECTED",
          !IsValidSremMessage(invalidSecond));

    auto invalidRequestType = valid;
    invalidRequestType.requests->front().requestType =
        static_cast<SremRequestType>(0);
    Check("HEADER_REQUEST_TYPE_ZERO_REJECTED",
          !IsValidSremMessage(invalidRequestType));

    auto unsupportedRequestType = valid;
    unsupportedRequestType.requests->front().requestType =
        static_cast<SremRequestType>(4);
    Check("HEADER_REQUEST_TYPE_FOUR_REJECTED",
          !IsValidSremMessage(unsupportedRequestType));
}

void TestSspNegativeMatrix()
{
    auto message = MakeMessage({MakeRequest(42)});
    const std::vector<std::uint8_t> authorized{3, 0x80, 0, 0, 0, 0, 0};

    auto verdict = SremSspValidator::Validate(authorized, message);
    Check("SSP_AUTHORIZED_BASELINE", verdict.allowed);

    verdict = SremSspValidator::Validate({3, 0x80, 0, 0, 0, 0}, message);
    Check("SSP_INVALID_LENGTH_REJECTED",
          !verdict.allowed && verdict.reason == "invalid_ssp_length");

    verdict = SremSspValidator::Validate({2, 0x80, 0, 0, 0, 0, 0}, message);
    Check("SSP_INVALID_VERSION_REJECTED",
          !verdict.allowed && verdict.reason == "invalid_ssp_version");

    verdict = SremSspValidator::Validate({3, 0, 0, 0, 0, 0, 0}, message);
    Check("SSP_REQUESTS_NOT_AUTHORIZED_REJECTED",
          !verdict.allowed &&
          verdict.reason == "srem_requests_not_authorized");

    auto roleOne = message;
    roleOne.requestor.role = 1;
    verdict = SremSspValidator::Validate(authorized, roleOne);
    Check("SSP_ROLE_ONE_NOT_AUTHORIZED_REJECTED",
          !verdict.allowed &&
          verdict.reason == "requestor_role_not_authorized");
    verdict = SremSspValidator::Validate(
        {3, 0xC0, 0, 0, 0, 0, 0}, roleOne);
    Check("SSP_ROLE_ONE_AUTHORIZED_BIT_ACCEPTED", verdict.allowed);

    auto roleFive = message;
    roleFive.requestor.role = 5;
    verdict = SremSspValidator::Validate(authorized, roleFive);
    Check("SSP_ROLE_FIVE_NOT_AUTHORIZED_REJECTED",
          !verdict.allowed);
    verdict = SremSspValidator::Validate(
        {3, 0x80, 0x08, 0, 0, 0, 0}, roleFive);
    Check("SSP_ROLE_FIVE_AUTHORIZED_BIT_ACCEPTED", verdict.allowed);

    auto provider = message;
    provider.requestor.serviceProvider =
        SremServiceProvider{"ES", 0};
    verdict = SremSspValidator::Validate(
        {3, 0x80, 0, 0, 'P', 'T', 0}, provider);
    Check("SSP_PROVIDER_COUNTRY_MISMATCH_REJECTED",
          !verdict.allowed &&
          verdict.reason == "service_provider_country_mismatch");

    provider.requestor.serviceProvider =
        SremServiceProvider{"", 0x1234};
    verdict = SremSspValidator::Validate(
        {3, 0x80, 0, 0, 0, 0x56, 0x78}, provider);
    Check("SSP_PROVIDER_IDENTIFIER_MISMATCH_REJECTED",
          !verdict.allowed &&
          verdict.reason == "service_provider_identifier_mismatch");

    provider.requestor.serviceProvider =
        SremServiceProvider{"PT", 0};
    verdict = SremSspValidator::Validate(
        {3, 0x80, 0, 0, 'P', 'T', 0}, provider);
    Check("SSP_PROVIDER_IDENTIFIER_ZERO_FALLBACK_ACCEPTED",
          verdict.allowed);
    provider.requestor.serviceProvider =
        SremServiceProvider{"PT", 0x5434};
    verdict = SremSspValidator::Validate(
        {3, 0x80, 0, 0, 'P', 'T', 0x34}, provider);
    Check("SSP_PROVIDER_MATCH_ACCEPTED", verdict.allowed);
}

void TestReplayAndConcurrencyMatrix()
{
    const auto request = MakeRequest(42);
    const auto message = MakeMessage({request}, 7);
    SremReplayContext replay{};
    auto context = MakeContext();

    Check("REPLAY_FIRST_ACCEPTED",
          SremReplayProtection::Process(
              context, message, replay, "certificate-A") ==
              SremReplayDecision::Accepted);

    context = MakeContext();
    Check("REPLAY_DUPLICATE_REJECTED",
          SremReplayProtection::Process(
              context, message, replay, "certificate-A") ==
              SremReplayDecision::Duplicate);

    auto conflicted = message;
    conflicted.requests->front().inbound.lane = 3;
    context = MakeContext();
    Check("REPLAY_CONFLICT_REJECTED",
          SremReplayProtection::Process(
              context, conflicted, replay, "certificate-A") ==
              SremReplayDecision::Conflict);

    const auto replayBefore = replay;
    const auto duplicateRequest = MakeMessage({request, request}, 8);
    context = MakeContext();
    Check("CONCURRENCY_DUPLICATE_IN_MESSAGE_REJECTED",
          SremReplayProtection::Process(
              context, duplicateRequest, replay, "certificate-A") ==
              SremReplayDecision::Invalid);
    Check("CONCURRENCY_REJECTED_MESSAGE_ATOMIC",
          replay.database.size() == replayBefore.database.size());

    auto newer = MakeMessage({MakeRequest(43)}, 8);
    context = MakeContext();
    Check("MIXED_DUPLICATE_AND_NEW_ATOMIC_REJECTED",
          SremReplayProtection::Process(
              context,
              MakeMessage({request, MakeRequest(43)}, 7),
              replay,
              "certificate-A") != SremReplayDecision::Accepted);
    Check("MIXED_REJECTION_DID_NOT_MUTATE_REPLAY",
          replay.database.size() == replayBefore.database.size());

    context = MakeContext();
    Check("CONCURRENCY_NEW_REQUEST_ACCEPTED",
          SremReplayProtection::Process(
              context, newer, replay, "certificate-A") ==
              SremReplayDecision::Accepted);
}

void TestCorrelationLaneDurationAndCancel()
{
    SremRequestManager created;
    const auto decision = created.Submit(MakeCommand());
    Check("CORRELATION_BASELINE_CREATED",
          decision.action == SremGenerationDecision::Action::Send &&
          decision.message.has_value());
    if (!decision.message)
    {
        return;
    }

    SremRequestManager laneManager;
    const auto laneDecision = laneManager.Submit(MakeCommand());
    if (!laneDecision.message)
    {
        Check("LANE_MANAGER_CREATED", false);
        return;
    }
    auto view = MakeStatus(*laneDecision.message, 4);
    view.inbound.lane = 3;
    Check("LANE_INBOUND_MISMATCH_REJECTED",
          !laneManager.OnStatus(view).matched);
    view = MakeStatus(*laneDecision.message, 4);
    view.outbound->lane = 11;
    Check("LANE_OUTBOUND_MISMATCH_REJECTED",
          !laneManager.OnStatus(view).matched);

    SremRequestManager durationManager;
    const auto durationDecision = durationManager.Submit(MakeCommand());
    if (!durationDecision.message)
    {
        Check("DURATION_MANAGER_CREATED", false);
        return;
    }
    auto durationView = MakeStatus(*durationDecision.message, 4);
    durationView.durationMs = 5000;
    auto result = durationManager.OnStatus(durationView);
    Check("DURATION_SHORTER_GRANT_ACCEPTED",
          result.matched && result.reason == "granted");

    SremRequestManager excessiveManager;
    const auto excessiveDecision = excessiveManager.Submit(MakeCommand());
    if (!excessiveDecision.message)
    {
        Check("EXTENDED_DURATION_MANAGER_CREATED", false);
        return;
    }
    auto excessiveView = MakeStatus(*excessiveDecision.message, 4);
    excessiveView.durationMs = 9000;
    result = excessiveManager.OnStatus(excessiveView);
    Check("DURATION_EXCESSIVE_GRANT_REJECTED",
          !result.matched &&
          result.reason == "response_duration_exceeds_requested");

    SremRequestManager cancelManager;
    const auto cancelDecision = cancelManager.Submit(MakeCommand());
    if (!cancelDecision.message)
    {
        Check("CANCEL_MANAGER_CREATED", false);
        return;
    }
    const auto key = MakeKey(*cancelDecision.message);
    Check("CANCEL_BLOCKED_WHILE_TX_PENDING",
          !cancelManager.Cancel(key));
    Check("CANCEL_TX_COMPLETION_RECORDED",
          cancelManager.OnTransmissionComplete(
              key, true, SremTimestamp{1000000}));
    Check("CANCEL_ACTIVE_REQUEST_ACCEPTED",
          cancelManager.Cancel(key));
    Check("CANCEL_TERMINAL_IS_NOT_REPEATABLE",
          !cancelManager.Cancel(key));
    const auto lateStatus = MakeStatus(*cancelDecision.message, 4);
    Check("CANCEL_REJECTS_LATE_STATUS",
          !cancelManager.OnStatus(lateStatus).matched);
}

} // namespace

int main()
{
    TestModelValidation();
    TestSspNegativeMatrix();
    TestReplayAndConcurrencyMatrix();
    TestCorrelationLaneDurationAndCancel();

    std::cout << "SREM_ROBUSTNESS_DIRECT="
              << (passed ? "PASS" : "FAIL") << '\n';
    return passed ? 0 : 1;
}
"""

# Each category is backed by observable negative assertions. A test file is
# executed at most once; all required markers must appear in its output.
TEST_MATRIX = {
    "header": (
        "Red/SREM/test_srem_uper_codec.py",
        ("SREM_UPER_TRUNCATED_REJECTED", "SREM_UPER_CODEC=PASS"),
    ),
    "cardinality": (
        "Red/SREM/test_srem_replay_protection.py",
        (
            "REQUEST_LIST_ABOVE_32_IS_INVALID",
            "MAXIMUM_32_REQUESTS_ACCEPTED",
            "SREM_REPLAY=PASS",
        ),
    ),
    "ids": (
        "Red/SREM/test_srem_cancel_hold.py",
        (
            "ALL_256_REQUEST_IDS_ALLOCATED",
            "OLD_RESPONSE_REJECTED_AFTER_ID_REUSE",
            "SREM_CANCEL_HOLD=PASS",
        ),
    ),
    "lanes": (
        "Green/SREM/test_srem_ssem_correlation.py",
        (
            "INBOUND_LANE_MISMATCH_MUST_BE_REJECTED",
            "OUTBOUND_LANE_MISMATCH_MUST_BE_REJECTED",
            "SREM_SSEM_CORRELATION=PASS",
        ),
    ),
    "time": (
        "Red/SREM/test_srem_rx_pipeline.py",
        (
            "STALE_SREM_REJECTED",
            "FUTURE_SREM_REJECTED",
            "MISSING_RX_ITS_TIMESTAMP_REJECTED",
            "SREM_RX_PIPELINE=PASS",
        ),
    ),
    "duration": (
        "Green/SREM/test_srem_ssem_correlation.py",
        (
            "SHORTER_GRANTED_DURATION_ACCEPTED",
            "LONGER_GRANTED_DURATION_REJECTED",
            "SREM_SSEM_CORRELATION=PASS",
        ),
    ),
    "ssp": (
        "Red/SREM/test_srem_rx_pipeline.py",
        (
            "MISSING_VERIFIED_SSP_REJECTED",
            "UNAUTHORIZED_SSP_REJECTED",
            "UNAUTHORIZED_SSP_REASON_PRESERVED",
            "SREM_RX_PIPELINE=PASS",
        ),
    ),
    "certificate": (
        "Red/Security/test_srem_v3_sign_verify_runtime.py",
        (
            "SREM_WRONG_TRUST_ANCHOR_REJECTED=PASS",
            "SREM_ONLY_CAM_REJECTED=PASS",
            "VEHICLE_PROFILE_REJECTS_SREM_AID=PASS",
            "SREM_V3_SIGN_VERIFY=PASS",
        ),
    ),
    "signature": (
        "Red/Security/test_srem_v3_sign_verify_runtime.py",
        (
            "SREM_TAMPER_REJECTED=PASS",
            "SREM_TAMPER_FAILURE_EVIDENCE_CLEARED=PASS",
            "SREM_V3_SIGN_VERIFY=PASS",
        ),
    ),
    "crl": (
        "Red/Security/test_v3_crl_manager.py",
        (),
    ),
    "replay": (
        "Red/SREM/test_srem_replay_protection.py",
        (
            "REPEATED_MULTI_REQUEST_REJECTED_AS_DUPLICATE",
            "MIXED_OUT_OF_ORDER_AND_NEW_IS_ATOMIC",
            "SAME_SEQUENCE_CHANGED_CONTENT_IS_CONFLICT",
            "SEQUENCE_127_TO_0_ACCEPTED",
            "SEQUENCE_DISTANCE_64_REJECTED",
            "SREM_REPLAY=PASS",
        ),
    ),
    "stale": (
        "Red/SREM/test_srem_rx_pipeline.py",
        (
            "STALE_SREM_REJECTED",
            "STALE_SREM_REASON_PRESERVED",
            "STALE_SREM_NOT_REPLAYED_OR_DELIVERED",
            "SREM_AT_MAXIMUM_AGE_ACCEPTED",
            "SREM_RX_PIPELINE=PASS",
        ),
    ),
    "cancel": (
        "Red/SREM/test_srem_cancellation.py",
        (
            "LOCAL_CANCEL_BLOCKED_WHILE_INITIAL_TX_PENDING",
            "DUPLICATE_CANCELLATION_REQUEST_REJECTED",
            "LATE_STATUS_AFTER_CANCELLATION_REJECTED",
            "SREM_CANCELLATION=PASS",
        ),
    ),
    "concurrency": (
        "Red/SREM/test_srem_local_tx_retry.py",
        (
            "INLINE_FAILURE_SCHEDULES_EXACTLY_ONE_LOCAL_RETRY",
            "LATE_COMPLETION_CANNOT_RESURRECT_CLOSED_OPERATION",
            "REENTRANT_AND_REPEATED_SHUTDOWN_COMPLETE_ONCE",
            "SREM_LOCAL_TX_RETRY=PASS",
        ),
    ),
}


class TestSremRobustnessMatrix(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.compiler = shutil.which("g++-11") or shutil.which("g++")
        cls.env = os.environ.copy()
        cls.env["PYTHONDONTWRITEBYTECODE"] = "1"

    def test_direct_negative_matrix(self):
        self.assertIsNotNone(self.compiler, "g++ not found")
        with tempfile.TemporaryDirectory(
            prefix="srem-robustness-"
        ) as temporary:
            temporary = Path(temporary)
            source = temporary / "test_srem_robustness_matrix.cc"
            binary = temporary / "test_srem_robustness_matrix"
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
            ):
                if directory.is_dir():
                    command.append(f"-I{directory}")
            command.extend([
                str(source),
                str(
                    INTEGRATION
                    / "srem/lifecycle/srem_request_manager.cc"
                ),
                str(
                    INTEGRATION
                    / "srem/security/srem_ssp_validator.cc"
                ),
                str(
                    INTEGRATION
                    / "srem/replay/srem_replay_protection.cc"
                ),
                "-o",
                str(binary),
            ])
            build = subprocess.run(
                command,
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=120,
            )
            self.assertEqual(
                build.returncode,
                0,
                "SREM_ROBUSTNESS_BUILD=FAIL\n"
                f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}",
            )

            run = subprocess.run(
                [str(binary)],
                cwd=ROOT,
                capture_output=True,
                text=True,
                check=False,
                timeout=30,
            )
            print(run.stdout, end="")
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn(
                "SREM_ROBUSTNESS_DIRECT=PASS", run.stdout
            )

    def test_category_matrix(self):
        outputs = {}
        for category, (relative_test, markers) in TEST_MATRIX.items():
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
                    timeout=300,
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

            print(f"SREM_ROBUSTNESS_CASE_{category.upper()}=PASS")

        self.assertEqual(
            set(TEST_MATRIX),
            {
                "header",
                "cardinality",
                "ids",
                "lanes",
                "time",
                "duration",
                "ssp",
                "certificate",
                "signature",
                "crl",
                "replay",
                "stale",
                "cancel",
                "concurrency",
            },
        )
        print(f"SREM_ROBUSTNESS_CATEGORIES={len(TEST_MATRIX)}")
        print("SREM_ROBUSTNESS_MATRIX=PASS")


if __name__ == "__main__":
    unittest.main(verbosity=2)
