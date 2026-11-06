#!/usr/bin/env python3

import traci
from ns import ns

SUMO_CFG = "../scenario/simple.sumocfg"

# Mapear veículos SUMO -> NodeContainer
vehicle_nodes = {}

def create_ns3_node_with_mobility(x, y, z=0):
    """
    Cria um NodeContainer com um Node e MobilityHelper inicializado.
    Retorna NodeContainer.
    """
    nodes = ns.NodeContainer()
    nodes.Create(1)

    # Criar e instalar MobilityHelper
    mobility = ns.MobilityHelper()
    positionAlloc = ns.ListPositionAllocator()
    positionAlloc.Add(ns.Vector(x, y, z))
    mobility.SetPositionAllocator(positionAlloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)

    return nodes

# --- Iniciar SUMO ---
traci.start(["sumo-gui", "-c", SUMO_CFG])
print("SUMO iniciado.")

simulation_time = 60
step_length = 0.1
steps = int(simulation_time / step_length)

for step in range(steps):
    traci.simulationStep()
    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:
        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        if vid not in vehicle_nodes:
            # Cria NodeContainer + MobilityHelper
            vehicle_nodes[vid] = create_ns3_node_with_mobility(x, y, 0)
            print(f"[ns-3] Nó criado para {vid}")
        else:
            # Atualizar posição: criar MobilityHelper temporário só para este step
            nodes = vehicle_nodes[vid]
            mobility = ns.MobilityHelper()
            positionAlloc = ns.ListPositionAllocator()
            positionAlloc.Add(ns.Vector(x, y, 0))
            mobility.SetPositionAllocator(positionAlloc)
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
            mobility.Install(nodes)

        print(f"t={step*step_length:.1f}s | {vid} -> ({x:.2f},{y:.2f}) v={speed:.2f}")

traci.close()
print("Simulação terminada.")
