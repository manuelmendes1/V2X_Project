#!/usr/bin/env python3

from pathlib import Path
import sys

INTEGRATION_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(INTEGRATION_DIR))

from v2x_bridge_15 import serialize_denm_event


def expect(condition, message):
    if not condition:
        print(f"FAIL {message}")
        return False

    print(f"PASS {message}")
    return True


def main():
    print("===== DENM EVENT SERIALIZATION TEST =====")

    event = {
        "vehicle_id": "veh0",
        "event_id": "event-0001",
        "event_type": "DETECTED",
        "x": 123.4,
        "y": 456.7,
        "cause_code": 81,
        "relevance_distance": 1000.0,
        "validity_ms": 5000,
        "timestamp_us": 2100000,
        "reason": "hard_brake",
    }

    message = serialize_denm_event(event)

    expected = (
        "DENM_EVENT,veh0,event-0001,DETECTED,"
        "123.400,456.700,81,1000.0,5000,2100000,hard_brake"
    )

    ok = True

    ok &= expect(
        message == expected,
        "DENM_EVENT serialization matches the C++ protocol"
    )

    ok &= expect(
        message.startswith("DENM_EVENT,"),
        "message has DENM_EVENT discriminator"
    )

    fields = message.split(",")

    ok &= expect(
        len(fields) == 11,
        "DENM_EVENT contains exactly 11 fields"
    )

    ok &= expect(
        fields[1] == "veh0",
        "vehicle ID is serialized"
    )

    ok &= expect(
        fields[2] == "event-0001",
        "event ID is serialized"
    )

    ok &= expect(
        fields[3] == "DETECTED",
        "event type is serialized"
    )

    ok &= expect(
        fields[4] == "123.400" and
        fields[5] == "456.700",
        "event position is serialized with three decimals"
    )

    ok &= expect(
        fields[9] == "2100000",
        "simulation timestamp is serialized"
    )

    ok &= expect(
        fields[10] == "hard_brake",
        "reason is serialized"
    )

    print(
        f"DENM_EVENT_SERIALIZATION_EXIT={0 if ok else 1}"
    )

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
