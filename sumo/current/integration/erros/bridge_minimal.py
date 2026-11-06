#!/usr/bin/env python3

import traci
from ns import ns

SUMO_CFG = "../scenario/simple.sumocfg"

vehicle_nodes = {}

def create_ns3_node():
    node = ns.Node()

    mobility = ns.ConstantPositionMobilityModel()
    node.AggregateObject(mobility)

    return node


traci.start(["sumo", "-c", SUMO_CFG])
print("SUMO iniciado.")

simulation_time = 60
step_length = 0.1
steps = int(simulation_time / step_length)

for step in range(steps):

    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:

        if vid not in vehicle_nodes:
            vehicle_nodes[vid] = create_ns3_node()
            print(f"[ns-3] Nó criado para {vid}")

        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        # forma segura de obter o mobility model
        mobility = vehicle_nodes[vid].GetObject(
            ns.TypeId.LookupByName("ns3::ConstantPositionMobilityModel")
        )

        mobility.SetPosition(ns.Vector(x, y, 0))

        print(f"t={step*step_length:.1f}s | {vid} -> ({x:.2f},{y:.2f}) v={speed:.2f}")

traci.close()
print("Simulação terminada.")
