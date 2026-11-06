#!/usr/bin/env python3
import traci
import socket
import time

# ===============================
# CONFIGURAÇÃO
# ===============================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1           # duração de cada step SUMO
SIM_TIME = 300              # tempo total da simulação em segundos
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400

# ===============================
# FUNÇÕES AUXILIARES
# ===============================
def send_vehicle_to_ns3(sock, vid):
    """Envia dados do veículo para NS3 via UDP"""
    pos = traci.vehicle.getPosition(vid)
    speed = traci.vehicle.getSpeed(vid)
    angle = traci.vehicle.getAngle(vid)
    accel = traci.vehicle.getAcceleration(vid)

    msg = f"{vid},{pos[0]:.2f},{pos[1]:.2f},{speed:.2f},{angle:.2f},{accel:.2f}"
    sock.sendto(msg.encode(), (NS3_UDP_IP, NS3_UDP_PORT))
    print(f"SUMO -> NS3: {msg}")

# ===============================
# LOOP PRINCIPAL
# ===============================
def main():
    # Start SUMO GUI com step length definido
    traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])
    print("Starting SUMO bridge (positions + speed + heading + accel)...")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sim_time = 0.0

    try:
        while sim_time < SIM_TIME:
            traci.simulationStep()  # avança um passo de simulação

            # obtém IDs dos veículos ativos
            veh_ids = traci.vehicle.getIDList()
            for vid in veh_ids:
                send_vehicle_to_ns3(sock, vid)

            sim_time += STEP_LENGTH
            time.sleep(0.01)  # pequena pausa para não saturar CPU

    except KeyboardInterrupt:
        print("Simulation interrupted by user.")

    finally:
        traci.close()
        sock.close()
        print("Bridge terminated cleanly.")

if __name__ == "__main__":
    main()
