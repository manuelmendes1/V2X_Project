#!/usr/bin/env python3

import traci
import vanetza_py
from ns import ns

SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

vehicle_nodes = {}

def create_ns3_node_with_mobility(x, y, z=0):
    nodes = ns.NodeContainer()
    nodes.Create(1)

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

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

for step in range(steps):
    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()
    for vid in vehicles:
        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        # Conversão simples metros → pseudo GPS (teste)
        lat = 38.7169 + (y / 10000.0)
        lon = -9.139 + (x / 10000.0)

        cam = vanetza_py.CAM(lat, lon)
        cam_lat, cam_lon = cam.get_position()

        print(f"[CAM] {vid} -> Lat={cam_lat:.6f} Lon={cam_lon:.6f}")

        if vid not in vehicle_nodes:
            vehicle_nodes[vid] = create_ns3_node_with_mobility(x, y, 0)
            print(f"[ns-3] Nó criado para {vid}")

        else:
            # Atualiza posição reinstalando mobility
            nodes = vehicle_nodes[vid]
            positionAlloc = ns.ListPositionAllocator()
            positionAlloc.Add(ns.Vector(x, y, 0))

            mobility = ns.MobilityHelper()
            mobility.SetPositionAllocator(positionAlloc)
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
            mobility.Install(nodes)

        print(f"t={current_time:.2f}s | {vid} -> Pos=({x:.2f},{y:.2f}) Vel={speed:.2f} m/s")

    # Sincroniza ns-3 para o mesmo intervalo
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()
    current_time += STEP_LENGTH

traci.close()
print("Simulação terminada.")
