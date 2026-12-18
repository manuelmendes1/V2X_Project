import ast
import importlib.util
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[4]
BRIDGE_PATH = (
    ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"
)


class FakeSocket:
    def __init__(self):
        self.messages = []
        self.destinations = []

    def sendto(self, data, destination):
        self.messages.append(data.decode("ascii"))
        self.destinations.append(destination)


class FakeTrafficLight:
    def __init__(self, count):
        self.state = "G" * count

    @staticmethod
    def getProgram(_tls_id):
        return 2

    @staticmethod
    def getPhase(_tls_id):
        return 1

    @staticmethod
    def getPhaseDuration(_tls_id):
        return 5.0

    @staticmethod
    def getNextSwitch(_tls_id):
        return 10.1

    def getRedYellowGreenState(self, _tls_id):
        return self.state


class FakeSimulation:
    @staticmethod
    def getTime():
        # A publisher must use the explicitly supplied integer timestamp,
        # not independently sample the TraCI clock.
        raise AssertionError("TraCI simulation.getTime() must not be used")


class TestSumoSpatemTlsBatchBridge(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not BRIDGE_PATH.is_file():
            raise RuntimeError(f"Bridge ausente: {BRIDGE_PATH}")

        stub = types.ModuleType("traci")

        spec = importlib.util.spec_from_file_location(
            "v2x_bridge_16_tls_batch_contract",
            BRIDGE_PATH,
        )
        cls.bridge = importlib.util.module_from_spec(spec)

        with patch.dict(sys.modules, {"traci": stub}):
            sys.modules[spec.name] = cls.bridge
            spec.loader.exec_module(cls.bridge)

    def setUp(self):
        self.socket = FakeSocket()

    @staticmethod
    def links(count):
        return [[object()] for _ in range(count)]

    def configure_traci(self, count):
        self.bridge.traci = types.SimpleNamespace(
            trafficlight=FakeTrafficLight(count),
            simulation=FakeSimulation(),
        )

    def test_zero_timestamp_batch_and_marker(self):
        self.configure_traci(2)

        sent = self.bridge.publish_traffic_light_updates(
            self.socket, "tls0", self.links(2), 0
        )

        self.assertEqual(sent, 2)
        self.assertEqual(len(self.socket.messages), 3)

        records = self.socket.messages[:2]
        for index, record in enumerate(records):
            fields = record.split(",")
            self.assertEqual(len(fields), 9)
            self.assertEqual(fields[0], "SUMO_TLS")
            self.assertEqual(fields[1], "tls0")
            self.assertEqual(fields[2], str(index))
            self.assertEqual(fields[8], "0.000000")

        self.assertEqual(
            self.socket.messages[-1],
            "SUMO_TLS_STEP_END,tls0,0,2",
        )

    def test_nonzero_timestamp_is_shared_by_records_and_marker(self):
        self.configure_traci(2)

        self.bridge.publish_traffic_light_updates(
            self.socket, "tls0", self.links(2), 100000
        )

        for record in self.socket.messages[:2]:
            self.assertEqual(record.split(",")[8], "0.100000")

        self.assertEqual(
            self.socket.messages[-1],
            "SUMO_TLS_STEP_END,tls0,100000,2",
        )

    def test_twelve_controlled_groups_are_announced_dynamically(self):
        self.configure_traci(12)

        sent = self.bridge.publish_traffic_light_updates(
            self.socket, "tls0", self.links(12), 1200000
        )

        self.assertEqual(sent, 12)
        self.assertEqual(len(self.socket.messages), 13)

        indexes = [
            int(message.split(",")[2])
            for message in self.socket.messages[:-1]
        ]
        self.assertEqual(indexes, list(range(12)))

        self.assertEqual(
            self.socket.messages[-1],
            "SUMO_TLS_STEP_END,tls0,1200000,12",
        )

    def test_empty_controlled_links_are_rejected_without_send(self):
        self.configure_traci(0)

        with self.assertRaises(ValueError):
            self.bridge.publish_traffic_light_updates(
                self.socket, "tls0", [], 0
            )

        self.assertEqual(self.socket.messages, [])

    def test_more_than_256_groups_are_rejected_before_send(self):
        self.configure_traci(257)

        with self.assertRaises(ValueError):
            self.bridge.publish_traffic_light_updates(
                self.socket, "tls0", self.links(257), 0
            )

        self.assertEqual(self.socket.messages, [])

    def test_empty_controlled_group_is_rejected_without_send(self):
        self.configure_traci(2)
        links = self.links(2)
        links[1] = []

        with self.assertRaises(ValueError):
            self.bridge.publish_traffic_light_updates(
                self.socket, "tls0", links, 0
            )

        self.assertEqual(self.socket.messages, [])

    def test_tls_marker_serializer_validates_timestamp_and_count(self):
        serialize = self.bridge.serialize_tls_step_complete

        self.assertEqual(
            serialize("tls0", 0, 2),
            "SUMO_TLS_STEP_END,tls0,0,2",
        )

        invalid_cases = [
            ("tls0", -1, 2),
            ("tls0", 1, 0),
            ("tls0", 1, 257),
            ("tls0", True, 2),
            ("", 1, 2),
            ("tls,0", 1, 2),
            ("tls0", 1, True),
        ]

        for args in invalid_cases:
            with self.subTest(args=args):
                with self.assertRaises(ValueError):
                    serialize(*args)

    def test_main_loop_supplies_integer_tls_timestamp(self):
        source = BRIDGE_PATH.read_text(encoding="utf-8")
        tree = ast.parse(source)

        main_node = next(
            node for node in tree.body
            if isinstance(node, ast.FunctionDef)
            and node.name == "main"
        )

        calls = [
            node for node in ast.walk(main_node)
            if isinstance(node, ast.Call)
            and isinstance(node.func, ast.Name)
            and node.func.id == "publish_traffic_light_updates"
        ]

        self.assertEqual(len(calls), 1)
        call = calls[0]

        self.assertEqual(
            [ast.unparse(argument) for argument in call.args],
            [
                "sock",
                "selected_tls",
                "controlled_links",
                "sim_time_us",
            ],
        )

        keywords = {
            keyword.arg: ast.unparse(keyword.value)
            for keyword in call.keywords
        }

        self.assertEqual(keywords.get("timing_metrics"), "timing_metrics")
        self.assertEqual(
            keywords.get("metrics_timestamp_us"),
            "timestamp_us",
        )

        self.assertIn(
            'step_end_message = f"SUMO_STEP_END,{timestamp_us}"',
            source,
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
