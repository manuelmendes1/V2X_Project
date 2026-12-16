#!/usr/bin/env python3
import os
import math
import traci
import socket
import time
from dataclasses import dataclass
from datetime import datetime

# ===============================
# CONFIGURAÇÃO
# ===============================

SUMO_CFG = os.environ.get("V2X_SUMO_CFG", "../scenario/simple.sumocfg")
TLS_ID = os.environ.get("V2X_TLS_ID") or None
SUMO_BINARY = os.environ.get("V2X_SUMO_BINARY", "sumo")
STEP_LENGTH = float(os.environ.get("V2X_SUMO_STEP_LENGTH", "0.1"))
SIM_TIME = float(os.environ.get("V2X_SUMO_SIM_TIME", "30"))
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400
SUMO_BRIDGE_IP = "127.0.0.1"
SUMO_BRIDGE_PORT = 7000
NS3_TIMEOUT = 0.1

# ===============================
# FUNÇÕES AUXILIARES
# ===============================
def create_bridge_socket():
    """Create the UDP socket on the stable ns-3 return endpoint."""
    bridge_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        bridge_socket.bind((SUMO_BRIDGE_IP, SUMO_BRIDGE_PORT))
    except OSError:
        bridge_socket.close()
        raise
    return bridge_socket


def log(msg):
    now = datetime.now().strftime("%H:%M:%S.%f")[:-3]
    print(f"[{now}] {msg}")



def _validate_tls_id(tls_id):
    if (
        not isinstance(tls_id, str)
        or not tls_id.strip()
        or any(char in tls_id for char in (",", "\r", "\n", "\x00"))
    ):
        raise ValueError(f"Invalid TLS identifier: {tls_id!r}")
    return tls_id


def _validate_tls_timestamp_us(timestamp_us):
    if isinstance(timestamp_us, bool) or not isinstance(timestamp_us, int):
        raise ValueError("TLS timestamp must be an integer number of microseconds")
    if timestamp_us < 0 or timestamp_us > (1 << 64) - 1:
        raise ValueError("TLS timestamp is outside uint64 range")
    return timestamp_us


def _format_tls_simulation_time_us(timestamp_us):
    timestamp_us = _validate_tls_timestamp_us(timestamp_us)
    seconds, microseconds = divmod(timestamp_us, 1_000_000)
    return f"{seconds}.{microseconds:06d}"


