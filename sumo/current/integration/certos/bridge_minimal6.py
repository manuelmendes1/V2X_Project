from ns import ns

# Criar nós
nodes = ns.NodeContainer()
nodes.Create(2)

# WiFi
wifi = ns.WifiHelper()
wifi.SetStandard(ns.WIFI_STANDARD_80211a)

phy = ns.YansWifiPhyHelper()
channel = ns.YansWifiChannelHelper.Default()
phy.SetChannel(channel.Create())

mac = ns.WifiMacHelper()
mac.SetType("ns3::AdhocWifiMac")

devices = wifi.Install(phy, mac, nodes)

# Mobility (nós fixos)
mobility = ns.MobilityHelper()

# Criar o ListPositionAllocator vazio
position_alloc = ns.ListPositionAllocator()

# Adicionar posições manualmente
position_alloc.Add(ns.Vector(0,0,0))
position_alloc.Add(ns.Vector(5,0,0))

mobility.SetPositionAllocator(position_alloc)
mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
mobility.Install(nodes)

# Simulador
ns.Simulator.Run()
ns.Simulator.Destroy()

print("Simulação concluída!")
