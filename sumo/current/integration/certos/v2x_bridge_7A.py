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
RECOVERY_DELAY = 5.0  # segundos para sair do STOPPED

# ===============================
# VARIÁVEIS GLOBAIS
# ===============================
ns3_queue = queue.Queue()
running = True

vehicle_speeds = {}   # velocidade atual de cada veículo
vehicle_states = {}   # estado: NORMAL / STOPPED / RECOVERY
vehicle_stop_timers = {}  # para controlar tempo de STOPPED

# ===============================
# THREAD UDP LISTENER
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
# PROCESSAR COMANDOS NS3
# ===============================
def process_ns3_commands():
    while not ns3_queue.empty():
        msg = ns3_queue.get()
        parts = msg.split(",")
        if len(parts) == 3 and parts[1] == "SLOWDOWN":
            veh_id = parts[0]
            speed = float(parts[2])

            # Atualiza velocidade e estado
            vehicle_speeds[veh_id] = speed
            if speed == 0.0:
                vehicle_states[veh_id] = "STOPPED"
                vehicle_stop_timers[veh_id] = time.time()
            else:
                vehicle_states[veh_id] = "RECOVERY"

            if veh_id in traci.vehicle.getIDList():
                traci.vehicle.setSpeedMode(veh_id, 0)
                traci.vehicle.setSpeed(veh_id, speed)
                print(f"[SLOWDOWN] {veh_id} speed set to {speed}, state={vehicle_states[veh_id]}")

# ===============================
# ATUALIZAR VELOCIDADES PERSISTENTES
# ===============================
def update_vehicle_speeds():
    current_time = time.time()
    for veh_id, speed in vehicle_speeds.items():
        if veh_id not in traci.vehicle.getIDList():
            continue

        state = vehicle_states.get(veh_id, "NORMAL")

        if state == "STOPPED":
            # Mantém parado por RECOVERY_DELAY
            traci.vehicle.setSpeed(veh_id, 0.0)
            # Checa se já passou tempo para RECOVERY
            if current_time - vehicle_stop_timers.get(veh_id, 0) >= RECOVERY_DELAY:
                vehicle_states[veh_id] = "RECOVERY"
                vehicle_speeds[veh_id] = 15.0  # velocidade de recuperação
                print(f"[RECOVERY] {veh_id} -> RECOVERY")
        elif state == "RECOVERY":
            # Aplica velocidade de recuperação
            traci.vehicle.setSpeed(veh_id, speed)
            # Opcional: depois de mover X metros, volta ao NORMAL
            # Aqui simplificamos: voltará ao NORMAL automaticamente
            vehicle_states[veh_id] = "NORMAL"
        else:
            # NORMAL
            traci.vehicle.setSpeed(veh_id, speed)

# ===============================
# MAIN
# ===============================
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
                    vehicle_states[veh_id] = "NORMAL"

            # 2️⃣ Processar comandos NS-3
            process_ns3_commands()

            # 3️⃣ Atualizar velocidades e estados
            update_vehicle_speeds()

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
