#!/usr/bin/env python3
"""Explicit SREM scenario mapping for the controlled SUMO source.

Every semantic field (TLS/link/lane, role, request type, ETA, duration) comes
from an explicit scenario intent and is validated against the profile map.
TraCI identifiers are never used as ITS identities and are never serialised.
"""

import json
from pathlib import Path


PREFIX = "SUMO_SREM_REQUEST"


def load_profile(path):
    payload = json.loads(Path(path).read_text(encoding="utf-8"))
    if payload.get("profile_version") != 1:
        raise ValueError("Unsupported SREM SUMO profile version")
    if not isinstance(payload.get("traffic_lights"), dict):
        raise ValueError("Profile has no traffic_lights map")
    if not isinstance(payload.get("roles"), list):
        raise ValueError("Profile has no roles list")
    return payload


def load_scenario(path):
    payload = json.loads(Path(path).read_text(encoding="utf-8"))
    if payload.get("scenario_version") != 1:
        raise ValueError("Unsupported SREM SUMO scenario version")
    intents = payload.get("intents")
    if not isinstance(intents, list) or not intents:
        raise ValueError("Scenario has no intents")
    return payload


def _integer(value, low, high, name):
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{name} must be an integer")
    if not low <= value <= high:
        raise ValueError(f"{name} outside range")
    return value


def validate_intent(profile, intent):
    if not isinstance(intent, dict):
        raise ValueError("intent must be an object")

    tls_id = intent.get("tls_id")
    if not isinstance(tls_id, str) or not tls_id:
        raise ValueError("tls_id must be a non-empty string")
    if any(char in tls_id for char in (",", "\r", "\n", "\x00")):
        raise ValueError("tls_id contains a delimiter")

    tls = profile["traffic_lights"].get(tls_id)
    if tls is None:
        raise ValueError(f"unknown_tls:{tls_id}")

    link_index = _integer(intent.get("link_index"), 0, 255, "link_index")
    links = tls.get("links", {})
    lane_map = links.get(str(link_index))
    if lane_map is None:
        raise ValueError(f"unmapped_link:{tls_id}:{link_index}")

    role = _integer(intent.get("role"), 0, 65535, "role")
    if role not in profile["roles"]:
        raise ValueError(f"invalid_role:{role}")

    request_type = _integer(
        intent.get("request_type"), 1, 3, "request_type"
    )

    eta = intent.get("eta")
    eta_minute = ""
    eta_second = ""
    if eta is not None:
        if not isinstance(eta, dict):
            raise ValueError("eta must be an object or null")
        eta_minute = str(_integer(
            eta.get("minute"), 0, 527039, "eta.minute"
        ))
        eta_second = str(_integer(
            eta.get("second"), 0, 59999, "eta.second"
        ))

    duration = intent.get("duration_ms")
    duration_text = ""
    if duration is not None:
        duration_text = str(_integer(
            duration, 0, 65535, "duration_ms"
        ))

    outbound_lane = lane_map.get("outbound_lane", "")
    if outbound_lane not in ("", None):
        outbound_lane = str(_integer(
            outbound_lane, 0, 255, "outbound_lane"
        ))
    else:
        outbound_lane = ""

    return {
        "tls_id": tls_id,
        "link_index": link_index,
        "role": role,
        "request_type": request_type,
        "eta_minute": eta_minute,
        "eta_second": eta_second,
        "duration_ms": duration_text,
        "intersection_id": _integer(
            tls.get("intersection_id"), 0, 65535, "intersection_id"
        ),
        "region": tls.get("region", ""),
        "inbound_lane": _integer(
            lane_map.get("inbound_lane"), 0, 255, "inbound_lane"
        ),
        "outbound_lane": outbound_lane,
    }


def serialize_srem_request(timestamp_us, validated):
    if isinstance(timestamp_us, bool) or not isinstance(timestamp_us, int):
        raise ValueError("timestamp_us must be an integer")
    if not 0 <= timestamp_us <= (1 << 64) - 1:
        raise ValueError("timestamp_us outside uint64 range")

    tls_id = validated["tls_id"]
    if any(char in tls_id for char in (",", "\r", "\n", "\x00")):
        raise ValueError("tls_id contains a delimiter")

    return (
        f"{PREFIX},"
        f"{timestamp_us},"
        f"{tls_id},"
        f"{validated['link_index']},"
        f"{validated['role']},"
        f"{validated['request_type']},"
        f"{validated['eta_minute']},"
        f"{validated['eta_second']},"
        f"{validated['duration_ms']}"
    )


def build_request_record(profile, intent, timestamp_us):
    validated = validate_intent(profile, intent)
    return serialize_srem_request(timestamp_us, validated)


def validate_controlled_links(profile, tls_id, controlled_links):
    """Check the mapped link indices exist in the TraCI TLS link table."""
    tls = profile["traffic_lights"].get(tls_id)
    if tls is None:
        raise ValueError(f"unknown_tls:{tls_id}")
    if not isinstance(controlled_links, (list, tuple)):
        raise ValueError(f"no_controlled_links:{tls_id}")

    mapped = []
    for key in tls.get("links", {}):
        link_index = _integer(int(key), 0, 255, "link_index")
        if link_index >= len(controlled_links):
            raise ValueError(
                f"traci_link_out_of_range:{tls_id}:{link_index}:"
                f"{len(controlled_links)}"
            )
        mapped.append(link_index)

    if not mapped:
        raise ValueError(f"no_mapped_links:{tls_id}")
    return sorted(mapped)
