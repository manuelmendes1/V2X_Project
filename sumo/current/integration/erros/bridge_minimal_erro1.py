#!/usr/bin/env python3

import traci
from ns import ns

SUMO_CFG = "../scenario/simple.sumocfg"

# =========================
# Inicialização ns-3
# =========================

vehicle_nodes = {}

def create_ns3_node():
    node = ns.network.Node()

    mobility = ns.mobility.ConstantPositionMobilityModel()
    node.AggregateObject(mobility)

    return node


# =========================
# Start SUMO
# =========================

traci.start(["sumo", "-c", SUMO_CFG])

print("SUMO iniciado.")

# =========================
# Loop principal sincronizado
# =========================

simulation_time = 60      # segundos
step_length = 0.1         # igual ao SUMO
steps = int(simulation_time / step_length)

for step in range(steps):

    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:

        # Criar nó se ainda não existir
        if vid not in vehicle_nodes:
            vehicle_nodes[vid] = create_ns3_node()
            print(f"[ns-3] Nó criado para {vid}")

        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        mobility = vehicle_nodes[vid].GetObject(
            ns.mobility.ConstantPositionMobilityModel.GetTypeId()
        )

        mobility.SetPosition(ns.core.Vector(x, y, 0))

        print(f"t={step*step_length:.1f}s | {vid} -> ({x:.2f},{y:.2f}) v={speed:.2f}")

traci.close()

print("Simulação terminada.")
