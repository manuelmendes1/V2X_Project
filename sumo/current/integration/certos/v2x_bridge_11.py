#!/usr/bin/env python3
import traci
import socket
import time

# ===============================
# CONFIGURAÇÃO
# ===============================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 300
STOPPED_DURATION = 5.0
SAFE_DISTANCE = 10.0
NS3_UDP_IP = "127.0.0.1"
NS3_UDP_PORT = 7400
NORMAL_SPEED_LEADER = 10.0
NORMAL_SPEED_FOLLOWER = 20.0
YELLOW_FADING_DEC = 2.0
EVENT_DISTANCE = 300.0   # distância ao longo da rota para ativar evento

# ===============================
# VARIÁVEIS GLOBAIS
# ===============================
vehicle_positions = {}
vehicle_speeds = {}
vehicle_states = {}
stop_timers = {}
event_triggered = {}

# ===============================
# FUNÇÕES AUXILIARES
# ===============================
def apply_speed(vid, speed, state):
    traci.vehicle.setSpeed(vid, speed)
    vehicle_states[vid] = state
    vehicle_speeds[vid] = speed
    if state == "STOPPED":
        stop_timers[vid] = 0.0

def send_to_ns3(sock, message):
    sock.sendto(message.encode(), (NS3_UDP_IP, NS3_UDP_PORT))

def get_tls_state_ahead(vid):
    try:
        tls_list = traci.vehicle.getNextTLS(vid)
        if tls_list:
            _, dist, state_str = tls_list[0]
            return state_str[0].lower()
        return None
    except Exception:
        return None

# ===============================
# UPDATE PRINCIPAL
# ===============================
def update_vehicle_states(sock):

    veh_ids = traci.vehicle.getIDList()
    if not veh_ids:
        return

    # Atualiza posições usando DISTÂNCIA AO LONGO DA ROTA
    for vid in veh_ids:
        vehicle_positions[vid] = traci.vehicle.getDistance(vid)

        if vid not in vehicle_states:
            vehicle_states[vid] = "NORMAL"
        if vid not in vehicle_speeds:
            vehicle_speeds[vid] = traci.vehicle.getSpeed(vid)
        if vid not in stop_timers:
            stop_timers[vid] = 0.0
        if vid not in event_triggered:
            event_triggered[vid] = False

    # ===============================
    # ORDENAR VEÍCULOS POR POSIÇÃO
    # ===============================
    sorted_vehicles = sorted(vehicle_positions.items(),
                             key=lambda x: x[1],
                             reverse=True)

    leader_id = sorted_vehicles[0][0]

    # ===============================
    # LÍDER DINÂMICO
    # ===============================
    leader_dist = vehicle_positions[leader_id]

    # Evento de travagem brusca
    if not event_triggered[leader_id] and leader_dist >= EVENT_DISTANCE:
        apply_speed(leader_id, 0.0, "STOPPED")
        send_to_ns3(sock, f"{leader_id},SLOWDOWN,0.0")
        event_triggered[leader_id] = True
        print(f"[EVENT] {leader_id} STOPPED at {leader_dist:.2f}m")

    # Lógica semáforo líder
    tls_state = get_tls_state_ahead(leader_id)

    if tls_state == "r":
        apply_speed(leader_id, 0.0, "STOPPED")

    elif tls_state == "y":
        new_speed = max(vehicle_speeds[leader_id] - YELLOW_FADING_DEC, 2.0)
        apply_speed(leader_id, new_speed, "SLOW")

    elif tls_state == "g":
        if vehicle_states[leader_id] in ["STOPPED", "SLOW", "RECOVERY"]:
            apply_speed(leader_id, NORMAL_SPEED_LEADER, "NORMAL")

    # Recuperação evento líder
    if vehicle_states[leader_id] == "STOPPED" and event_triggered[leader_id]:
        stop_timers[leader_id] += STEP_LENGTH
        if stop_timers[leader_id] >= STOPPED_DURATION:
            apply_speed(leader_id, NORMAL_SPEED_LEADER, "RECOVERY")
            send_to_ns3(sock, f"{leader_id},SLOWDOWN,{NORMAL_SPEED_LEADER}")
            print(f"[RECOVERY] {leader_id}")

    elif vehicle_states[leader_id] == "RECOVERY":
        apply_speed(leader_id, NORMAL_SPEED_LEADER, "NORMAL")
        send_to_ns3(sock, f"{leader_id},SLOWDOWN,{NORMAL_SPEED_LEADER}")

    # ===============================
    # FOLLOWERS (PLATOON DINÂMICO)
    # ===============================
    for i in range(1, len(sorted_vehicles)):

        vid = sorted_vehicles[i][0]
        front_vid = sorted_vehicles[i - 1][0]

        dist = vehicle_positions[front_vid] - vehicle_positions[vid]

        # Segurança por distância
        if vehicle_states[vid] == "NORMAL" and dist <= SAFE_DISTANCE:
            apply_speed(vid, 0.0, "STOPPED")
            send_to_ns3(sock, f"{vid},SLOWDOWN,0.0")
            print(f"[SAFE STOP] {vid} behind {front_vid}")

        # Lógica semáforo
        tls_state = get_tls_state_ahead(vid)

        if tls_state == "r":
            apply_speed(vid, 0.0, "STOPPED")

        elif tls_state == "y":
            new_speed = max(vehicle_speeds[vid] - YELLOW_FADING_DEC, 2.0)
            apply_speed(vid, new_speed, "SLOW")

        elif tls_state == "g":
            if vehicle_states[vid] in ["STOPPED", "SLOW", "RECOVERY"]:
                apply_speed(vid, NORMAL_SPEED_FOLLOWER, "NORMAL")

        # Recuperação follower
        if vehicle_states[vid] == "STOPPED":
            stop_timers[vid] += STEP_LENGTH

            if (stop_timers[vid] >= STOPPED_DURATION or
                vehicle_states[front_vid] in ["RECOVERY", "NORMAL"]):

                apply_speed(vid, NORMAL_SPEED_FOLLOWER, "RECOVERY")
                send_to_ns3(sock, f"{vid},SLOWDOWN,{NORMAL_SPEED_FOLLOWER}")
                print(f"[FOLLOWER RECOVERY] {vid}")

        elif vehicle_states[vid] == "RECOVERY":
            apply_speed(vid, NORMAL_SPEED_FOLLOWER, "NORMAL")
            send_to_ns3(sock, f"{vid},SLOWDOWN,{NORMAL_SPEED_FOLLOWER}")

# ===============================
# MAIN
# ===============================
def main():

    traci.start(["sumo-gui", "-c", SUMO_CFG,
                 "--step-length", str(STEP_LENGTH)])

    print("Starting SUMO bridge (dynamic leader + rectangular support)...")

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    sim_time = 0.0
    while sim_time < SIM_TIME:
        traci.simulationStep()
        update_vehicle_states(sock)
        sim_time += STEP_LENGTH
        time.sleep(0.01)

    traci.close()
    sock.close()
    print("Bridge terminated cleanly.")

if __name__ == "__main__":
    main()
