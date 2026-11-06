import traci
from ns import ns

SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

traci.start(["sumo", "-c", SUMO_CFG])

vehicle_nodes = {}  # Armazena Node+Mobility por vehicle_id

current_time = 0.0
while current_time < SIM_TIME:
    traci.simulationStep()
    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:
        x, y = traci.vehicle.getPosition(vid)

        if vid not in vehicle_nodes:
            # Criar Node e MobilityModel apenas 1 vez
            node = ns.Node()
            mob = ns.ConstantPositionMobilityModel()
            node.AggregateObject(mob)
            vehicle_nodes[vid] = (node, mob)
        else:
            node, mob = vehicle_nodes[vid]

        # Atualizar posição do MobilityModel existente
        mob.SetPosition(ns.Vector(x, y, 0))

        # Exemplo simples de envio UDP
        sock = ns.Socket.CreateSocket(node, ns.TypeId.LookupByName("ns3::UdpSocketFactory"))
        data = f"{vid}:{x},{y}".encode()
        pkt = ns.Packet(data, len(data))
        sock.Send(pkt)

    ns.Simulator.Run(ns.Seconds(current_time + STEP_LENGTH))
    current_time += STEP_LENGTH

ns.Simulator.Destroy()
traci.close()
