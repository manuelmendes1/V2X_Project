import traci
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
traci.start(["sumo-gui", "-c", SUMO_CFG])
print("SUMO iniciado.")

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

for step in range(steps):
    traci.simulationStep()

    for vid in traci.vehicle.getIDList():
        x, y = traci.vehicle.getPosition(vid)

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

    # Avança ns-3 no mesmo step
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()
    current_time += STEP_LENGTH

    print(f"t={current_time:.2f}s | veículos ativos: {len(vehicle_nodes)}")

traci.close()
print("Simulação terminada.")
