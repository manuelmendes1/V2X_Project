#!/usr/bin/env python3
import traci
import socket
from datetime import datetime

# ===============================
# CONFIGURAÇÃO
# ===============================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1        # em segundos
SIM_TIME = 300
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400
NS3_TIMEOUT = 0.1       # timeout para receber dados do NS3 por step (50 ms)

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
    traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sim_time = 0.0
    try:
        while traci.simulation.getMinExpectedNumber() > 0:

            veh_ids = traci.vehicle.getIDList()

            # 1️⃣ Envia posições + velocidade para NS3
            for vid in veh_ids:
                send_vehicle_to_ns3(sock, vid)
                detect_events(vid)

            # 2️⃣ Recebe dados do NS3 (ex: CAMs, updates de velocidade)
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
