#!/usr/bin/env python3

import traci
from ns import ns

SUMO_CFG = "../../scenario/simple.sumocfg"

# Mapear veículos SUMO -> NodeContainer
vehicle_nodes = {}

def create_ns3_node_with_mobility(x, y, z=0):
    nodes = ns.NodeContainer()
    nodes.Create(1)

    # Position allocator
    positionAlloc = ns.ListPositionAllocator()
    positionAlloc.Add(ns.Vector(x, y, z))

    mobility = ns.MobilityHelper()
    mobility.SetPositionAllocator(positionAlloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)

    return nodes

# --- Iniciar SUMO ---
traci.start(["sumo", "-c", SUMO_CFG])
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
            vehicle_nodes[vid] = create_ns3_node_with_mobility(x, y, 0)
            print(f"[ns-3] Nó criado para {vid}")

        else:
            # Atualizar posição reinstalando mobility
            nodes = vehicle_nodes[vid]

            positionAlloc = ns.ListPositionAllocator()
            positionAlloc.Add(ns.Vector(x, y, 0))

            mobility = ns.MobilityHelper()
            mobility.SetPositionAllocator(positionAlloc)
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
            mobility.Install(nodes)

        print(f"t={step*step_length:.1f}s | {vid} -> ({x:.2f},{y:.2f}) v={speed:.2f}")

traci.close()
print("Simulação terminada.")
