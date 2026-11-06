from ns import ns

def create_node_with_mobility(x, y, z):

    nodes = ns.NodeContainer()
    nodes.Create(1)

    # Criar position allocator
    positionAlloc = ns.ListPositionAllocator()
    positionAlloc.Add(ns.Vector(x, y, z))

    # Configurar mobility helper
    mobility = ns.MobilityHelper()
    mobility.SetPositionAllocator(positionAlloc)
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel")

    mobility.Install(nodes)

    node = nodes.Get(0)

    return node


if __name__ == "__main__":
    node = create_node_with_mobility(10, 20, 0)
    print("Node criado com mobility sem crashes.")
