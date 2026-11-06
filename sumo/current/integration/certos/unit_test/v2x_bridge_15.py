#!/usr/bin/env python3
import os
import traci
import socket
import time
from datetime import datetime

# ===============================
# CONFIGURAÇÃO
# ===============================

SUMO_CFG = "../scenario/simple.sumocfg"
SUMO_BINARY = os.environ.get("V2X_SUMO_BINARY", "sumo")
STEP_LENGTH = 0.1
SIM_TIME = 30
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400
NS3_TIMEOUT = 0.1

# ===============================
# FUNÇÕES AUXILIARES
# ===============================
def log(msg):
    now = datetime.now().strftime("%H:%M:%S.%f")[:-3]
    print(f"[{now}] {msg}")

def send_vehicle_to_ns3(sock, vid):
    pos = traci.vehicle.getPosition(vid)
    speed = traci.vehicle.getSpeed(vid)
    angle = traci.vehicle.getAngle(vid)
    accel = traci.vehicle.getAcceleration(vid)

    msg = f"{vid},{pos[0]:.3f},{pos[1]:.3f},{speed:.3f},{angle:.3f},{accel:.3f}"
    sock.sendto(msg.encode(), (NS3_UDP_IP, NS3_UDP_PORT))
    log(f"SUMO -> NS3 | {msg}")

def receive_from_ns3(sock):
    """Drena apenas os datagramas já disponíveis do NS3."""
    sock.setblocking(False)
    received = []

    while True:
        try:
            data, addr = sock.recvfrom(1024)
        except BlockingIOError:
            break

        received.append(data.decode())

    for msg in received:
        log(f"NS3 -> SUMO | {msg}")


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
    position = traci.vehicle.getPosition(vehicle_id)
    speed = traci.vehicle.getSpeed(vehicle_id)
    acceleration = traci.vehicle.getAcceleration(vehicle_id)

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
    send_vehicle_to_ns3(sock, vehicle_id)

    return emit_denm_event_for_vehicle(
        sock,
        detector,
        vehicle_id,
        timestamp_us,
    )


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

    # Inicia SUMO
    traci.start(
        [
            SUMO_BINARY,
            "-c",
            SUMO_CFG,
            "--step-length",
            str(STEP_LENGTH),
        ]
    )

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sim_time = 0.0
    detector = DenmHazardDetector()

    try:
        while traci.simulation.getMinExpectedNumber() > 0:

            veh_ids = traci.vehicle.getIDList()

            # 1. Envia estado VEHICLE e avalia hazards DENM.
            timestamp_us = max(
                1,
                int(round(sim_time * 1_000_000)),
            )

            for vid in veh_ids:
                process_vehicle(
                    sock,
                    detector,
                    vid,
                    timestamp_us,
                )

            # 2. Recebe dados do NS3 (ex: CAMs, updates de velocidade)
            receive_from_ns3(sock)

            # 3️⃣ Avança SUMO apenas depois de receber os updates
            traci.simulationStep()

            sim_time += STEP_LENGTH

    except KeyboardInterrupt:
        log("Simulation interrupted by user")

    finally:
        traci.close()
        sock.close()
        log("Bridge terminated cleanly")

if __name__ == "__main__":
    main()
