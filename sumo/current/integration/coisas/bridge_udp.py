#!/usr/bin/env python3
import socket
import time

# =========================
# Configurações
# =========================
SUMO_PORT = 6000        # porta onde SUMO envia
NS3_PORT  = 7000        # porta onde NS-3 vai receber
HOST      = "127.0.0.1"

# Socket para receber do SUMO
sumo_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sumo_socket.bind((HOST, SUMO_PORT))
print(f"A escutar UDP do SUMO na porta {SUMO_PORT}...")

# Socket para enviar para o NS-3
ns3_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

try:
    while True:
        data, addr = sumo_socket.recvfrom(1024)  # buffer 1KB
        text = data.decode("utf-8").strip()
        if not text:
            continue

        # Log do que recebemos
        print(f"[SUMO → Bridge] Recebido: {text}")

        # Reencaminhar para NS-3
        ns3_socket.sendto(data, (HOST, NS3_PORT))
        print(f"[Bridge → NS-3] Enviado: {text}")

except KeyboardInterrupt:
    print("\nBridge encerrada.")
finally:
    sumo_socket.close()
    ns3_socket.close()
