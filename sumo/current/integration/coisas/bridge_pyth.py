#!/usr/bin/env python3
import socket
import traci
import time

# ==============================
# CONFIGURAÇÃO
# ==============================
SUMO_CFG = "../scenario/simple.sumocfg"
SUMO_STEP = 0.1  # segundos
NS3_IP = "10.0.0.1"   # IP do tap0
NS3_PORT = 7000

# ==============================
# CRIAR SOCKET UDP PARA NS-3
# ==============================
udp_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# ==============================
# INICIAR SUMO (traci)
# ==============================
traci.start(["sumo-gui", "-c", SUMO_CFG])

print(f"[Bridge] SUMO iniciado, enviando dados para NS-3 {NS3_IP}:{NS3_PORT}")

try:
    while traci.simulation.getMinExpectedNumber() > 0:
        traci.simulationStep()
        
        # Ler todos os veículos
        veh_ids = traci.vehicle.getIDList()
        for vid in veh_ids:
            # Exemplo: posição longitudinal
            speed = traci.vehicle.getSpeed(vid)
            pos = traci.vehicle.getPosition(vid)[0]  # coordenada x

            # Criar mensagem simples
            msg = f"{vid},{speed},{pos}"

            # Enviar para NS-3 via UDP
            udp_socket.sendto(msg.encode("utf-8"), (NS3_IP, NS3_PORT))
            print(f"[Bridge → NS-3] Enviado: {msg}")
        
        time.sleep(SUMO_STEP)
finally:
    traci.close()
    udp_socket.close()
