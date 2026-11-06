#!/usr/bin/env python3

import traci
import vanetza_py
from ns import ns

# --- Configurações ---
SUMO_CFG = "../scenario/simple.sumocfg"
STEP_LENGTH = 0.1
SIM_TIME = 60

vehicle_nodes = {}
vehicle_devices = {}
vehicle_apps = {}

def create_ns3_node_with_wifi(x, y, z=0):
    nodes = ns.NodeContainer()
    nodes.Create(1)

    # Mobility
    position_alloc = ns.ListPositionAllocator()
    position_alloc.Add(ns.Vector(x, y, z))
    mobility = ns.MobilityHelper()
    mobility.SetPositionAllocator(position_alloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
    mobility.Install(nodes)

    # WiFi 802.11a
    wifi = ns.WifiHelper()
    wifi.SetStandard(ns.WIFI_STANDARD_80211a)
    phy = ns.YansWifiPhyHelper()
    channel = ns.YansWifiChannelHelper.Default()
    phy.SetChannel(channel.Create())
    mac = ns.WifiMacHelper()
    mac.SetType("ns3::AdhocWifiMac")
    devices = wifi.Install(phy, mac, nodes)

    # Internet stack + IPv4
    stack = ns.InternetStackHelper()
    stack.Install(nodes)
    ipv4 = ns.Ipv4AddressHelper()
    ipv4.SetBase(ns.Ipv4Address("10.0.0.0"), ns.Ipv4Mask("255.255.255.0"))
    ipv4.Assign(devices)

    return nodes, devices

# --- Funções UDP Broadcast ---

def install_udp_broadcast(node):
    sock = ns.Socket.CreateSocket(node.Get(0), ns.UdpSocketFactory.GetTypeId())
    sock.SetAllowBroadcast(True)
    sock.Bind(ns.InetSocketAddress(ns.Ipv4Address.GetAny(), 5000))

    def recv_cb(s):
        pkt = s.Recv()
        print(f"[UDP RX] Nó {s.GetNode().GetId()} recebeu {pkt.GetSize()} bytes")

    sock.SetRecvCallback(recv_cb)
    return sock


def send_cam(socket, cam_data):
    # Usar broadcast 255.255.255.255 porta 5000
    addr = ns.InetSocketAddress(ns.Ipv4Address("255.255.255.255"), 5000)
    pkt = ns.Packet(len(cam_data))
    socket.SendTo(pkt, 0, addr)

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

        # Conversão simples metros -> pseudo GPS
        lat = 38.7169 + (y / 10000.0)
        lon = -9.139 + (x / 10000.0)

        cam = vanetza_py.CAM(lat, lon)
        cam_lat, cam_lon = cam.get_position()

        print(f"[CAM] {vid} -> Lat={cam_lat:.6f} Lon={cam_lon:.6f}")

        if vid not in vehicle_nodes:
            # Cria nó ns-3 com WiFi
            nodes, devices = create_ns3_node_with_wifi(x, y, 0)
            vehicle_nodes[vid] = nodes
            vehicle_devices[vid] = devices

            # Instala UDP broadcast
            udp_socket = install_udp_broadcast(nodes)
            vehicle_apps[vid] = udp_socket

            print(f"[ns-3] Nó criado para {vid} com WiFi/UDP")
        else:
            # Atualiza posição criando um novo MobilityHelper
            nodes = vehicle_nodes[vid]
            position_alloc = ns.ListPositionAllocator()
            position_alloc.Add(ns.Vector(x, y, 0))

            mobility = ns.MobilityHelper()
            mobility.SetPositionAllocator(position_alloc)
            mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
            mobility.Install(nodes)

        # --- Envia CAM via UDP ---
        udp_socket = vehicle_apps[vid]
        send_cam(udp_socket, f"{vid}:{lat:.6f},{lon:.6f}".encode())

        print(f"t={current_time:.2f}s | {vid} -> Pos=({x:.2f},{y:.2f}) Vel={speed:.2f} m/s")

    # Sincroniza ns-3
    ns.Simulator.Stop(ns.Seconds(current_time + STEP_LENGTH))
    ns.Simulator.Run()
    current_time += STEP_LENGTH

traci.close()
ns.Simulator.Destroy()
print("Simulação terminada.")
