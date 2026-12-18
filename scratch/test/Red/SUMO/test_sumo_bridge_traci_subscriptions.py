#!/usr/bin/env python3
import ast
import importlib.util
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[4]
BRIDGE_PATH = ROOT / "scratch/sumo/current/integration/v2x_bridge_16.py"

C = types.SimpleNamespace(
    VAR_POSITION=0x42,
    VAR_SPEED=0x40,
    VAR_ANGLE=0x43,
    VAR_ACCELERATION=0x72,
    TL_CURRENT_PROGRAM=0x29,
    TL_PHASE_INDEX=0x22,
    TL_CURRENT_PHASE=0x28,
    TL_PHASE_DURATION=0x24,
    TL_NEXT_SWITCH=0x2D,
    TL_RED_YELLOW_GREEN_STATE=0x20,
)


class FakeVehicle:
    def __init__(self):
        self.calls = []
        self.subscribe_calls = []
        self.unsubscribe_calls = []
        self.results = {}
        self.fail_subscribe = False

    def getPosition(self, vehicle_id):
        self.calls.append(("getPosition", vehicle_id))
        return (12.5, 23.5)

    def getSpeed(self, vehicle_id):
        self.calls.append(("getSpeed", vehicle_id))
        return 7.25

    def getAngle(self, vehicle_id):
        self.calls.append(("getAngle", vehicle_id))
        return 91.0

    def getAcceleration(self, vehicle_id):
        self.calls.append(("getAcceleration", vehicle_id))
        return -0.75

    def subscribe(self, vehicle_id, variables):
        self.calls.append(("subscribe", vehicle_id))
        if self.fail_subscribe:
            raise RuntimeError("subscription unavailable")
        self.subscribe_calls.append((vehicle_id, tuple(variables)))

    def unsubscribe(self, vehicle_id):
        self.calls.append(("unsubscribe", vehicle_id))
        self.unsubscribe_calls.append(vehicle_id)

    def getSubscriptionResults(self, vehicle_id):
        self.calls.append(("getSubscriptionResults", vehicle_id))
        return self.results.get(vehicle_id)


class FakeTrafficLight:
    def __init__(self):
        self.calls = []
        self.subscribe_calls = []
        self.results = None
        self.fail_subscribe = False

    def getProgram(self, tls_id):
        self.calls.append("getProgram")
        return 2

    def getPhase(self, tls_id):
        self.calls.append("getPhase")
        return 1

    def getPhaseDuration(self, tls_id):
        self.calls.append("getPhaseDuration")
        return 82.0

    def getNextSwitch(self, tls_id):
        self.calls.append("getNextSwitch")
        return 262.0

    def getRedYellowGreenState(self, tls_id):
        self.calls.append("getRedYellowGreenState")
        return "Gr"

    def subscribe(self, tls_id, variables):
        self.calls.append("subscribe")
        if self.fail_subscribe:
            raise RuntimeError("TLS subscription unavailable")
        self.subscribe_calls.append((tls_id, tuple(variables)))

    def getSubscriptionResults(self, tls_id):
        self.calls.append("getSubscriptionResults")
        return self.results


class FakeSimulation:
    @staticmethod
    def convertGeo(x, y):
        return (-8.4, 41.4)


class FakeSocket:
    def __init__(self):
        self.sent = []

    def sendto(self, payload, address):
        self.sent.append((payload, address))
        return len(payload)


def vehicle_result(
    position=(12.5, 23.5),
    speed=7.25,
    angle=91.0,
    acceleration=-0.75,
):
    return {
        C.VAR_POSITION: position,
        C.VAR_SPEED: speed,
        C.VAR_ANGLE: angle,
        C.VAR_ACCELERATION: acceleration,
    }


