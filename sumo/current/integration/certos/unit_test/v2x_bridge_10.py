#Programa que percorre uma reta , onde o veiculo lider faz uma travagem brusca a x metros uma única vez e retorna a velocidade normal, 
# os veiculos que o seguem faz uma travagem mais suave (com fading) e retornam novamente a velocidade normal.

#!/usr/bin/env python3
import traci
import socket
import time

# ===============================
# CONFIGURAÇÃO
# ===============================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1          # tempo de step SUMO (s)
SIM_TIME = 300              # tempo total de simulação (s)
STOPPED_DURATION = 5.0     # tempo que o líder/follower permanece parado
SAFE_DISTANCE = 10.0       # distância mínima segura entre veículos (m)
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400

# ===============================
# VARIÁVEIS GLOBAIS
# ===============================
vehicle_positions = {}
vehicle_speeds = {}
vehicle_states = {}
stop_timers = {}
event_triggered = {}   # para evento único do líder

# ===============================
# FUNÇÕES AUXILIARES
# ===============================
def apply_slowdown(vid, speed, state):
    traci.vehicle.setSpeed(vid, speed)
    vehicle_states[vid] = state
    if state == "STOPPED":
        stop_timers[vid] = 0.0

def send_to_ns3(sock, message):
    sock.sendto(message.encode(), (NS3_UDP_IP, NS3_UDP_PORT))

# ===============================
# FUNÇÃO PRINCIPAL DE UPDATE
# ===============================
def update_vehicle_states(ns3_send_socket):
    veh_ids = traci.vehicle.getIDList()
    if not veh_ids:
        return

    # Atualiza posições e inicializa variáveis
    for vid in veh_ids:
        x, y = traci.vehicle.getPosition(vid)
        vehicle_positions[vid] = y
        if vid not in vehicle_speeds:
            vehicle_speeds[vid] = traci.vehicle.getSpeed(vid)
        if vid not in vehicle_states:
            vehicle_states[vid] = "NORMAL"
        if vid not in stop_timers:
            stop_timers[vid] = 0.0
        if vid not in event_triggered:
            event_triggered[vid] = False

    # ----------------------
    # LÍDER
    # ----------------------
    leader_id = "veh0"
    leader_y = vehicle_positions[leader_id]

    # Evento de paragem único
    if not event_triggered[leader_id] and leader_y >= 300.0:
        apply_slowdown(leader_id, 0.0, "STOPPED")
        send_to_ns3(ns3_send_socket, f"{leader_id},SLOWDOWN,0.0")
        event_triggered[leader_id] = True
        print(f"[LEADER] Enter STOPPED at Y={leader_y}")

    # Recuperação do líder
    elif vehicle_states[leader_id] == "STOPPED":
        stop_timers[leader_id] += STEP_LENGTH
        if stop_timers[leader_id] >= STOPPED_DURATION:
            apply_slowdown(leader_id, 10.0, "RECOVERY")
            send_to_ns3(ns3_send_socket, f"{leader_id},SLOWDOWN,10.0")
            print(f"[LEADER] Enter RECOVERY")

    elif vehicle_states[leader_id] == "RECOVERY":
        apply_slowdown(leader_id, 10.0, "NORMAL")
        send_to_ns3(ns3_send_socket, f"{leader_id},SLOWDOWN,10.0")
        print(f"[LEADER] Recovered -> NORMAL")

    # ----------------------
    # FOLLOWERS
    # ----------------------
    for vid in veh_ids:
        if vid == leader_id:
            continue

        back_y = vehicle_positions[vid]
        front_y = vehicle_positions[leader_id]
        dist = front_y - back_y

        # Paragem dos followers (apenas se estiverem NORMAL)
        if vehicle_states[vid] == "NORMAL" and dist <= SAFE_DISTANCE:
            apply_slowdown(vid, 0.0, "STOPPED")
            send_to_ns3(ns3_send_socket, f"{vid},SLOWDOWN,0.0")
            print(f"[FOLLOWER] {vid} STOPPED due to leader")

        # Recuperação dos followers
        elif vehicle_states[vid] == "STOPPED":
            stop_timers[vid] += STEP_LENGTH
            if stop_timers[vid] >= STOPPED_DURATION or vehicle_states[leader_id] in ["RECOVERY", "NORMAL"]:
                apply_slowdown(vid, 20.0, "RECOVERY")
                send_to_ns3(ns3_send_socket, f"{vid},SLOWDOWN,20.0")
                print(f"[RECOVERY] {vid} -> RECOVERY")

        elif vehicle_states[vid] == "RECOVERY":
            apply_slowdown(vid, 20.0, "NORMAL")
            send_to_ns3(ns3_send_socket, f"{vid},SLOWDOWN,20.0")
            print(f"[FOLLOWER] {vid} Recovered -> NORMAL")

# ===============================
# MAIN LOOP
# ===============================
def main():
    # Inicia SUMO
    traci.start(["sumo-gui", "-c", SUMO_CFG, "--step-length", str(STEP_LENGTH)])
    print("Starting SUMO...")

    # Cria socket UDP para NS-3
    ns3_send_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sim_time = 0.0
    while sim_time < SIM_TIME:
        traci.simulationStep()
        update_vehicle_states(ns3_send_socket)
        sim_time += STEP_LENGTH
        time.sleep(0.01)  # suaviza CPU

    traci.close()
    ns3_send_socket.close()
    print("Bridge terminated cleanly.")

if __name__ == "__main__":
    main()
