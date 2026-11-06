#!/usr/bin/env python3

import traci
import vanetza_py
from ns import ns

# ==========================
# CONFIGURAÇÃO
# ==========================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

# 🔥 Obrigatório para usar simulação em tempo real
ns.GlobalValue.Bind(
    "SimulatorImplementationType",
    ns.StringValue("ns3::RealtimeSimulatorImpl")
)

vehicle_nodes = {}
vehicle_sockets = {}

# ==========================
# Função para criar um nó WiFi
# ==========================
def create_node(x, y):

    node = ns.Node()

    # Mobilidade concreta
    mob = ns.ConstantPositionMobilityModel()
    mob.SetPosition(ns.Vector(x, y, 0))
    node.AggregateObject(mob)

    # WiFi
    wifi = ns.WifiHelper()
    wifi.SetStandard(ns.WIFI_STANDARD_80211a)

    phy = ns.YansWifiPhyHelper()
    channel = ns.YansWifiChannelHelper.Default()
    phy.SetChannel(channel.Create())

    mac = ns.WifiMacHelper()
    mac.SetType("ns3::AdhocWifiMac")

    devices = wifi.Install(phy, mac, node)

    # Stack TCP/IP
    stack = ns.InternetStackHelper()
    stack.SetIpv6StackInstall(False)
    stack.Install(node)

    ipv4 = ns.Ipv4AddressHelper()
    ipv4.SetBase(ns.Ipv4Address("10.0.0.0"),
                 ns.Ipv4Mask("255.255.255.0"))
    ipv4.Assign(devices)

    return node

# ==========================
# Funções UDP
# ==========================
def install_udp(node):

    sock = ns.Socket.CreateSocket(
        node,
        ns.UdpSocketFactory.GetTypeId()
    )

    sock.SetAllowBroadcast(True)
    sock.Bind(ns.InetSocketAddress(ns.Ipv4Address.GetAny(), 5000))

    return sock

def send_cam(sock, data):

    addr = ns.InetSocketAddress(
        ns.Ipv4Address("255.255.255.255"),
        5000
    )

    pkt = ns.Packet(len(data))
    sock.SendTo(pkt, 0, addr)

# ==========================
# Inicializar SUMO
# ==========================
traci.start(["sumo", "-c", SUMO_CFG])
print("SUMO iniciado.")

ns.Simulator.Stop(ns.Seconds(SIM_TIME))

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

# ==========================
# Loop principal
# ==========================
for step in range(steps):

    traci.simulationStep()

    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:

        x, y = traci.vehicle.getPosition(vid)

        if vid not in vehicle_nodes:

            node = create_node(x, y)
            vehicle_nodes[vid] = node
            vehicle_sockets[vid] = install_udp(node)

            print(f"[ns-3] Nó criado para {vid}")

        # Atualiza posição usando ConstantPositionMobilityModel
        mob = vehicle_nodes[vid].GetObject(ns.ConstantPositionMobilityModel)()
        mob.SetPosition(ns.Vector(x, y, 0))

        # Enviar CAM
        send_cam(vehicle_sockets[vid],
                 f"{vid}:{x},{y}".encode())

    # 🔥 Avança apenas o tempo necessário
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()

    current_time += STEP_LENGTH

# ==========================
# Fechar SUMO e destruir simulação
# ==========================
traci.close()
ns.Simulator.Destroy()

print("Simulação terminada.")
