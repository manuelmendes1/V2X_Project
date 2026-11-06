#!/usr/bin/env python3
import os
import traci
import socket
from datetime import datetime

# ===============================
# CONFIGURAÇÃO
# ===============================

SUMO_CFG = "../scenario/p4_high_density.sumocfg"
SUMO_BINARY = os.environ.get("V2X_SUMO_BINARY", "sumo")
STEP_LENGTH = 0.1
SIM_TIME = 30
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400
NS3_TIMEOUT = 0.1

_ACTIVE_DENM_HAZARDS = set()


def send_denm_event(sock, event):
    """Send one normalized DENM event to the ns-3 UDP ingress."""
    payload = event if isinstance(event, bytes) else str(event).encode()
    sock.sendto(payload, (NS3_UDP_IP, NS3_UDP_PORT))


def process_vehicle(sock, vid, timestamp_us):
    """
    Process one SUMO vehicle sample.

    Always forwards vehicle state to ns-3.
    Emits one DENM_EVENT for a newly detected hard-brake hazard.
    """
    send_vehicle_to_ns3(sock, vid)
    detect_events(vid)

    x, y = traci.vehicle.getPosition(vid)
    acceleration = traci.vehicle.getAcceleration(vid)

    hazard_key = (vid, "hard_brake")
    hard_brake = acceleration < -4.0

    if not hard_brake:
        _ACTIVE_DENM_HAZARDS.discard(hazard_key)
        return False

    if hazard_key in _ACTIVE_DENM_HAZARDS:
        return False

    event_id = f"{vid}-hard_brake-{timestamp_us}"

    event = (
        f"DENM_EVENT,"
        f"{vid},"
        f"{event_id},"
        f"DETECTED,"
        f"{x:.3f},"
        f"{y:.3f},"
        f"2,"
        f"1000.0,"
        f"5000,"
        f"{timestamp_us},"
        f"hard_brake"
    )

    send_denm_event(sock, event)
    _ACTIVE_DENM_HAZARDS.add(hazard_key)
    log(f"DENM_EVENT | {event}")

    return True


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
    """Recebe todas as mensagens disponíveis do NS3 neste step."""
    sock.settimeout(NS3_TIMEOUT)
    received = []
    try:
        while True:
            data, addr = sock.recvfrom(1024)
            received.append(data.decode())
    except socket.timeout:
        pass

    for msg in received:
        log(f"NS3 -> SUMO | {msg}")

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
    traci.start([
        SUMO_BINARY,
        "-c",
        SUMO_CFG,
        "--step-length",
        str(STEP_LENGTH),
    ])

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sim_time = 0.0
    try:
        while traci.simulation.getMinExpectedNumber() > 0:

            veh_ids = traci.vehicle.getIDList()

            # 1️⃣ Envia posições + velocidade para NS3
            for vid in veh_ids:
                timestamp_us = int(round(sim_time * 1_000_000))
                process_vehicle(sock, vid, timestamp_us)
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
