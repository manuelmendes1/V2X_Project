from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[4]
SCRATCH = ROOT / "scratch"
ACCESS_CC = (
    SCRATCH
    / "vanetza_integration/wrappers/vanetza/access/ns3_access_adapter.cc"
)
COMPLETION_CC = (
    SCRATCH
    / "vanetza_integration/context/tx_bridge/tx_completion.cc"
)
COMPLETION_H = (
    SCRATCH
    / "vanetza_integration/context/tx_bridge/tx_completion.h"
)
CAM_SENDER_CC = (
    SCRATCH
    / "vanetza_integration/cam/sender/cam_sender.cc"
)
HARNESS_CC = (
    SCRATCH
    / "test/Red/Access/test_tx_completion_single_terminal.cc"
)


def extract_braced_block(source: str, opening_search_from: int) -> str:
    """Return a C++ brace-delimited block, ignoring braces in comments/literals."""
    opening = source.find("{", opening_search_from)
    if opening < 0:
        raise AssertionError("C++ block opening brace not found")

    depth = 0
    state = "code"
    escaped = False
    i = opening

    while i < len(source):
        ch = source[i]
        nxt = source[i + 1] if i + 1 < len(source) else ""

        if state == "line_comment":
            if ch == "\n":
                state = "code"
        elif state == "block_comment":
            if ch == "*" and nxt == "/":
                state = "code"
                i += 1
        elif state in ("string", "char"):
            if escaped:
                escaped = False
            elif ch == "\\":
                escaped = True
            elif (state == "string" and ch == '"') or (
                state == "char" and ch == "'"
            ):
                state = "code"
        else:
            if ch == "/" and nxt == "/":
                state = "line_comment"
                i += 1
            elif ch == "/" and nxt == "*":
                state = "block_comment"
                i += 1
            elif ch == '"':
                state = "string"
            elif ch == "'":
                state = "char"
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    return source[opening : i + 1]
        i += 1

    raise AssertionError("C++ block is not balanced")


def extract_after_token(source: str, token: str) -> str:
    start = source.find(token)
    if start < 0:
        raise AssertionError(f"source token not found: {token}")
    return extract_braced_block(source, start)


