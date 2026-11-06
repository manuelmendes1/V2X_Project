#!/usr/bin/env python3

import traci
import vanetza_py
from ns import ns

# =====================================
# CONFIGURAÇÃO
# =====================================
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

vehicle_nodes = {}
vehicle_sockets = {}

# =====================================
# CRIAR NÓ NS-3 COM WIFI + IP
# =====================================
def create_ns3_node_with_wifi(x, y, z=0):
    nodes = ns.NodeContainer()
    nodes.Create(1)

    # Mobility
    mobility = ns.MobilityHelper()
    position_alloc = ns.ListPositionAllocator()
    position_alloc.Add(ns.Vector(x, y, z))
    mobility.SetPositionAllocator(position_alloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)

    # WiFi
    wifi = ns.WifiHelper()
    wifi.SetStandard(ns.WIFI_STANDARD_80211a)
    phy = ns.YansWifiPhyHelper()
    channel = ns.YansWifiChannelHelper.Default()
    phy.SetChannel(channel.Create())
    mac = ns.WifiMacHelper()
    mac.SetType("ns3::AdhocWifiMac")
    devices = wifi.Install(phy, mac, nodes)

    # Internet Stack
    stack = ns.InternetStackHelper()
    stack.Install(nodes)
    ipv4 = ns.Ipv4AddressHelper()
    ipv4.SetBase(ns.Ipv4Address("10.0.0.0"), ns.Ipv4Mask("255.255.255.0"))
    ipv4.Assign(devices)

    return nodes

# =====================================
# CRIAR SOCKET UDP BROADCAST
# =====================================
def create_udp_socket(node):
    sock = ns.Socket.CreateSocket(node.Get(0), ns.UdpSocketFactory.GetTypeId())
    sock.SetAllowBroadcast(True)
    sock.Bind()
    return sock

# =====================================
# ENVIAR CAM VIA BROADCAST
# =====================================
def send_cam(sock, lat, lon):
    payload_bytes = bytes(f"CAM,{lat},{lon}", "utf-8")
    pkt = ns.Packet(payload_bytes, len(payload_bytes), True)
    dst = ns.InetSocketAddress(ns.Ipv4Address("255.255.255.255"), 5000)
    sock.SendTo(pkt, 0, dst)
    print(f"[ns-3] CAM enviado -> Lat={lat:.6f} Lon={lon:.6f}")

# =====================================
# INICIAR SUMO
# =====================================
traci.start(["sumo", "-c", SUMO_CFG])
print("SUMO iniciado.")

current_time = 0.0
steps = int(SIM_TIME / STEP_LENGTH)

# =====================================
# LOOP PRINCIPAL
# =====================================
for step in range(steps):
    traci.simulationStep()
    vehicles = traci.vehicle.getIDList()

    for vid in vehicles:
        x, y = traci.vehicle.getPosition(vid)
        speed = traci.vehicle.getSpeed(vid)

        # pseudo GPS
        lat = 38.7169 + (y / 10000.0)
        lon = -9.139 + (x / 10000.0)
        cam = vanetza_py.CAM(lat, lon)
        cam_lat, cam_lon = cam.get_position()

        print(f"[CAM] {vid} -> Lat={cam_lat:.6f} Lon={cam_lon:.6f}")

        # Criar nó e socket apenas uma vez
        if vid not in vehicle_nodes:
            node = create_ns3_node_with_wifi(x, y)
            vehicle_nodes[vid] = node
            sock = create_udp_socket(node)
            vehicle_sockets[vid] = sock
            print(f"[ns-3] Nó e socket criados para {vid}")

        # Enviar CAM usando socket existente
        send_cam(vehicle_sockets[vid], cam_lat, cam_lon)

        print(f"t={current_time:.2f}s | {vid} -> Pos=({x:.2f},{y:.2f}) Vel={speed:.2f} m/s")

    # Executar ns-3 para o próximo passo
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()
    current_time += STEP_LENGTH

traci.close()
ns.Simulator.Destroy()
print("Simulação terminada.")
