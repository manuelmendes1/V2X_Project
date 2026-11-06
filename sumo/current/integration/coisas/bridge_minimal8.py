#!/usr/bin/env python3
import traci
import sys
from ns import ns

# ==========================
# CONFIGURAÇÃO
# ==========================
SUMO_CFG = "../scenario/simple.sumocfg"  # caminho para o ficheiro .sumocfg
SIM_TIME = 60.0                          # duração da simulação em segundos
TIME_STEP = 0.1                           # passo do SUMO
MAX_VEHICLES = 10                         # número máximo de veículos esperados

# ==========================
# INICIALIZAÇÃO SUMO
# ==========================
print("Iniciando SUMO...")
traci.start(["sumo", "-c", SUMO_CFG, "--step-length", str(TIME_STEP)])
print("SUMO iniciado.")

# ==========================
# CRIAÇÃO DE NODES NS-3
# ==========================
nodes = ns.NodeContainer()
nodes.Create(MAX_VEHICLES)

# ==========================
# CONFIGURAÇÃO WIFI
# ==========================
wifi = ns.WifiHelper()
wifi.SetStandard(ns.WIFI_STANDARD_80211p)

phy = ns.YansWifiPhyHelper()
channel = ns.YansWifiChannelHelper()
channel.SetPropagationDelay("ns3::ConstantSpeedPropagationDelayModel")
channel.AddPropagationLoss("ns3::FriisPropagationLossModel")
phy.SetChannel(channel.Create())

mac = ns.WifiMacHelper()
mac.SetType("ns3::AdhocWifiMac")
devices = wifi.Install(phy, mac, nodes)

# ==========================
# PILHA DE INTERNET
# ==========================
internet = ns.InternetStackHelper()
internet.Install(nodes)

ipv4 = ns.Ipv4AddressHelper()
ipv4.SetBase(ns.Ipv4Address("10.1.1.0"), ns.Ipv4Mask("255.255.255.0"))
interfaces = ipv4.Assign(devices)

# ==========================
# MOBILITY (posições iniciais)
# ==========================
mobility = ns.MobilityHelper()
positionAlloc = ns.ListPositionAllocator()
for i in range(MAX_VEHICLES):
    positionAlloc.Add(ns.Vector(0, 0, 0))  # posições iniciais 0,0
mobility.SetPositionAllocator(positionAlloc)
mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
mobility.Install(nodes)

# ==========================
# LOOP DE SIMULAÇÃO SUMO ↔ NS-3
# ==========================
current_time = 0.0

while current_time < SIM_TIME:
    traci.simulationStep()
    vehicles = traci.vehicle.getIDList()

    for idx, vid in enumerate(vehicles):
        if idx >= MAX_VEHICLES:
            break

        x, y = traci.vehicle.getPosition(vid)
        node = nodes.Get(idx)

        # ⚠️ IMPORTANTE: usar o tipo concreto instalado
        mob = node.GetObject(
            ns.ConstantPositionMobilityModel.GetTypeId()
        )

        if mob is not None:
            mob.SetPosition(ns.Vector(x, y, 0))

        vel = traci.vehicle.getSpeed(vid)

        print(
            f"t={current_time:.2f}s | {vid} | "
            f"Pos=({x:.2f},{y:.2f}) | Vel={vel:.2f} m/s"
        )

    current_time += TIME_STEP

traci.close()
print("Simulação terminada com sucesso.")