class TestAccessTxValidationFailClosed(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.access_cc = ACCESS_CC.read_text(encoding="utf-8")
        cls.completion_cc = COMPLETION_CC.read_text(encoding="utf-8")
        cls.completion_h = COMPLETION_H.read_text(encoding="utf-8")
        cls.cam_sender_cc = CAM_SENDER_CC.read_text(encoding="utf-8")
        cls.request = extract_after_token(
            cls.access_cc, "Ns3AccessAdapter::request("
        )

    def assert_validation_failure_branch(self, validator: str, reason: str):
        token = f"if (!{validator}("
        branch = extract_after_token(self.request, token)
        normalized = re.sub(r"\s+", " ", branch)

        self.assertIn(
            "ctx->AdvancePipeline( PipelineStage::ACCESS_TX);",
            normalized,
            f"{validator.upper()}_FAILURE_DOES_NOT_REACH_ACCESS_TX",
        )
        self.assertIn(
            "ctx->MarkFailure();",
            normalized,
            f"{validator.upper()}_FAILURE_NOT_RECORDED",
        )
        self.assertIn(
            f'ctx->reason = "{reason}";',
            normalized,
            f"{validator.upper()}_FAILURE_REASON_MISSING",
        )
        self.assertIn(
            f'completeFailure("{reason}");',
            normalized,
            f"{validator.upper()}_COMPLETION_NOT_TRIGGERED",
        )
        self.assertIn(
            "return;",
            normalized,
            f"{validator.upper()}_FAILURE_DOES_NOT_RETURN",
        )
        self.assertNotIn(
            "Simulator::ScheduleNow",
            branch,
            f"{validator.upper()}_FAILURE_SCHEDULES_SEND",
        )
        self.assertNotIn(
            "socket->SendTo",
            branch,
            f"{validator.upper()}_FAILURE_REACHES_SOCKET",
        )
        self.assertEqual(
            normalized.count(f'completeFailure("{reason}");'),
            1,
            f"{validator.upper()}_COMPLETES_MORE_THAN_ONCE",
        )

    def test_invalid_basic_header_fails_before_deferred_send(self):
        self.assert_validation_failure_branch(
            "ValidateBasicHeaderTx",
            "basic_header_validation_failed",
        )

    def test_invalid_secured_message_fails_before_deferred_send(self):
        self.assert_validation_failure_branch(
            "ValidateSecuredMessageV3Tx",
            "secured_message_validation_failed",
        )

    def test_all_socket_sends_are_deferred_after_validation_guards(self):
        schedule_at = self.request.find("ScheduleTrackedAccessEvent(")
        send_at = self.request.find("socket->SendTo(")
        self.assertGreaterEqual(
            schedule_at, 0, "ACCESS_TX_DEFERRED_SEND_NOT_FOUND"
        )
        self.assertGreaterEqual(send_at, 0, "ACCESS_TX_SOCKET_SEND_NOT_FOUND")
        self.assertLess(
            schedule_at,
            send_at,
            "SOCKET_SEND_OCCURS_BEFORE_DEFERRED_VALIDATION_COMPLETION",
        )
        for token in (
            "if (!ValidateBasicHeaderTx(",
            "if (!ValidateSecuredMessageV3Tx(",
        ):
            self.assertLess(
                self.request.find(token),
                schedule_at,
                f"{token} guard appears after deferred send scheduling",
            )

    def test_failure_completion_helper_has_one_terminal_complete_call(self):
        helper = extract_after_token(
            self.request, "const auto completeFailure ="
        )
        self.assertEqual(
            helper.count("completion->Complete("),
            1,
            "FAILURE_COMPLETION_HELPER_MUST_COMPLETE_ONCE",
        )
        self.assertIn(
            "TxCompletionStatus::Failure",
            helper,
            "FAILURE_COMPLETION_STATUS_MISSING",
        )

    def test_tx_completion_is_idempotent_and_invokes_callback_outside_lock(self):
        complete = extract_after_token(
            self.completion_cc, "TxCompletion::Complete("
        )
        self.assertRegex(
            complete,
            r"if\s*\(\s*m_completed\s*\)\s*\{\s*return false;",
            "TX_COMPLETION_SECOND_TERMINAL_RESULT_NOT_REJECTED",
        )
        self.assertIn("m_completed = true;", complete)
        self.assertIn("callback = std::move(m_callback);", complete)
        self.assertIn("callback(completedResult);", complete)
        lock_close = complete.find("\n    }\n\n    if (callback)")
        callback_call = complete.find("callback(completedResult);")
        self.assertGreaterEqual(
            lock_close,
            0,
            "TX_COMPLETION_CALLBACK_LOCK_SCOPE_NOT_CLEAR",
        )
        self.assertGreater(
            callback_call,
            lock_close,
            "TX_COMPLETION_CALLBACK_RUNS_INSIDE_LOCK",
        )

    def test_cam_completion_callback_only_audits_terminal_result(self):
        callback = extract_after_token(
            self.cam_sender_cc,
            "[weakContext](const TxCompletionResult& result)",
        )
        for forbidden in (
            "MarkFailure(",
            "MarkSuccess(",
            "AdvancePipeline(",
            "->reason =",
        ):
            self.assertNotIn(
                forbidden,
                callback,
                "TX_COMPLETION_AUDIT_CALLBACK_MUTATES_PACKET_CONTEXT",
            )
        self.assertIn("TX_COMPLETION_CALLBACK", callback)

    def test_cpp_tx_completion_accepts_only_first_terminal_result(self):
        with tempfile.TemporaryDirectory(prefix="access-tx-completion-") as tmp:
            executable = Path(tmp) / "test_tx_completion_single_terminal"
            command = [
                "g++-11",
                "-std=c++23",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{SCRATCH}",
                str(HARNESS_CC),
                str(COMPLETION_CC),
                "-o",
                str(executable),
            ]
            build = subprocess.run(
                command, capture_output=True, text=True, check=False
            )
            self.assertEqual(
                build.returncode,
                0,
                "TX_COMPLETION_HARNESS_BUILD=FAIL\n"
                f"Command: {' '.join(command)}\n"
                f"STDOUT:\n{build.stdout}\nSTDERR:\n{build.stderr}",
            )

            run = subprocess.run(
                [str(executable)], capture_output=True, text=True, check=False
            )
            self.assertEqual(
                run.returncode,
                0,
                "TX_COMPLETION_HARNESS=FAIL\n"
                f"STDOUT:\n{run.stdout}\nSTDERR:\n{run.stderr}",
            )
            self.assertIn("TX_COMPLETION_SINGLE_TERMINAL=PASS", run.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
