from ns import ns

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

	set_pos = mobility.SetPosition(ns.Vector(x,y,z))

	print(dir(set_pos))
	print()
	print(set_pos)

	get_pos = mobility.GetPosition()

	print(dir(get_pos))
	print()
	print(get_pos)



	#print(dir(mod))
	#print("AS funções do pos :: pos = ns.ConstantPositionMobilityModel().GetPosition() :: \n\n ")
#	print(dir(pos))

	# Agregar MobilityModel ao Node — apenas uma vez
	#node.AggregateObject(mobility)

	# Definir posição
	#mobility.SetPosition(ns.Vector(x, y, z))

	return node, mobility, get_pos

# --- Teste ---
if __name__ == "__main__":
	node, mobility, pos = create_single_node_with_mobility(10.0, 20.0, 0.0)
	print("Node criado:", node)
	print("MobilityModel criado:", mobility)
	print("Posição do MobilityModel criado:", pos)
