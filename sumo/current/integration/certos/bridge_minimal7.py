#!/usr/bin/env python3

import traci
import vanetza_py
from ns import ns

# ==========================
# CONFIGURAÇÃO
# ==========================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60.0

vehicle_nodes = {}  # vid -> NodeContainer

# ==========================
# CRIAR NODE NS-3
# ==========================
def create_node_with_position(x, y, z=0):

    nodes = ns.NodeContainer()
    nodes.Create(1)

    update_node_position(nodes, x, y, z)

    return nodes


# ==========================
# ATUALIZAR POSIÇÃO (FORMA SEGURA)
# ==========================
def update_node_position(nodes, x, y, z=0):

    position_alloc = ns.ListPositionAllocator()
    position_alloc.Add(ns.Vector(x, y, z))

    mobility = ns.MobilityHelper()
    mobility.SetPositionAllocator(position_alloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)


# ==========================
# INICIAR SUMO
# ==========================
traci.start(["sumo", "-c", SUMO_CFG])
print("SUMO iniciado.")

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

# ==========================
# LOOP PRINCIPAL
# ==========================
for step in range(steps):

    traci.simulationStep()
    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:

        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        if vid not in vehicle_nodes:
            vehicle_nodes[vid] = create_node_with_position(x, y, 0)
            print(f"[ns-3] Nó criado para {vid}")
        else:
            update_node_position(vehicle_nodes[vid], x, y, 0)

        # Gerar CAM
        lat = 38.7169 + (y / 10000.0)
        lon = -9.139 + (x / 10000.0)

        cam = vanetza_py.CAM(lat, lon)
        cam_lat, cam_lon = cam.get_position()

        print(
            f"t={current_time:.2f}s | {vid} | "
            f"Pos=({x:.2f},{y:.2f}) | "
            f"Vel={speed:.2f} m/s | "
            f"CAM=({cam_lat:.6f},{cam_lon:.6f})"
        )

    # Sincronização
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()

    current_time += STEP_LENGTH


# ==========================
# FINALIZAR
# ==========================
traci.close()
ns.Simulator.Destroy()

print("Simulação terminada com sucesso.")
