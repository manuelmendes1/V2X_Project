#!/usr/bin/env python3
import os
import subprocess

PROJECT_DIR = os.path.dirname(os.path.abspath(__file__))

net_file = os.path.join(PROJECT_DIR, "mini.net.xml")
trips_file = os.path.join(PROJECT_DIR, "mini.trips.xml")
rou_file = os.path.join(PROJECT_DIR, "mini.rou.xml")
sumocfg_file = os.path.join(PROJECT_DIR, "mini.sumocfg")

# Limpar arquivos antigos
for f in [net_file, trips_file, rou_file, sumocfg_file]:
    if os.path.exists(f):
        os.remove(f)

# 1️⃣ Gerar rede 3x3
subprocess.run([
    "netgenerate",
    "--grid", "--grid.number", "3",
    "-o", net_file
], check=True)
print("Rede gerada:", net_file)

# 2️⃣ Gerar trips aleatórios
SUMO_TOOLS = os.path.expanduser("~/sumo-src/sumo/tools")  # Atualiza se necessário
subprocess.run([
    "python3",
    os.path.join(SUMO_TOOLS, "randomTrips.py"),
    "-n", net_file,
    "-o", trips_file,
    "-e", "100",
    "--prefix", "veh",
    "--seed", "42"
], check=True)
print("Trips geradas:", trips_file)

# 3️⃣ Gerar rotas
subprocess.run([
    "duarouter",
    "-n", net_file,
    "-t", trips_file,
    "-o", rou_file
], check=True)
print("Rotas geradas:", rou_file)

# 4️⃣ Criar SUMO config
sumocfg_content = f"""<configuration>
    <input>
        <net-file value="{net_file}"/>
        <route-files value="{rou_file}"/>
    </input>
    <time>
        <begin value="0"/>
        <end value="100"/>
        <step-length value="1"/>
    </time>
</configuration>
"""
with open(sumocfg_file, "w") as f:
    f.write(sumocfg_content)
print("Arquivo SUMO config criado:", sumocfg_file)
