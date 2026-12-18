#!/usr/bin/env python3
import ast
import math
import time
import unittest
from collections import Counter
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[4]
BRIDGE = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
SOURCE = BRIDGE.read_text(encoding="utf-8")
TREE = ast.parse(SOURCE)

FUNCTION_NAMES = {
    "send_vehicle_to_ns3",
    "emit_denm_event_for_vehicle",
    "process_vehicle",
}


def find_function(name):
    for node in TREE.body:
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            if node.name == name:
                return node
    return None


def accepts_parameter(name, parameter):
    node = find_function(name)
    if node is None:
        return False

    arguments = (
        list(node.args.posonlyargs)
        + list(node.args.args)
        + list(node.args.kwonlyargs)
    )
    return any(argument.arg == parameter for argument in arguments)


class FakeTraci:
    def __init__(self, order=None):
        self.order = order if order is not None else []
        self.calls = []

        def vehicle_call(name, result):
            def invoke(vehicle_id):
                self.calls.append(name)
                self.order.append(("traci", name))
                return result
            return invoke

        self.vehicle = SimpleNamespace(
            getPosition=vehicle_call("getPosition", (12.5, 23.5)),
            getSpeed=vehicle_call("getSpeed", 7.25),
            getAngle=vehicle_call("getAngle", 91.0),
            getAcceleration=vehicle_call("getAcceleration", -0.75),
        )

        def convert_geo(x, y):
            self.order.append(("traci", "convertGeo"))
            return (-8.4, 41.4)

        self.simulation = SimpleNamespace(convertGeo=convert_geo)


class FakeSocket:
    def __init__(self, order):
        self.order = order
        self.sent = []

    def sendto(self, payload, address):
        self.sent.append((payload, address))
        self.order.append(("udp", payload, address))
        return len(payload)


class FakeDetector:
    def __init__(self, order, result=None):
        self.order = order
        self.result = result
        self.arguments = []

    def evaluate(self, **kwargs):
        self.arguments.append(kwargs)
        self.order.append(("detector", kwargs))
        return self.result


def load_bridge_functions(fake_traci):
    nodes = [
        node for node in TREE.body
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef))
        and (
            node.name in FUNCTION_NAMES
            or node.name == "_read_vehicle_sample"
        )
    ]

    present = {node.name for node in nodes}
    missing = FUNCTION_NAMES - present
    if missing:
        raise RuntimeError(
            "Bridge functions not yet available: " + ", ".join(sorted(missing))
        )

    module = ast.Module(body=nodes, type_ignores=[])
    code = compile(module, str(BRIDGE), "exec")

    namespace = {
        "math": math,
        "time": time,
        "traci": fake_traci,
        "NS3_UDP_IP": "127.0.0.1",
        "NS3_UDP_PORT": 7400,
        "_WGS84_CONVERSION_WARNING_EMITTED": False,
        "_validate_vehicle_id": lambda value: value,
        "_validate_simulation_time_us": lambda value: value,
        "_record_vehicle_phase": lambda *args, **kwargs: None,
        "log": lambda message: None,
        "send_denm_event": lambda sock, event: None,
    }
    exec(code, namespace)
    return namespace


