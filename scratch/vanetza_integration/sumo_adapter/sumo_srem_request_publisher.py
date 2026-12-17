#!/usr/bin/env python3
"""Publish explicit SUMO SREM intents as SUMO_SREM_REQUEST UDP records.

No priority, role, lane or ETA is inferred from TraCI identifiers. Every
semantic field comes from the scenario intent and is checked against the
explicit TLS/link/lane profile before any datagram is sent. The simulation
clock is read from TraCI, never from wall time.
"""

import argparse
import socket
import sys
from pathlib import Path

import traci

_ADAPTER_DIR = str(Path(__file__).resolve().parent)
if _ADAPTER_DIR not in sys.path:
    sys.path.insert(0, _ADAPTER_DIR)

from sumo_srem_request_mapper import (  # noqa: E402
    PREFIX,
    build_request_record,
    load_profile,
    load_scenario,
    serialize_srem_request,
    validate_controlled_links,
    validate_intent,
)


def publish_srem_request(sock, profile, intent, timestamp_us,
                         simulation_time):
    """Validate and send one intent. Returns False without sending on error."""
    try:
        if simulation_time < 0:
            raise ValueError("negative simulation time")
        if round(float(simulation_time) * 1_000_000) != timestamp_us:
            raise ValueError("simulation clock mismatch")
        validated = validate_intent(profile, intent)
        message = serialize_srem_request(timestamp_us, validated)
    except (ValueError, TypeError, KeyError) as error:
        print(f"[SUMO_SREM_REJECT] reason={error}", file=sys.stderr)
        return False

    sock.sendto(
        message.encode("ascii"),
        (
            profile.get("udp_ip", "127.0.0.1"),
            int(profile.get("udp_port", 7400)),
        ),
    )
    print(f"SUMO -> NS3 | {message}")
    return True


def parse_args():
    parser = argparse.ArgumentParser(
        description="Publish explicit SUMO SREM intents as UDP records"
    )
    parser.add_argument("--profile", required=True)
    parser.add_argument("--scenario", required=True)
    parser.add_argument("--sumo-binary", default="/usr/bin/sumo")
    parser.add_argument("--sumo-config", default=None)
    parser.add_argument("--udp-ip", default=None)
    parser.add_argument("--udp-port", type=int, default=None)
    parser.add_argument("--sim-steps", type=int, default=420)
    parser.add_argument("--step-length", type=float, default=0.1)
    return parser.parse_args()


def main():
    args = parse_args()
    profile = load_profile(args.profile)
    scenario = load_scenario(args.scenario)

    if args.udp_ip:
        profile["udp_ip"] = args.udp_ip
    if args.udp_port is not None:
        profile["udp_port"] = args.udp_port

    sumo_config = args.sumo_config or scenario.get("sumo_config")
    if not sumo_config:
        raise ValueError("SUMO config path missing")

    traci.start([
        args.sumo_binary,
        "-c",
        sumo_config,
        "--step-length",
        str(args.step_length),
        "--no-step-log",
        "true",
    ])

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        tls_ids = set(traci.trafficlight.getIDList())
        referenced_tls = {intent["tls_id"] for intent in scenario["intents"]}
        for tls_id in sorted(referenced_tls):
            if tls_id not in tls_ids:
                raise RuntimeError(
                    f"Requested TLS {tls_id!r} not present in SUMO"
                )
            validate_controlled_links(
                profile,
                tls_id,
                traci.trafficlight.getControlledLinks(tls_id),
            )

        for _ in range(args.sim_steps):
            simulation_time = float(traci.simulation.getTime())
            timestamp_us = round(simulation_time * 1_000_000)
            for intent in scenario["intents"]:
                at_us = round(float(intent["at_step"]) * 1_000_000)
                if at_us != timestamp_us:
                    continue
                publish_srem_request(
                    sock,
                    profile,
                    intent,
                    timestamp_us,
                    simulation_time,
                )
            traci.simulationStep()
    finally:
        sock.close()
        traci.close()


if __name__ == "__main__":
    main()
