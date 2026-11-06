#!/usr/bin/env python3

from pathlib import Path
import sys

INTEGRATION_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(INTEGRATION_DIR))

from v2x_bridge_15 import DenmHazardDetector


def expect(condition, message):
    if not condition:
        print(f"FAIL {message}")
        return False

    print(f"PASS {message}")
    return True


def main():
    print("===== DENM HAZARD DETECTOR TEST =====")

    detector = DenmHazardDetector()

    ok = True

    event = detector.evaluate(
        vehicle_id="veh0",
        x=100.0,
        y=200.0,
        speed=0.5,
        accel=0.0,
        timestamp_us=1_000_000,
    )

    ok &= expect(
        event is not None,
        "stopped vehicle creates a DENM event"
    )

    if event is not None:
        ok &= expect(
            event["event_type"] == "DETECTED",
            "initial hazard is DETECTED"
        )

        first_event_id = event["event_id"]

        ok &= expect(
            event["vehicle_id"] == "veh0",
            "vehicle ID is preserved"
        )

        ok &= expect(
            event["x"] == 100.0 and event["y"] == 200.0,
            "event position is captured"
        )

        repeated = detector.evaluate(
            vehicle_id="veh0",
            x=101.0,
            y=201.0,
            speed=0.4,
            accel=0.0,
            timestamp_us=1_100_000,
        )

        ok &= expect(
            repeated is None,
            "same active hazard is not emitted every simulation step"
        )

        second = detector.evaluate(
            vehicle_id="veh1",
            x=300.0,
            y=400.0,
            speed=0.2,
            accel=0.0,
            timestamp_us=1_200_000,
        )

        ok &= expect(
            second is not None,
            "second vehicle gets an independent event"
        )

        if second is not None:
            ok &= expect(
                second["event_id"] != first_event_id,
                "different vehicle gets a different event ID"
            )

    ok &= expect(
        detector.active_event_count() == 2,
        "two active vehicle events are tracked independently"
    )

    print(
        f"DENM_HAZARD_DETECTOR_EXIT={0 if ok else 1}"
    )

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