class TestSumoBridgeVehicleSampleReuse(unittest.TestCase):

    def test_shared_vehicle_sample_reader_exists(self):
        self.assertIsNotNone(
            find_function("_read_vehicle_sample"),
            "Expected one shared _read_vehicle_sample() helper",
        )

    def test_shared_reader_queries_each_required_field_once(self):
        node = find_function("_read_vehicle_sample")
        self.assertIsNotNone(node, "Shared sample reader is missing")

        calls = [
            child.func.attr
            for child in ast.walk(node)
            if isinstance(child, ast.Call)
            and isinstance(child.func, ast.Attribute)
            and isinstance(child.func.value, ast.Attribute)
            and child.func.value.attr == "vehicle"
        ]

        for method in (
            "getPosition",
            "getSpeed",
            "getAngle",
            "getAcceleration",
        ):
            with self.subTest(method=method):
                self.assertEqual(calls.count(method), 1)

    def test_process_vehicle_reads_once_and_passes_sample_to_both_phases(self):
        node = find_function("process_vehicle")
        self.assertIsNotNone(node)

        reader_calls = [
            child for child in ast.walk(node)
            if isinstance(child, ast.Call)
            and isinstance(child.func, ast.Name)
            and child.func.id == "_read_vehicle_sample"
        ]
        self.assertEqual(len(reader_calls), 1)

        sample_forwarding = [
            keyword.value.id
            for child in ast.walk(node)
            if isinstance(child, ast.Call)
            and isinstance(child.func, ast.Name)
            and child.func.id in (
                "send_vehicle_to_ns3",
                "emit_denm_event_for_vehicle",
            )
            for keyword in child.keywords
            if keyword.arg == "vehicle_sample"
            and isinstance(keyword.value, ast.Name)
        ]

        self.assertEqual(sample_forwarding, [
            "vehicle_sample",
            "vehicle_sample",
        ])

    def test_state_publisher_accepts_optional_shared_sample(self):
        self.assertTrue(
            accepts_parameter("send_vehicle_to_ns3", "vehicle_sample")
        )

    def test_denm_processor_accepts_optional_shared_sample(self):
        self.assertTrue(
            accepts_parameter("emit_denm_event_for_vehicle", "vehicle_sample")
        )

    def test_runtime_process_reads_each_traci_field_once(self):
        order = []
        fake_traci = FakeTraci(order)
        namespace = load_bridge_functions(fake_traci)
        sock = FakeSocket(order)
        detector = FakeDetector(order)

        namespace["process_vehicle"](
            sock, detector, "veh0", 123456
        )

        self.assertEqual(
            Counter(fake_traci.calls),
            Counter({
                "getPosition": 1,
                "getSpeed": 1,
                "getAngle": 1,
                "getAcceleration": 1,
            }),
        )

        self.assertEqual(len(sock.sent), 1)
        self.assertEqual(
            sock.sent[0][0],
            b"veh0,12.500,23.500,7.250,91.000,-0.750,123456,-8.4000000,41.4000000",
        )

        self.assertEqual(len(detector.arguments), 1)
        self.assertEqual(
            detector.arguments[0],
            {
                "vehicle_id": "veh0",
                "x": 12.5,
                "y": 23.5,
                "speed": 7.25,
                "accel": -0.75,
                "timestamp_us": 123456,
            },
        )

        udp_index = next(
            i for i, item in enumerate(order) if item[0] == "udp"
        )
        detector_index = next(
            i for i, item in enumerate(order) if item[0] == "detector"
        )
        self.assertLess(udp_index, detector_index)

    def test_process_propagates_logical_timestamp_to_shared_reader(self):
        node = find_function("process_vehicle")
        self.assertIsNotNone(node)

        reader_calls = [
            child for child in ast.walk(node)
            if isinstance(child, ast.Call)
            and isinstance(child.func, ast.Name)
            and child.func.id == "_read_vehicle_sample"
        ]
        self.assertEqual(len(reader_calls), 1)

        timestamp_forwarded = any(
            keyword.arg == "logical_time_us"
            and isinstance(keyword.value, ast.Name)
            and keyword.value.id == "timestamp_us"
            for keyword in reader_calls[0].keywords
        )
        self.assertTrue(
            timestamp_forwarded,
            "process_vehicle must propagate timestamp_us to the shared reader",
        )

    def test_process_passes_the_identical_sample_object_to_both_phases(self):
        order = []
        namespace = load_bridge_functions(FakeTraci(order))
        sample = object()
        received = []

        namespace["_read_vehicle_sample"] = (
            lambda vehicle_id, timing_metrics=None, logical_time_us=None: sample
        )

        def state_spy(*args, **kwargs):
            received.append(("state", kwargs.get("vehicle_sample")))

        def denm_spy(*args, **kwargs):
            received.append(("denm", kwargs.get("vehicle_sample")))
            return False

        namespace["send_vehicle_to_ns3"] = state_spy
        namespace["emit_denm_event_for_vehicle"] = denm_spy

        namespace["process_vehicle"](
            object(), object(), "veh0", 123456
        )

        self.assertEqual([phase for phase, _ in received], ["state", "denm"])
        self.assertIs(received[0][1], sample)
        self.assertIs(received[1][1], sample)

    def test_direct_state_publisher_call_keeps_legacy_behavior(self):
        order = []
        fake_traci = FakeTraci(order)
        namespace = load_bridge_functions(fake_traci)
        sock = FakeSocket(order)

        namespace["send_vehicle_to_ns3"](sock, "veh0", 123456)

        self.assertEqual(
            Counter(fake_traci.calls),
            Counter({
                "getPosition": 1,
                "getSpeed": 1,
                "getAngle": 1,
                "getAcceleration": 1,
            }),
        )
        self.assertEqual(len(sock.sent), 1)

    def test_direct_denm_processor_call_keeps_legacy_behavior(self):
        order = []
        fake_traci = FakeTraci(order)
        namespace = load_bridge_functions(fake_traci)
        detector = FakeDetector(order)

        namespace["emit_denm_event_for_vehicle"](
            object(), detector, "veh0", 123456
        )

        self.assertEqual(
            Counter(fake_traci.calls),
            Counter({
                "getPosition": 1,
                "getSpeed": 1,
                "getAcceleration": 1,
            }),
        )
        self.assertEqual(len(detector.arguments), 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
