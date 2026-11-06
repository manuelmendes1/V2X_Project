#!/usr/bin/env python3

import traci
import socket
import threading
import queue
import time
import sys

# ===============================
# CONFIGURAÇÃO
# ===============================

SUMO_CFG = "../scenario/simple.sumocfg"
NS3_LISTEN_PORT = 7400      # NS-3 → SUMO
NS3_SEND_PORT = 7000        # SUMO → NS-3
NS3_IP = "127.0.0.1"

STEP_LENGTH = 0.1  # segundos

# ===============================
# Variáveis globais seguras
# ===============================

ns3_queue = queue.Queue()
running = True


# ===============================
# Thread UDP Listener (SEGURA)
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
            ns3_queue.put(msg)   # 🔥 Só coloca na fila
        except socket.timeout:
            continue
        except Exception as e:
            print("Listener stopped:", e)
            break

    sock.close()


# ===============================
# Função envio para NS-3
# ===============================

def send_to_ns3(sock, msg):
    sock.sendto(msg.encode(), (NS3_IP, NS3_SEND_PORT))


# ===============================
# MAIN
# ===============================

def main():

    global running

    print("Starting SUMO...")
    traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])

    print("Bridge SUMO ↔ NS-3 iniciado...")

    # Socket envio SUMO → NS-3
    ns3_send_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    # Iniciar thread listener
    listener_thread = threading.Thread(target=ns3_listener)
    listener_thread.start()

    try:
        while traci.simulation.getMinExpectedNumber() > 0:

            traci.simulationStep()

            # ===============================
            # Enviar posições para NS-3
            # ===============================
            for veh_id in traci.vehicle.getIDList():

                x, y = traci.vehicle.getPosition(veh_id)
                msg = f"{veh_id},{x},{y}"
                send_to_ns3(ns3_send_socket, msg)

            # ===============================
            # Processar comandos vindos do NS-3
            # ===============================
            while not ns3_queue.empty():

                msg = ns3_queue.get()
                print("Received from NS-3:", msg)

                parts = msg.split(",")

                # Exemplo: veh1,SLOWDOWN,15.0
                if len(parts) == 3 and parts[1] == "SLOWDOWN":

                    veh_id = parts[0]
                    speed = float(parts[2])

                    if veh_id in traci.vehicle.getIDList():

                        print(f"Applying SLOWDOWN {speed} to {veh_id}")

                        # Forçar controlo manual
                        traci.vehicle.setSpeedMode(veh_id, 0)

                        # Aplicar slowdown por 5 segundos
                        traci.vehicle.slowDown(veh_id, speed, 1)

                        current_speed = traci.vehicle.getSpeed(veh_id)
                        print(f"Velocidade atual de {veh_id}: {current_speed}")

    except KeyboardInterrupt:
        print("Interrupted by user.")

    finally:
        print("Closing SUMO cleanly...")
        running = False
        listener_thread.join()
        traci.close()
        ns3_send_socket.close()
        print("Bridge terminated cleanly.")


if __name__ == "__main__":
    main()
