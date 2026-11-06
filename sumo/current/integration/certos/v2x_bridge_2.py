#!/usr/bin/env python3
import socket
import threading
import time
import traci

# -----------------------------
# Configurações UDP
# -----------------------------
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7000       # SUMO envia para NS-3
SUMO_UDP_PORT = 7400      # SUMO recebe comandos do NS-3

# Socket UDP para enviar a NS-3
send_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# Socket UDP para receber de NS-3
recv_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
recv_sock.bind(("", SUMO_UDP_PORT))
recv_sock.setblocking(False)

# -----------------------------
# Thread para receber comandos do NS-3
# -----------------------------
def ns3_listener():
    print(f"SUMO Bridge: Listening for NS-3 commands on UDP port {SUMO_UDP_PORT}...")
    while True:
        try:
            data, addr = recv_sock.recvfrom(1024)
            if data:
                msg = data.decode()
                print(f"Received from NS-3: {msg}")
                # Aqui podes interpretar msg e aplicar no SUMO
                # Exemplo: SLOWDOWN
                parts = msg.split(",")
                if len(parts) >= 3 and parts[1].upper() == "SLOWDOWN":
                    veh_id = parts[0]
                    new_speed = float(parts[2])
                    if veh_id in traci.vehicle.getIDList():
                        traci.vehicle.setSpeed(veh_id, new_speed)
                        print(f"Applied SLOWDOWN {new_speed} to {veh_id}")
        except BlockingIOError:
            pass
        time.sleep(0.01)

# -----------------------------
# Iniciar SUMO
# -----------------------------
traci.start(["sumo-gui", "-c", "../scenario/simple.sumocfg"])
print("Bridge SUMO ↔ NS-3 iniciado...")

# Thread listener
threading.Thread(target=ns3_listener, daemon=True).start()

# -----------------------------
# Loop principal SUMO
# -----------------------------
try:
    while traci.simulation.getMinExpectedNumber() > 0:
        traci.simulationStep()
        vehs = traci.vehicle.getIDList()
        for veh_id in vehs:
            pos = traci.vehicle.getPosition(veh_id)
            speed = traci.vehicle.getSpeed(veh_id)
            msg = f"{veh_id},{pos[0]},{pos[1]}"
            send_sock.sendto(msg.encode(), (NS3_UDP_IP, NS3_UDP_PORT))
        time.sleep(0.01)  # 10 ms de polling
finally:
    traci.close()
    send_sock.close()
    recv_sock.close()
