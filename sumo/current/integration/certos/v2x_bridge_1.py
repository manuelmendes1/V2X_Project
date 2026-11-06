import traci
import socket
import time

# =====================================
# Configuração SUMO
# =====================================
SUMO_CMD = [
    "sumo-gui",
    "-c", "../scenario/simple.sumocfg"
]

UDP_IP = "127.0.0.1"

# Porta SUMO -> NS3
UDP_SEND_PORT = 7000

# Porta NS3 -> SUMO
UDP_RECV_PORT = 7001

# Intervalo de polling (segundos)
POLL_INTERVAL = 0.01

# =====================================
# Sockets UDP
# =====================================
# Envio SUMO -> NS3
send_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# Receção NS3 -> SUMO
recv_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
recv_sock.bind((UDP_IP, UDP_RECV_PORT))
recv_sock.setblocking(False)  # Não bloqueante!

# =====================================
# Iniciar SUMO via TraCI
# =====================================
traci.start(SUMO_CMD)
print("Bridge bidirecional iniciado...")

# =====================================
# Loop principal
# =====================================
while traci.simulation.getMinExpectedNumber() > 0:
    traci.simulationStep()

    # -------------------------
    # 1️⃣ Enviar estado veículos para NS3
    # -------------------------
    vehicles = traci.vehicle.getIDList()
    for veh in vehicles:
        pos = traci.vehicle.getPosition(veh)
        speed = traci.vehicle.getSpeed(veh)

        message = f"{veh},{pos[0]},{pos[1]},{speed}"
        send_sock.sendto(message.encode(), (UDP_IP, UDP_SEND_PORT))
        print("SUMO -> NS3:", message)

    # -------------------------
    # 2️⃣ Ler todos os comandos vindos do NS3
    # -------------------------
    try:
        while True:
            data, addr = recv_sock.recvfrom(1024)
            msg = data.decode()
            print("NS3 -> SUMO:", msg)

            parts = msg.strip().split(",")
            if len(parts) >= 3:
                veh_id, command, value = parts[:3]

                if command.upper() == "SLOWDOWN":
                    traci.vehicle.setSpeed(veh_id, float(value))
                elif command.upper() == "STOP":
                    traci.vehicle.setSpeed(veh_id, 0.0)
                elif command.upper() == "RESUME":
                    traci.vehicle.setSpeed(veh_id, -1)  # volta ao controlo normal
    except BlockingIOError:
        # Não chegou mais nenhum pacote
        pass

    # Pequena pausa para não sobrecarregar CPU
    time.sleep(POLL_INTERVAL)

# =====================================
# Encerrar tudo
# =====================================
traci.close()
send_sock.close()
recv_sock.close()
print("Simulação terminada.")
