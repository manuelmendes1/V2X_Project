from ns import ns

# 1️⃣ Criar nó
node = ns.Node()
print("Node criado:", node)

# 2️⃣ Instalar mobilidade corretamente via Helper
mobilityHelper = ns.MobilityHelper()
mobilityHelper.SetMobilityModel("ns3::ConstantPositionMobilityModel")
mobilityHelper.Install(node)
print("Mobilidade instalada")

# 3️⃣ Obter o TypeId correto
mobility_typeid = ns.TypeId.LookupByName("ns3::MobilityModel")
print("TypeId obtido:", mobility_typeid)

# 4️⃣ Obter o MobilityModel do Node
mobility = node.GetObject(ns.ConstantPositionMobilityModel)
print("Posição:", pos.x, pos.y, pos.z)

print("Mobility obtido:", mobility)

# 5️⃣ Atualizar posição
mobility.SetPosition(ns.Vector(10.0, 20.0, 0.0))
pos = mobility.GetPosition()
print("Posição:", pos.x, pos.y, pos.z)
