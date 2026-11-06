#!/usr/bin/env python3

import traci
from ns import ns
# ⚡ importa Vanetza (assumindo bindings python corretos)
from vanetza import VanetzaStack, GeoPosition, Cam

SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

vehicle_nodes = {}
vanetza_stacks = {}

def create_ns3_node_with_vanetza(x, y, z=0):
    # --- Cria nó ns-3 ---
    nodes = ns.NodeContainer()
    nodes.Create(1)
    node = nodes.Get(0)

    # --- Mobility ---
    positionAlloc = ns.ListPositionAllocator()
    positionAlloc.Add(ns.Vector(x, y, z))

    mobility = ns.MobilityHelper()
    mobility.SetPositionAllocator(positionAlloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)

    # --- Vanetza stack ---
    stack = VanetzaStack(node)
    stack.configure_80211p_channel()
    stack.configure_protocols()
    
    return nodes, stack

# --- Iniciar SUMO ---
traci.start(["sumo", "-c", SUMO_CFG])
print("SUMO iniciado.")

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

for step in range(steps):
    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()
    for vid in vehicles:
        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        if vid not in vehicle_nodes:
            nodes, stack = create_ns3_node_with_vanetza(x, y, 0)
            vehicle_nodes[vid] = nodes
            vanetza_stacks[vid] = stack
            print(f"[ns-3] Nó criado para {vid} + Vanetza")
        else:
            # Atualiza posição no mobility
            node = vehicle_nodes[vid].Get(0)
            stack = vanetza_stacks[vid]

            # ⚡ atualiza mobility
            node_mob = ns.MobilityHelper().Install(ns.NodeContainer(node))
            node_mob.Get(0).SetPosition(ns.Vector(x, y, 0))

            # ⚡ informa Vanetza da nova posição
            stack.update_position(GeoPosition(x, y, 0))

        # ⚡ opcional: enviar CAM/BSM a cada step
        cam = Cam(position=GeoPosition(x, y, 0), speed=speed)
        stack.send_cam(cam)

        print(f"t={current_time:.2f}s | {vid} -> Pos=({x:.2f},{y:.2f}) Vel={speed:.2f} m/s")

    # Sincroniza ns-3
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()
    current_time += STEP_LENGTH

traci.close()
print("Simulação terminada.")
