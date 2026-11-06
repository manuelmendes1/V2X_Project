#!/usr/bin/env python3
import traci
import socket
import time

SUMO_CFG = "../scenario/simple.sumocfg"
UDP_IP = "127.0.0.1"
UDP_PORT = 6000
STEP_LENGTH = 0.1  # segundos

# Configurar socket UDP
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# Iniciar SUMO com TraCI
traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])

try:
    while True:
        traci.simulationStep()
        vehs = traci.vehicle.getIDList()
        for v in vehs:
            x, y = traci.vehicle.getPosition(v)
            msg = f"{v},{x},{y}"
            sock.sendto(msg.encode(), (UDP_IP, UDP_PORT))
        time.sleep(STEP_LENGTH)
except KeyboardInterrupt:
    print("Fechando bridge SUMO → NS-3...")
finally:
    traci.close()
    sock.close()