def _format_tls_simulation_time(value):
    # Preserve an already exact six-decimal representation. This is important
    # for timestamps constructed from integer microseconds.
    if isinstance(value, str):
        parts = value.split(".")
        if (
            len(parts) == 2
            and parts[0].isdigit()
            and len(parts[1]) == 6
            and parts[1].isdigit()
        ):
            timestamp_us = int(parts[0]) * 1_000_000 + int(parts[1])
            _validate_tls_timestamp_us(timestamp_us)
            return value

    if isinstance(value, bool):
        raise ValueError("TLS simulation time cannot be boolean")

    try:
        numeric_time = float(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError("Invalid TLS simulation time") from exc

    if not (numeric_time >= 0 and numeric_time < float("inf")):
        raise ValueError("TLS simulation time must be finite and non-negative")

    scaled = numeric_time * 1_000_000
    if scaled > (1 << 64) - 1:
        raise ValueError("TLS simulation time is outside uint64 range")

    timestamp_us = int(round(scaled))
    _validate_tls_timestamp_us(timestamp_us)
    return _format_tls_simulation_time_us(timestamp_us)


def serialize_tls_step_complete(tls_id, timestamp_us, expected_link_count):
    _validate_tls_id(tls_id)
    timestamp_us = _validate_tls_timestamp_us(timestamp_us)

    if (
        isinstance(expected_link_count, bool)
        or not isinstance(expected_link_count, int)
        or not 1 <= expected_link_count <= 256
    ):
        raise ValueError("TLS expected link count must be an integer in [1, 256]")

    return (
        f"SUMO_TLS_STEP_END,{tls_id},"
        f"{timestamp_us},{expected_link_count}"
    )

def serialize_tls_message(
    tls_id,
    link_index,
    raw_state,
    phase_index,
    phase_duration,
    next_switch,
    program_id,
    simulation_time,
):
    """Serialize one TLS observation using the C++ SUMO_TLS contract."""
    if not isinstance(tls_id, str) or not tls_id or "," in tls_id:
        raise ValueError("TLS ID must be non-empty and contain no comma")

    if isinstance(link_index, bool) or not isinstance(link_index, int):
        raise ValueError("TLS link index must be an integer")
    if not 0 <= link_index <= 255:
        raise ValueError("TLS link index must be in 0..255")

    if not isinstance(raw_state, str) or len(raw_state) != 1:
        raise ValueError("TLS raw state must be one character")
    if raw_state.isspace() or "," in raw_state:
        raise ValueError("TLS raw state must not be whitespace or a comma")

    if phase_index < 0 or program_id < 0:
        raise ValueError("TLS phase and program IDs must be non-negative")

    return (
        "SUMO_TLS,"
        f"{tls_id},"
        f"{link_index},"
        f"{raw_state},"
        f"{int(phase_index)},"
        f"{float(phase_duration):.6f},"
        f"{float(next_switch):.6f},"
        f"{int(program_id)},"
        f"{_format_tls_simulation_time(simulation_time)}"
    )



def should_continue_simulation(
    min_expected_number,
    tls_enabled,
    sim_time,
    sim_time_limit,
):
    """With TLS, enforce the time limit; otherwise preserve vehicle-driven execution."""
    if tls_enabled:
        return sim_time < sim_time_limit

    return min_expected_number > 0


def should_continue_simulation_us(
    min_expected_number,
    tls_enabled,
    sim_time_us,
    sim_time_limit_us,
):
    """Use integer microseconds for the TLS time boundary.

    Without TLS, retain the existing vehicle-driven termination semantics.
    """
    if tls_enabled:
        return sim_time_us < sim_time_limit_us

    return min_expected_number > 0


def resolve_traffic_light_id(traffic_light_ids, configured_tls_id):
    """Resolve a configured TLS ID without guessing among multiple signals."""
    available = list(traffic_light_ids)

    if configured_tls_id is not None:
        if configured_tls_id not in available:
            raise ValueError(
                f"Requested TLS {configured_tls_id!r} not present in "
                f"{available}"
            )
        return configured_tls_id

    if not available:
        return None

    if len(available) == 1:
        return available[0]

    raise ValueError(
        "SUMO exposes multiple traffic lights; set V2X_TLS_ID explicitly. "
        f"Available IDs: {available}"
    )


def publish_traffic_light_updates(
    sock, tls_id, controlled_links, simulation_time_us
):
    """Publish one complete, timestamp-consistent SUMO TLS batch."""
    _validate_tls_id(tls_id)
    timestamp_us = _validate_tls_timestamp_us(simulation_time_us)

    if not controlled_links:
        raise ValueError(f"TLS {tls_id!r} has no controlled links")

    expected_link_count = len(controlled_links)
    if expected_link_count > 256:
        raise ValueError(
            f"TLS {tls_id!r}: controlled-link count "
            f"{expected_link_count} exceeds 256"
        )

    # Validate the complete link structure before querying or sending.
    for link_index, links in enumerate(controlled_links):
        if not links:
            raise ValueError(
                f"TLS {tls_id!r}: linkIndex {link_index} has no "
                "controlled links"
            )

    program_id = int(traci.trafficlight.getProgram(tls_id))
    phase_index = int(traci.trafficlight.getPhase(tls_id))
    phase_duration = float(
        traci.trafficlight.getPhaseDuration(tls_id)
    )
    next_switch = float(traci.trafficlight.getNextSwitch(tls_id))
    ryg = traci.trafficlight.getRedYellowGreenState(tls_id)

    if program_id < 0 or phase_index < 0:
        raise ValueError(f"TLS {tls_id!r}: negative program or phase index")

    if not (
        phase_duration >= 0
        and phase_duration < float("inf")
        and next_switch >= 0
        and next_switch < float("inf")
    ):
        raise ValueError(
            f"TLS {tls_id!r}: invalid phase duration or next-switch time"
        )

    if not isinstance(ryg, str):
        raise ValueError(f"TLS {tls_id!r}: RYG state is not a string")

    if len(ryg) < expected_link_count:
        raise ValueError(
            f"TLS {tls_id!r}: RYG length {len(ryg)} is shorter than "
            f"controlled-link count {expected_link_count}"
        )

    simulation_time_text = _format_tls_simulation_time_us(timestamp_us)

    # Construct and validate every record before the first UDP send.
    records = []
    for link_index in range(expected_link_count):
        raw_state = ryg[link_index]

        message = serialize_tls_message(
            tls_id=tls_id,
            link_index=link_index,
            raw_state=raw_state,
            phase_index=phase_index,
            phase_duration=phase_duration,
            next_switch=next_switch,
            program_id=program_id,
            simulation_time=simulation_time_text,
        )

        records.append((link_index, raw_state, message))

    # Construct the completion marker before sending any part of the batch.
    completion_message = serialize_tls_step_complete(
        tls_id,
        timestamp_us,
        expected_link_count,
    )

    # Send all state records first. The receiver only commits after the
    # completion marker arrives with the expected count and timestamp.
    for link_index, raw_state, message in records:
        sock.sendto(
            message.encode("utf-8"),
            (NS3_UDP_IP, NS3_UDP_PORT),
        )

        log(
            f"[SUMO_TLS_PUBLISH] tls_id={tls_id}"
            f" link_index={link_index}"
            f" phase={phase_index}"
            f" state={raw_state}"
            f" sim_time={simulation_time_text}"
        )
        log(f"SUMO -> NS3 | {message}")

    sock.sendto(
        completion_message.encode("utf-8"),
        (NS3_UDP_IP, NS3_UDP_PORT),
    )
    log(f"SUMO -> NS3 | {completion_message}")

    return len(records)


_WGS84_CONVERSION_WARNING_EMITTED = False


def _validate_person_id(person_id):
    if (
        not isinstance(person_id, str)
        or not person_id
        or "," in person_id
        or "\r" in person_id
        or "\n" in person_id
    ):
        raise ValueError("SUMO person ID must be non-empty and CSV-safe")
    return person_id


def _validate_simulation_time_us(simulation_time_us):
    if (
        isinstance(simulation_time_us, bool)
        or not isinstance(simulation_time_us, int)
        or not 0 <= simulation_time_us <= (1 << 64) - 1
    ):
        raise ValueError("SUMO simulation timestamp must be uint64 microseconds")
    return simulation_time_us


def _validate_person_number(name, value):
    if isinstance(value, bool):
        raise ValueError(f"SUMO person {name} must be numeric")
    try:
        result = float(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError(f"SUMO person {name} must be numeric") from exc

    if not math.isfinite(result) or result == -1073741824.0:
        raise ValueError(f"SUMO person {name} is unavailable or non-finite")
    return result


def serialize_person_upsert(
    person_id, x, y, speed, angle_deg, simulation_time_us, sumo_vclass=None
):
    """Serialize one validated TraCI Person mobility sample."""
    person_id = _validate_person_id(person_id)
    x = _validate_person_number("x", x)
    y = _validate_person_number("y", y)
    speed = _validate_person_number("speed", speed)
    angle_deg = _validate_person_number("angle", angle_deg)
    timestamp_us = _validate_simulation_time_us(simulation_time_us)

    if speed < 0.0:
        raise ValueError("SUMO person speed must be non-negative")

    if sumo_vclass is not None and (
        not isinstance(sumo_vclass, str)
        or not sumo_vclass
        or any(character in sumo_vclass for character in (",", "\r", "\n", "\x00"))
    ):
        raise ValueError("SUMO person vClass must be a non-empty CSV-safe string")

    message = (
        "SUMO_PERSON,UPSERT,"
        f"{person_id},{x:.3f},{y:.3f},{speed:.3f},{angle_deg:.3f},"
        f"{timestamp_us}"
    )
    return message if sumo_vclass is None else f"{message},{sumo_vclass}"


def serialize_person_remove(person_id, simulation_time_us):
    """Serialize an explicit person removal event."""
    person_id = _validate_person_id(person_id)
    timestamp_us = _validate_simulation_time_us(simulation_time_us)
    return f"SUMO_PERSON,REMOVE,{person_id},{timestamp_us}"


def send_person_to_ns3(sock, person_id, simulation_time_us):
    """Read the TraCI Person domain and publish one UPSERT datagram."""
    position = traci.person.getPosition(person_id)
    if not isinstance(position, (tuple, list)) or len(position) != 2:
        raise ValueError("TraCI Person position must be an x/y pair")

    speed = traci.person.getSpeed(person_id)
    angle_deg = traci.person.getAngle(person_id)
    sumo_vclass = traci.person.getVehicleClass(person_id)
    message = serialize_person_upsert(
        person_id,
        position[0],
        position[1],
        speed,
        angle_deg,
        simulation_time_us,
        sumo_vclass=sumo_vclass,
    )
    sock.sendto(
        message.encode("utf-8"),
        (NS3_UDP_IP, NS3_UDP_PORT),
    )
    return True


def send_person_removal_to_ns3(sock, person_id, simulation_time_us):
    """Publish an explicit REMOVE event for a departed SUMO person."""
    message = serialize_person_remove(person_id, simulation_time_us)
    sock.sendto(
        message.encode("utf-8"),
        (NS3_UDP_IP, NS3_UDP_PORT),
    )
    return True


def publish_person_updates(
    sock, current_person_ids, previous_person_ids, simulation_time_us
):
    """Publish a full active-person snapshot and explicit departures.

    A person with a temporarily unavailable TraCI sample remains in the
    returned membership set, so missing mobility data cannot masquerade as
    a departure. A later simulation step retries the UPSERT.
    """
    timestamp_us = _validate_simulation_time_us(simulation_time_us)
    previous_ids = set(previous_person_ids)
    current_ids = set()

    for person_id in sorted(set(current_person_ids)):
        try:
            _validate_person_id(person_id)
        except ValueError as exc:
            log(
                f"[SUMO_PERSON] invalid identity skipped person_id={person_id!r} "
                f"reason={exc}"
            )
            continue

        # Keep valid IDs in the membership snapshot even when the mobility
        # sample is temporarily unavailable. The next step retries the sample
        # instead of interpreting it as a departure.
        current_ids.add(person_id)
        try:
            send_person_to_ns3(sock, person_id, timestamp_us)
        except ValueError as exc:
            log(
                f"[SUMO_PERSON] sample skipped person_id={person_id!r} "
                f"reason={exc}"
            )

    for person_id in sorted(previous_ids - current_ids):
        send_person_removal_to_ns3(sock, person_id, timestamp_us)

    return current_ids


def _validate_vehicle_id(vehicle_id):
    if (
        not isinstance(vehicle_id, str)
        or not vehicle_id
        or any(character in vehicle_id for character in (",", "\r", "\n", "\x00"))
    ):
        raise ValueError("SUMO vehicle ID must be non-empty and CSV-safe")
    return vehicle_id


def send_vehicle_to_ns3(sock, vid, simulation_time_us=None):
    vid = _validate_vehicle_id(vid)
    global _WGS84_CONVERSION_WARNING_EMITTED

    # Use the caller's batch timestamp when provided. The optional
    # fallback preserves compatibility with existing two-argument callers.
    if simulation_time_us is None:
        try:
            simulation_time_s = float(traci.simulation.getTime())
            if not math.isfinite(simulation_time_s) or simulation_time_s < 0:
                raise ValueError(
                    "SUMO simulation time must be finite and non-negative"
                )

            simulation_time_us = int(round(simulation_time_s * 1_000_000))
            if simulation_time_us > (1 << 64) - 1:
                raise ValueError(
                    "SUMO simulation time exceeds uint64 microseconds"
                )
        except Exception as exc:
            raise ValueError(
                f"SUMO simulation timestamp unavailable for {vid!r}"
            ) from exc
    else:
        simulation_time_us = _validate_simulation_time_us(simulation_time_us)

    # A failed TraCI read is a missing sample, not evidence of departure.
    try:
        pos = traci.vehicle.getPosition(vid)
        speed = float(traci.vehicle.getSpeed(vid))
        angle = float(traci.vehicle.getAngle(vid))
        accel = float(traci.vehicle.getAcceleration(vid))

        if (
            not isinstance(pos, (tuple, list))
            or len(pos) != 2
            or not all(math.isfinite(float(value)) for value in pos)
            or not all(math.isfinite(value) for value in (speed, angle, accel))
            or speed < 0.0
        ):
            raise ValueError("SUMO vehicle mobility sample is invalid")

        pos = (float(pos[0]), float(pos[1]))
    except Exception as exc:
        raise ValueError(
            f"SUMO vehicle sample unavailable for {vid!r}"
        ) from exc

    # Keep projected network coordinates x/y unchanged.
    # TraCI converts them to WGS84 longitude/latitude when available.
    geodetic_suffix = ""
    try:
        converted = traci.simulation.convertGeo(pos[0], pos[1])
        if not isinstance(converted, (tuple, list)) or len(converted) != 2:
            raise ValueError("convertGeo did not return a longitude/latitude pair")

        longitude_deg = float(converted[0])
        latitude_deg = float(converted[1])

        if (
            not math.isfinite(longitude_deg)
            or not math.isfinite(latitude_deg)
            or not -180.0 <= longitude_deg <= 180.0
            or not -90.0 <= latitude_deg <= 90.0
        ):
            raise ValueError("convertGeo returned invalid WGS84 coordinates")

        geodetic_suffix = f",{longitude_deg:.7f},{latitude_deg:.7f}"

    except Exception as exc:
        # Preserve the seven-field contract if geographic conversion fails.
        # Log the fallback once to avoid flooding logs on every vehicle step.
        if not _WGS84_CONVERSION_WARNING_EMITTED:
            log(
                "[SUMO_WGS84] Conversion unavailable; "
                "sending seven-field sample without geographic coordinates "
                f"(reason={type(exc).__name__})"
            )
            _WGS84_CONVERSION_WARNING_EMITTED = True

    # Fields 1-6: legacy vehicle state.
    # Field 7: logical SUMO time in microseconds.
    # Fields 8-9, when present: WGS84 longitude, latitude.
    # SUMO time is not an absolute ITS timestamp or wall-clock time.
    msg = (
        f"{vid},{pos[0]:.3f},{pos[1]:.3f},"
        f"{speed:.3f},{angle:.3f},{accel:.3f},{simulation_time_us}"
        f"{geodetic_suffix}"
    )
    sock.sendto(msg.encode(), (NS3_UDP_IP, NS3_UDP_PORT))
    log(f"SUMO -> NS3 | {msg}")

@dataclass(frozen=True)
class Ns3VehicleState:
    """Validated vehicle-state snapshot exported by the ns-3 serializer."""

    vehicle_id: str
    x: float
    y: float
    speed: float
    heading: float
    accel: float


def parse_ns3_vehicle_state(message: str) -> Ns3VehicleState:
    """
    Parse the six-field SumoSerializer contract:
    vehicle_id,x,y,speed,heading,accel.

    The return protocol has no timestamp or geographic-coordinate fields.
    """
    if not isinstance(message, str):
        raise ValueError("Vehicle-state message must be a string")

    fields = message.split(",")
    if len(fields) != 6:
        raise ValueError(
            f"Expected exactly 6 vehicle-state fields, received {len(fields)}"
        )

    vehicle_id = fields[0].strip()
    if not vehicle_id:
        raise ValueError("Vehicle ID must not be empty")

    numeric_names = ("x", "y", "speed", "heading", "accel")
    numeric_values = []

    for name, raw_value in zip(numeric_names, fields[1:]):
        try:
            value = float(raw_value)
        except (TypeError, ValueError) as exc:
            raise ValueError(
                f"Vehicle-state field '{name}' must be numeric"
            ) from exc

        if not math.isfinite(value):
            raise ValueError(
                f"Vehicle-state field '{name}' must be finite"
            )

        numeric_values.append(value)

    return Ns3VehicleState(
        vehicle_id=vehicle_id,
        x=numeric_values[0],
        y=numeric_values[1],
        speed=numeric_values[2],
        heading=numeric_values[3],
        accel=numeric_values[4],
    )


def handle_ns3_vehicle_state(state: Ns3VehicleState):
    """
    Observation-only handler for an ns-3 vehicle-state snapshot.

    This deliberately does not modify SUMO/TraCI vehicle state. SUMO remains
    the authoritative mobility source until an explicit control protocol
    defines otherwise.
    """
    log(
        "NS3 vehicle state accepted | "
        f"vehicle_id={state.vehicle_id},"
        f"x={state.x:.6f},"
        f"y={state.y:.6f},"
        f"speed={state.speed:.6f},"
        f"heading={state.heading:.6f},"
        f"accel={state.accel:.6f}"
    )


def receive_from_ns3(sock):
    """Drain available ns-3 datagrams and dispatch valid vehicle snapshots."""
    sock.setblocking(False)
    received = []

    # Drain the socket before dispatching so one invalid message cannot
    # prevent later datagrams in the same batch from being received.
    while True:
        try:
            data, addr = sock.recvfrom(1024)
        except BlockingIOError:
            break

        try:
            message = data.decode("utf-8")
        except UnicodeDecodeError:
            log("NS3 -> SUMO | rejected datagram: invalid UTF-8")
            continue

        received.append(message)

    for msg in received:
        # Preserve the established raw log contract used by E2E evidence.
        log(f"NS3 -> SUMO | {msg}")

        try:
            state = parse_ns3_vehicle_state(msg)
        except ValueError as exc:
            log(f"NS3 vehicle state rejected | reason={exc}")
            continue

        handle_ns3_vehicle_state(state)


def send_denm_event(sock, event):
    """
    Send one DENM scenario event to the ns-3 UDP endpoint.

    trigger_us is the logical SUMO simulation time.
    emit_monotonic_us is only for cross-process transport measurement.
    """
    message = serialize_denm_event(event)

    emit_monotonic_us = time.monotonic_ns() // 1000

    sock.sendto(
        message.encode(),
        (NS3_UDP_IP, NS3_UDP_PORT),
    )

    log(
        f"[DENM_EVENT_EMIT]"
        f" vehicle={event['vehicle_id']}"
        f" event={event['event_id']}"
        f" trigger_us={event['timestamp_us']}"
        f" emit_monotonic_us={emit_monotonic_us}"
    )

    log(f"SUMO -> NS3 | {message}")


def emit_denm_event_for_vehicle(
    sock,
    detector,
    vehicle_id,
    timestamp_us,
):
    """
    Evaluate the current SUMO state of one vehicle and emit a DENM
    only when the detector identifies a new hazard.
    """
    try:
        position = traci.vehicle.getPosition(vehicle_id)
        speed = traci.vehicle.getSpeed(vehicle_id)
        acceleration = traci.vehicle.getAcceleration(vehicle_id)
    except Exception as exc:
        raise ValueError(
            f"SUMO vehicle hazard sample unavailable for {vehicle_id!r}"
        ) from exc

    event = detector.evaluate(
        vehicle_id=vehicle_id,
        x=position[0],
        y=position[1],
        speed=speed,
        accel=acceleration,
        timestamp_us=timestamp_us,
    )

    if event is None:
        return False

    send_denm_event(sock, event)
    return True


def process_vehicle(
    sock,
    detector,
    vehicle_id,
    timestamp_us,
):
    """
    Process one SUMO vehicle state.

    The normal VEHICLE datagram is always emitted for CAM.
    A DENM datagram is emitted only when the persistent detector
    identifies a new hazard for this vehicle.
    """
    send_vehicle_to_ns3(sock, vehicle_id, timestamp_us)

    return emit_denm_event_for_vehicle(
        sock,
        detector,
        vehicle_id,
        timestamp_us,
    )


def serialize_vehicle_remove(vehicle_id, simulation_time_us):
    """Serialize an explicit SUMO vehicle departure event."""
    vehicle_id = _validate_vehicle_id(vehicle_id)
    timestamp_us = _validate_simulation_time_us(simulation_time_us)
    return f"SUMO_VEHICLE,REMOVE,{vehicle_id},{timestamp_us}"


def send_vehicle_removal_to_ns3(sock, vehicle_id, simulation_time_us):
    """Publish an explicit REMOVE event for a departed SUMO vehicle."""
    message = serialize_vehicle_remove(vehicle_id, simulation_time_us)
    sock.sendto(
        message.encode("utf-8"),
        (NS3_UDP_IP, NS3_UDP_PORT),
    )
    return True


def publish_vehicle_updates(
    sock,
    current_vehicle_ids,
    previous_vehicle_ids,
    simulation_time_us,
    detector=None,
):
    """Publish active vehicle samples and explicit departures.

    Valid IDs remain in the membership snapshot even when a TraCI sample
    is temporarily unavailable. Only absence from the complete current
    TraCI ID list produces a REMOVE event.
    """
    timestamp_us = _validate_simulation_time_us(simulation_time_us)
    previous_ids = set(previous_vehicle_ids)
    current_ids = set()

    for vehicle_id in sorted(set(current_vehicle_ids)):
        try:
            _validate_vehicle_id(vehicle_id)
        except ValueError as exc:
            log(
                f"[SUMO_VEHICLE] invalid identity skipped "
                f"vehicle_id={vehicle_id!r} reason={exc}"
            )
            continue

        current_ids.add(vehicle_id)

        try:
            if detector is None:
                send_vehicle_to_ns3(sock, vehicle_id, timestamp_us)
            else:
                # Preserve the existing vehicle state and DENM behavior.
                process_vehicle(
                    sock,
                    detector,
                    vehicle_id,
                    timestamp_us,
                )
        except ValueError as exc:
            log(
                f"[SUMO_VEHICLE] sample skipped "
                f"vehicle_id={vehicle_id!r} reason={exc}"
            )

    for vehicle_id in sorted(previous_ids - current_ids):
        send_vehicle_removal_to_ns3(
            sock,
            vehicle_id,
            timestamp_us,
        )

    return current_ids


def serialize_denm_event(event):
    """
    Serializa um evento DENM do cenário para o protocolo UDP
    consumido pelo SumoAdapter.

    Formato:
    DENM_EVENT,vehicleId,eventId,eventType,x,y,causeCode,
    relevanceDistanceMeters,validityDurationMs,triggerTimeUs,reason
    """
    return (
        "DENM_EVENT,"
        f"{event['vehicle_id']},"
        f"{event['event_id']},"
        f"{event['event_type']},"
        f"{event['x']:.3f},"
        f"{event['y']:.3f},"
        f"{event['cause_code']},"
        f"{event['relevance_distance']:.1f},"
        f"{event['validity_ms']},"
        f"{event['timestamp_us']},"
        f"{event['reason']}"
    )


class DenmHazardDetector:
    """
    Detecta transições de hazard no lado SUMO.

    A unidade de identidade do estado é:
        (vehicle_id, hazard_type)

    Cada combinação gera no máximo um DETECTED enquanto permanecer ativa.
    O lifecycle UPDATED/CLEARED será integrado posteriormente ao C++.
    """

    HAZARD_STOPPED = "stopped"
    HAZARD_HARD_BRAKE = "hard_brake"
    HAZARD_TRAFFIC_JAM = "traffic_jam"

    def __init__(self, cause_codes=None):
        # Valores não zero apenas para permitir a passagem do trigger.
        # O mapeamento ETSI definitivo deverá ser configurado explicitamente.
        self.cause_codes = cause_codes or {
            self.HAZARD_STOPPED: 1,
            self.HAZARD_HARD_BRAKE: 2,
            self.HAZARD_TRAFFIC_JAM: 3,
        }

        self._active = set()
        self._sequence = {}

    def _classify(self, speed, accel):
        if speed < 1:
            return self.HAZARD_STOPPED

        if accel < -4:
            return self.HAZARD_HARD_BRAKE

        if speed < 15:
            return self.HAZARD_TRAFFIC_JAM

        return None

    def evaluate(
        self,
        vehicle_id,
        x,
        y,
        speed,
        accel,
        timestamp_us,
    ):
        hazard_type = self._classify(speed, accel)

        if hazard_type is None:
            self._active = {
                key
                for key in self._active
                if key[0] != vehicle_id
            }
            return None

        key = (vehicle_id, hazard_type)

        if key in self._active:
            return None

        sequence = self._sequence.get(key, 0) + 1
        self._sequence[key] = sequence
        self._active.add(key)

        event_id = (
            f"{vehicle_id}-{hazard_type}-{sequence:04d}"
        )

        return {
            "vehicle_id": vehicle_id,
            "event_id": event_id,
            "event_type": "DETECTED",
            "x": float(x),
            "y": float(y),
            "cause_code": int(
                self.cause_codes[hazard_type]
            ),
            "relevance_distance": 1000.0,
            "validity_ms": 5000,
            "timestamp_us": int(timestamp_us),
            "reason": hazard_type,
        }

    def active_event_count(self):
        return len(self._active)

    def clear(self):
        self._active.clear()
        self._sequence.clear()


def detect_events(vid):
    speed = traci.vehicle.getSpeed(vid)
    accel = traci.vehicle.getAcceleration(vid)
    if speed < 1:
        log(f"EVENT | {vid} stopped / accident detected")
    elif accel < -4:
        log(f"EVENT | {vid} hard brake detected")
    elif speed < 15:
        log(f"EVENT | {vid} traffic jam detected")

# ===============================
# MAIN
# ===============================
def main():
    log("Starting SUMO bridge...")

    traci.start(
        [
            SUMO_BINARY,
            "-c",
            SUMO_CFG,
            "--step-length",
            str(STEP_LENGTH),
            "--no-step-log",
            "true",
        ]
    )

    sock = None
    step_length_us = int(round(STEP_LENGTH * 1_000_000))
    if step_length_us <= 0:
        raise ValueError("V2X_SUMO_STEP_LENGTH must be at least one microsecond")
    sim_time_limit_us = int(round(SIM_TIME * 1_000_000))
    sim_time_us = 0
    detector = DenmHazardDetector()
    selected_tls = None
    controlled_links = ()
    tls_records_sent = 0
    previous_vehicle_ids = set()
    previous_person_ids = set()

    try:
        sock = create_bridge_socket()
        tls_ids = traci.trafficlight.getIDList()
        selected_tls = resolve_traffic_light_id(tls_ids, TLS_ID)

        if selected_tls is not None:
            controlled_links = traci.trafficlight.getControlledLinks(
                selected_tls
            )
            if not controlled_links:
                raise ValueError(
                    f"TLS {selected_tls!r} exposes no controlled links"
                )

            log(
                f"[SUMO_TLS] ACTIVE tls_id={selected_tls}"
                f" controlled_link_count={len(controlled_links)}"
            )
        else:
            log(
                "[SUMO_TLS] DISABLED reason="
                "configured SUMO scenario exposes no traffic lights"
            )

        while should_continue_simulation_us(
            min_expected_number=traci.simulation.getMinExpectedNumber(),
            tls_enabled=selected_tls is not None,
            sim_time_us=sim_time_us,
            sim_time_limit_us=sim_time_limit_us,
        ):
            step_started = time.monotonic()
            veh_ids = traci.vehicle.getIDList()

            timestamp_us = max(
                1,
                sim_time_us,
            )

            # Reconcile the full active-vehicle snapshot. A temporary
            # TraCI sample failure keeps the vehicle in current membership.
            previous_vehicle_ids = publish_vehicle_updates(
                sock,
                veh_ids,
                previous_vehicle_ids,
                timestamp_us,
                detector=detector,
            )

            person_ids = traci.person.getIDList()
            previous_person_ids = publish_person_updates(
                sock, person_ids, previous_person_ids, timestamp_us
            )

            # Publish actual TraCI traffic-light state, if this scenario
            # contains the explicitly selected (or sole) TLS.
            if selected_tls is not None:
                tls_records_sent += publish_traffic_light_updates(
                    sock,
                    selected_tls,
                    controlled_links,
                    sim_time_us,
                )

            # Delimit the complete batch for this logical SUMO step.
            step_end_message = f"SUMO_STEP_END,{timestamp_us}"
            sock.sendto(
                step_end_message.encode("ascii"),
                (NS3_UDP_IP, NS3_UDP_PORT),
            )
            log(f"SUMO -> NS3 | {step_end_message}")

            receive_from_ns3(sock)
            traci.simulationStep()
            sim_time_us += step_length_us

            # Pace SUMO against wall-clock time for ns-3 realtime.
            remaining = STEP_LENGTH - (time.monotonic() - step_started)
            if remaining > 0:
                time.sleep(remaining)

        # Reconcile and close the person lifecycle when the SUMO loop ends.
        # The simulation is shutting down, so every still-tracked SUMO person
        # is explicitly removed before the final step boundary is published.
        final_timestamp_us = max(
            1,
            sim_time_us,
        )
        previous_vehicle_ids = publish_vehicle_updates(
            sock, (), previous_vehicle_ids, final_timestamp_us
        )
        previous_person_ids = publish_person_updates(
            sock, (), previous_person_ids, final_timestamp_us
        )
        step_end_message = f"SUMO_STEP_END,{final_timestamp_us}"
        sock.sendto(
            step_end_message.encode("ascii"),
            (NS3_UDP_IP, NS3_UDP_PORT),
        )
        log(f"SUMO -> NS3 | {step_end_message}")

        # Drain responses generated by ns-3 during the final SUMO step.
        receive_from_ns3(sock)

    except KeyboardInterrupt:
        log("Simulation interrupted by user")

    finally:
        try:
            traci.close()
        finally:
            if sock is not None:
                sock.close()
            if selected_tls is not None:
                log(f"[SUMO_TLS] TLS_RECORDS_SENT={tls_records_sent}")
            log("Bridge terminated cleanly")

if __name__ == "__main__":
    main()
