from ns import ns

# Criar nós
nodes = ns.NodeContainer()
nodes.Create(2)

# WiFi adhoc
wifi = ns.WifiHelper.Default()
wifi.SetStandard(ns.WIFI_STANDARD_80211a)

phy = ns.YansWifiPhyHelper.Default()
channel = ns.YansWifiChannelHelper.Default()
phy.SetChannel(channel.Create())

mac = ns.WifiMacHelper()
mac.SetType("ns3::AdhocWifiMac")

devices = wifi.Install(phy, mac, nodes)

# Mobility
mobility = ns.MobilityHelper()
mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")
mobility.Install(nodes)

# Internet
stack = ns.InternetStackHelper()
stack.Install(nodes)

address = ns.Ipv4AddressHelper()
address.SetBase(ns.Ipv4Address("10.1.1.0"),
                ns.Ipv4Mask("255.255.255.0"))
interfaces = address.Assign(devices)

# Socket receção
recv_socket = ns.Socket.CreateSocket(
    nodes.Get(1),
    ns.TypeId.LookupByName("ns3::UdpSocketFactory")
)

local = ns.InetSocketAddress(
    ns.Ipv4Address.GetAny(),
    9999
)

recv_socket.Bind(local)

def recv_callback(socket):
    packet = socket.Recv()
    print("[RECEBIDO] tamanho:", packet.GetSize())

recv_socket.SetRecvCallback(recv_callback)

# Socket envio
send_socket = ns.Socket.CreateSocket(
    nodes.Get(0),
    ns.TypeId.LookupByName("ns3::UdpSocketFactory")
)

remote = ns.InetSocketAddress(
    ns.Ipv4Address("255.255.255.255"),
    9999
)

send_socket.SetAllowBroadcast(True)

def send_cam():
    msg = b"CAM TESTE"
    packet = ns.Packet(msg, len(msg))
    send_socket.SendTo(packet, 0, remote)
    print("[ENVIADO]")

ns.Simulator.Schedule(ns.Seconds(1.0), send_cam)

ns.Simulator.Stop(ns.Seconds(3.0))
ns.Simulator.Run()
ns.Simulator.Destroy()
