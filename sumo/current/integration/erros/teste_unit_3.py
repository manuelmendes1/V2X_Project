from ns import ns
#ns3::Ptr<ns3::Object>
def create_single_node_with_mobility(x=10, y=5, z=1):
	# Criar apenas um Node
	node = ns.Node()
	nodx = ns.Node() 
	# Criar apenas um MobilityModel

#	print("AS funções do mobility :: dir(ns.Node()) :: \n\n ")
#	print(dir(ns.Node()))

#	print("AS funções do mobility :: dir(ns.Node().GetObject()) :: \n\n ")
#	print(dir(ns.Node().GetInstanceTypeId()))
	#    mod = nodx.AggregateObject()

#	pos = ns.ConstantPositionMobilityModel().GetPosition()

#	print("AS funções do mobility ::mobility = ns.ConstantPositionMobilityModel().SetPosition(ns.Vector(x, y, z)) :: \n\n ")

#	print(dir(mobility))

	mobility = ns.ConstantPositionMobilityModel()

	print(dir(mobility))
	print()
	print(mobility)
	print(mobility.GetReferenceCount())
	print(mobility.__getstate__())
	print(mobility.GetInstanceTypeId())
	print(mobility.Ref())

	mob = mobility.__new__(ns.ConstantPositionMobilityModel)

# Inicializar manualmente (chama o __init__)
	mob.__init__()

# Definir a posição
	mob.SetPosition(ns.Vector(10, 20, 0))

# Ler a posição
	pos = mob.GetPosition()
	print("Position via __new__:", pos)

#	print(dir(coisa))
	print()
#	print(coisa)

	union = ns.CreateObject()
	union3 = union.__new__(ns.ConstantPositionMobilityModel)

	print(dir(union3))
	print()
	print(union3)
	print("\n\n\n ola \n\n\n")


	union2 = mobility.AggregateObject(union)

	print(dir(union2))
	print()
	print(union2)


	#get_pos = mobility.GetPosition()

	#print(dir(get_pos))
	#print()
	#print(get_pos)



	#print(dir(mod))
	#print("AS funções do pos :: pos = ns.ConstantPositionMobilityModel().GetPosition() :: \n\n ")
#	print(dir(pos))

	# Agregar MobilityModel ao Node — apenas uma vez
	#node.AggregateObject(mobility)

	# Definir posição
	#mobility.SetPosition(ns.Vector(x, y, z))

	return node, union, union2

# --- Teste ---
if __name__ == "__main__":
	node, mobility, pos = create_single_node_with_mobility(10, 20, 0)
	print("Node criado:", node)
	print("MobilityModel criado:", mobility)
	print("Posição do MobilityModel criado:", pos)
