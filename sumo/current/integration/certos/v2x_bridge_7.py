#!/usr/bin/env python3

import traci
import socket
import threading
import queue
import time

# ===============================
# CONFIGURAÇÃO
# ===============================
SUMO_CFG = "../scenario/simple.sumocfg"
NS3_IP = "127.0.0.1"
NS3_SEND_PORT = 7000      # SUMO -> NS3
NS3_LISTEN_PORT = 7400    # NS3 -> SUMO

STEP_LENGTH = 0.1  # segundos

# ===============================
# VARIÁVEIS GLOBAIS
# ===============================
ns3_queue = queue.Queue()
running = True

# Guarda velocidade atual de cada veículo
vehicle_speeds = {}

# ===============================
# THREAD UDP LISTENER (SEGURA)
# ===============================
def ns3_listener():
    global running
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((NS3_IP, NS3_LISTEN_PORT))
    sock.settimeout(1.0)
    print(f"Listening for NS-3 on UDP port {NS3_LISTEN_PORT}...")

    while running:
        try:
            data, _ = sock.recvfrom(1024)
            msg = data.decode().strip()
            ns3_queue.put(msg)
        except socket.timeout:
            continue
        except Exception as e:
            print("Listener stopped:", e)
            break
    sock.close()

# ===============================
# ENVIO PARA NS3
# ===============================
def send_to_ns3(sock, msg):
    sock.sendto(msg.encode(), (NS3_IP, NS3_SEND_PORT))

# ===============================
# APLICAR SLOWDOWN DE FORMA PERSISTENTE
# ===============================
def apply_slowdown(veh_id, speed):
    traci.vehicle.setSpeedMode(veh_id, 0)  # desativa restrições automáticas
    traci.vehicle.setSpeed(veh_id, speed)
    vehicle_speeds[veh_id] = speed
    print(f"[SLOWDOWN] {veh_id} speed set to {speed}")


# ===============================
# Bridge SUMO ↔ NS-3 com estados separados
# ===============================
def process_ns3_commands():
    while not ns3_queue.empty():
        msg = ns3_queue.get()
        parts = msg.split(",")
        if len(parts) == 3 and parts[1] == "SLOWDOWN":
            veh_id = parts[0]
            speed = float(parts[2])
            if veh_id in traci.vehicle.getIDList():
                # Evita reset agressivo: aplica persistent speed
                vehicle_speeds[veh_id] = speed
                traci.vehicle.setSpeedMode(veh_id, 0)
                traci.vehicle.setSpeed(veh_id, speed)
                print(f"[SLOWDOWN] {veh_id} speed set to {speed}")

def main():
    global running

    print("Starting SUMO...")
    traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])
    print("Bridge SUMO ↔ NS-3 iniciado...")

    ns3_send_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    listener_thread = threading.Thread(target=ns3_listener)
    listener_thread.start()

    try:
        while traci.simulation.getMinExpectedNumber() > 0:
            # 1️⃣ Enviar posições
            for veh_id in traci.vehicle.getIDList():
                x, y = traci.vehicle.getPosition(veh_id)
                msg = f"{veh_id},{x},{y}"
                ns3_send_socket.sendto(msg.encode(), (NS3_IP, NS3_SEND_PORT))
                if veh_id not in vehicle_speeds:
                    vehicle_speeds[veh_id] = traci.vehicle.getSpeed(veh_id)

            # 2️⃣ Processar comandos NS-3
            process_ns3_commands()

            # 3️⃣ Atualiza velocidades persistentes (followers)
            for veh_id, speed in vehicle_speeds.items():
                if veh_id in traci.vehicle.getIDList():
                    traci.vehicle.setSpeed(veh_id, speed)

            # 4️⃣ Step SUMO
            traci.simulationStep()
            time.sleep(STEP_LENGTH)

    except KeyboardInterrupt:
        print("Interrupted by user.")
    finally:
        running = False
        listener_thread.join()
        traci.close()
        ns3_send_socket.close()
        print("Bridge terminated cleanly.")


if __name__ == "__main__":
    main()