def tls_result(
    program="2",
    phase=1,
    phase_duration=82.0,
    next_switch=262.0,
    ryg="Gr",
):
    return {
        C.TL_CURRENT_PROGRAM: program,
        C.TL_CURRENT_PHASE: phase,
        C.TL_PHASE_DURATION: phase_duration,
        C.TL_NEXT_SWITCH: next_switch,
        C.TL_RED_YELLOW_GREEN_STATE: ryg,
    }


class TestSumoBridgeTraciSubscriptions(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        if not BRIDGE_PATH.is_file():
            raise RuntimeError(f"Bridge ausente: {BRIDGE_PATH}")

        cls.fake_vehicle = FakeVehicle()
        cls.fake_tls = FakeTrafficLight()

        traci_stub = types.ModuleType("traci")
        traci_stub.constants = C
        traci_stub.vehicle = cls.fake_vehicle
        traci_stub.trafficlight = cls.fake_tls
        traci_stub.simulation = FakeSimulation()

        spec = importlib.util.spec_from_file_location(
            "v2x_bridge_traci_subscription_contract",
            BRIDGE_PATH,
        )
        cls.bridge = importlib.util.module_from_spec(spec)

        with patch.dict(sys.modules, {"traci": traci_stub}):
            sys.modules[spec.name] = cls.bridge
            spec.loader.exec_module(cls.bridge)

    def setUp(self):
        self.fake_vehicle.calls.clear()
        self.fake_vehicle.subscribe_calls.clear()
        self.fake_vehicle.unsubscribe_calls.clear()
        self.fake_vehicle.results.clear()
        self.fake_vehicle.fail_subscribe = False

        self.fake_tls.calls.clear()
        self.fake_tls.subscribe_calls.clear()
        self.fake_tls.results = None
        self.fake_tls.fail_subscribe = False

    def require_helper(self, name):
        helper = getattr(self.bridge, name, None)
        self.assertTrue(
            callable(helper),
            f"Bridge helper {name}() is missing",
        )
        return helper

    def test_vehicle_subscription_variables_are_exact(self):
        variables = self.require_helper(
            "_vehicle_subscription_variables"
        )()

        self.assertEqual(
            tuple(variables),
            (
                C.VAR_POSITION,
                C.VAR_SPEED,
                C.VAR_ANGLE,
                C.VAR_ACCELERATION,
            ),
        )

    def test_tls_subscription_uses_readable_current_phase(self):
        variables = self.require_helper(
            "_traffic_light_subscription_variables"
        )()

        self.assertEqual(
            tuple(variables),
            (
                C.TL_CURRENT_PROGRAM,
                C.TL_CURRENT_PHASE,
                C.TL_PHASE_DURATION,
                C.TL_NEXT_SWITCH,
                C.TL_RED_YELLOW_GREEN_STATE,
            ),
        )
        self.assertNotIn(C.TL_PHASE_INDEX, variables)

    def test_vehicle_subscription_sample_is_decoded(self):
        sample = self.require_helper(
            "_read_vehicle_subscription_sample"
        )(vehicle_result())

        self.assertEqual(
            sample,
            {
                "position": (12.5, 23.5),
                "speed": 7.25,
                "angle": 91.0,
                "acceleration": -0.75,
            },
        )

    def test_incomplete_or_invalid_vehicle_sample_is_rejected(self):
        reader = self.require_helper(
            "_read_vehicle_subscription_sample"
        )

        self.assertIsNone(reader(None))
        self.assertIsNone(reader({C.VAR_POSITION: (1.0, 2.0)}))
        self.assertIsNone(reader(vehicle_result(speed=float("nan"))))
        self.assertIsNone(reader(vehicle_result(speed=-1.0)))
        self.assertIsNone(reader(vehicle_result(position=(1.0,))))

    def test_existing_vehicle_uses_current_subscription_result(self):
        subscribed = {"veh0"}
        sample = self.require_helper(
            "_resolve_vehicle_sample"
        )(
            "veh0",
            vehicle_result(position=(50.0, 60.0), speed=4.0),
            subscribed,
            logical_time_us=200_000,
        )

        self.assertEqual(sample["position"], (50.0, 60.0))
        self.assertEqual(sample["speed"], 4.0)
        self.assertEqual(self.fake_vehicle.calls, [])
        self.assertEqual(self.fake_vehicle.subscribe_calls, [])

    def test_new_vehicle_uses_direct_sample_then_subscribes_once(self):
        subscribed = set()

        resolve = self.require_helper("_resolve_vehicle_sample")

        first = resolve(
            "veh-new", None, subscribed, logical_time_us=100_000
        )

        self.assertEqual(first["position"], (12.5, 23.5))
        self.assertEqual(first["speed"], 7.25)
        self.assertIn("veh-new", subscribed)

        direct_calls = [
            call[0] for call in self.fake_vehicle.calls
            if call[0].startswith("get")
        ]
        self.assertEqual(
            direct_calls,
            [
                "getPosition",
                "getSpeed",
                "getAngle",
                "getAcceleration",
            ],
        )
        self.assertEqual(
            self.fake_vehicle.subscribe_calls,
            [(
                "veh-new",
                (
                    C.VAR_POSITION,
                    C.VAR_SPEED,
                    C.VAR_ANGLE,
                    C.VAR_ACCELERATION,
                ),
            )],
        )

        self.fake_vehicle.calls.clear()

        second = resolve(
            "veh-new",
            vehicle_result(position=(30.0, 40.0)),
            subscribed,
            logical_time_us=200_000,
        )

        self.assertEqual(second["position"], (30.0, 40.0))
        self.assertEqual(self.fake_vehicle.calls, [])

    def test_missing_subscription_result_falls_back_without_stale_sample(self):
        subscribed = {"veh0"}
        resolve = self.require_helper("_resolve_vehicle_sample")

        sample = resolve(
            "veh0",
            None,
            subscribed,
            logical_time_us=300_000,
        )

        self.assertEqual(sample["position"], (12.5, 23.5))
        self.assertEqual(sample["speed"], 7.25)
        self.assertEqual(subscribed, {"veh0"})
        self.assertEqual(self.fake_vehicle.subscribe_calls, [])

        direct_calls = [
            call[0] for call in self.fake_vehicle.calls
            if call[0].startswith("get")
        ]
        self.assertEqual(
            direct_calls,
            [
                "getPosition",
                "getSpeed",
                "getAngle",
                "getAcceleration",
            ],
        )

    def test_failed_vehicle_subscription_preserves_direct_fallback(self):
        subscribed = set()
        self.fake_vehicle.fail_subscribe = True

        sample = self.require_helper(
            "_resolve_vehicle_sample"
        )(
            "veh-fail",
            None,
            subscribed,
            logical_time_us=100_000,
        )

        self.assertEqual(sample["position"], (12.5, 23.5))
        self.assertNotIn("veh-fail", subscribed)

    def test_departed_vehicle_is_unsubscribed_and_removed(self):
        subscribed = {"veh0", "veh-departed", "veh-other"}

        self.require_helper(
            "_remove_departed_vehicle_subscriptions"
        )(
            {"veh0", "veh-other"},
            subscribed,
        )

        self.assertEqual(subscribed, {"veh0", "veh-other"})
        self.assertEqual(
            self.fake_vehicle.unsubscribe_calls,
            ["veh-departed"],
        )

    def test_tls_subscription_variables_are_registered(self):
        result = self.require_helper(
            "_register_traffic_light_subscription"
        )("tls0")

        self.assertTrue(result)
        self.assertEqual(
            self.fake_tls.subscribe_calls,
            [(
                "tls0",
                (
                    C.TL_CURRENT_PROGRAM,
                    C.TL_CURRENT_PHASE,
                    C.TL_PHASE_DURATION,
                    C.TL_NEXT_SWITCH,
                    C.TL_RED_YELLOW_GREEN_STATE,
                ),
            )],
        )

    def test_tls_subscription_sample_is_decoded(self):
        sample = self.require_helper(
            "_read_traffic_light_subscription_sample"
        )(tls_result(), expected_link_count=2)

        self.assertEqual(
            sample,
            {
                "program_id": 2,
                "phase_index": 1,
                "phase_duration": 82.0,
                "next_switch": 262.0,
                "ryg": "Gr",
            },
        )

    def test_incomplete_or_invalid_tls_sample_is_rejected(self):
        reader = self.require_helper(
            "_read_traffic_light_subscription_sample"
        )

        self.assertIsNone(reader(None, expected_link_count=2))
        self.assertIsNone(
            reader(
                {C.TL_CURRENT_PROGRAM: "2"},
                expected_link_count=2,
            )
        )
        self.assertIsNone(
            reader(
                tls_result(phase_duration=float("nan")),
                expected_link_count=2,
            )
        )
        self.assertIsNone(
            reader(
                tls_result(next_switch=-1.0),
                expected_link_count=2,
            )
        )
        self.assertIsNone(
            reader(tls_result(ryg="G"), expected_link_count=2)
        )

    def test_tls_publisher_uses_subscription_without_direct_getters(self):
        sock = FakeSocket()
        links = (
            (("in0", "out0", "via0"),),
            (("in1", "out1", "via1"),),
        )

        result = self.bridge.publish_traffic_light_updates(
            sock,
            "tls0",
            links,
            100_000,
            subscription_results=tls_result(),
        )

        self.assertEqual(result, 2)
        self.assertEqual(self.fake_tls.calls, [])
        self.assertEqual(len(sock.sent), 3)

        records = [
            payload.decode("utf-8")
            for payload, _ in sock.sent
        ]

        self.assertIn(
            "SUMO_TLS,tls0,0,G,1,82.000000,262.000000,2,0.100000",
            records,
        )
        self.assertIn(
            "SUMO_TLS,tls0,1,r,1,82.000000,262.000000,2,0.100000",
            records,
        )
        self.assertIn(
            "SUMO_TLS_STEP_END,tls0,100000,2",
            records,
        )

    def test_failed_tls_subscription_keeps_direct_fallback_available(self):
        self.fake_tls.fail_subscribe = True

        result = self.require_helper(
            "_register_traffic_light_subscription"
        )("tls0")

        self.assertFalse(result)
        self.assertEqual(self.fake_tls.subscribe_calls, [])

    def test_main_wires_vehicle_and_tls_subscription_lifecycle(self):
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
        ]

        helper_names = {
            node.func.id
            for node in calls
            if isinstance(node.func, ast.Name)
        }

        self.assertIn(
            "_register_traffic_light_subscription",
            helper_names,
        )

        vehicle_calls = [
            node for node in calls
            if isinstance(node.func, ast.Name)
            and node.func.id == "publish_vehicle_updates"
        ]
        # main() publishes once per cycle and once more to close lifecycle
        # state during normal shutdown. Both calls must receive the registry.
        self.assertEqual(len(vehicle_calls), 2)
        for vehicle_call in vehicle_calls:
            self.assertTrue(
                any(
                    keyword.arg == "subscribed_vehicle_ids"
                    and isinstance(keyword.value, ast.Name)
                    and keyword.value.id == "subscribed_vehicle_ids"
                    for keyword in vehicle_call.keywords
                ),
                "main() must pass the vehicle subscription registry "
                "to both publication paths",
            )

        tls_calls = [
            node for node in calls
            if isinstance(node.func, ast.Name)
            and node.func.id == "publish_traffic_light_updates"
        ]
        self.assertEqual(len(tls_calls), 1)

        self.assertTrue(
            any(
                keyword.arg == "subscription_results"
                for keyword in tls_calls[0].keywords
            ),
            "main() must pass the current TLS subscription result",
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
