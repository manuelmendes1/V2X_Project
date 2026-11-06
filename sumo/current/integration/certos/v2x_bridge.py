import traci
import socket
import time

SUMO_CMD = [
    "sumo-gui",
    "-c", "../scenario/simple.sumocfg"
]

UDP_IP = "127.0.0.1"
UDP_PORT = 7000

# Criar socket UDP
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

# Iniciar SUMO via TraCI
traci.start(SUMO_CMD)

print("Bridge iniciado...")

while traci.simulation.getMinExpectedNumber() > 0:
    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()

    for veh in vehicles:
        pos = traci.vehicle.getPosition(veh)
        speed = traci.vehicle.getSpeed(veh)

        message = f"{veh},{pos[0]},{pos[1]},{speed}"
        sock.sendto(message.encode(), (UDP_IP, UDP_PORT))

        print("Enviado:", message)

    time.sleep(0.1)

traci.close()
sock.close()
print("Simulação terminada.")
