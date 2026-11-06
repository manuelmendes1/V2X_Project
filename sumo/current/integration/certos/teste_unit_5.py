from ns import ns

# Criar nós
nodes = ns.NodeContainer()
nodes.Create(2)

# Configurar WiFi
wifi = ns.WifiHelper()
wifi.SetStandard(ns.WIFI_STANDARD_80211a)

phy = ns.YansWifiPhyHelper()

# Criar canal e associar ao PHY
channel = ns.YansWifiChannelHelper.Default()
phy.SetChannel(channel.Create())

# Configurar MAC
mac = ns.WifiMacHelper()
mac.SetType("ns3::AdhocWifiMac")

# Instalar WiFi nos nós
devices = wifi.Install(phy, mac, nodes)

print("Dispositivos WiFi instalados:", devices)
