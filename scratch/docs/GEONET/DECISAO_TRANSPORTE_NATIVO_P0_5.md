# Decisão P0-5 — GeoNetworking nativo no link-layer

**Estado:** aceite
**Âmbito:** bearer entre o adaptador de acesso Vanetza e o canal 802.11p do ns-3
**Dependências:** P0-1 (identidade de estação), P1-5 (`TxBridgeScope`), P1-3 (filas DCC)

## 1. Problema

O baseline transportava o PDU GeoNetworking dentro de um datagrama UDP
broadcast na porta 5000. Esse bearer:

- acrescentava cabeçalhos IPv4/UDP que não existem no perfil ETSI ITS-G5;
- tornava a entrega dependente de endereços IPv4 e da rede 10.0.0.0/24;
- impedia que o recetor conhecesse o emissor pelo endereço de link;
- não representava o EtherType GeoNetworking nem o broadcast 802.11p;
- tornava os testes sensíveis a portas e rotas que não fazem parte do
  protocolo.

## 2. Decisão

O PDU GeoNetworking é transportado diretamente como payload de link-layer
num `PacketSocket` ns-3, com:

| Parâmetro | Valor |
| --- | --- |
| EtherType | `0x8947` (ETSI GeoNetworking) |
| Endereço de destino | `Mac48Address::GetBroadcast()` |
| Dispositivo | `WifiNetDevice` da estação |
| Socket | `ns3::PacketSocket` |
| Resolução do emissor no RX | MAC de origem fornecido pelo `PacketSocketAddress` |

A implementação está centralizada em
`scratch/vanetza_integration/transport/geo_net_link.h`:

- `kGeoNetEtherType` define o EtherType;
- `CreateGeoNetLinkSocket()` cria, liga e regista o callback de receção;
- `MakeGeoNetBroadcastAddress()` constrói o destino broadcast no
  dispositivo Wi-Fi correto.

O `Ns3AccessAdapter` usa `MakeGeoNetBroadcastAddress()` em todos os caminhos
de transmissão (primeira transmissão, duplicados de teste e transmissões
internas do router). O `VanetzaRuntime::ReceivePacket()` aceita
`PacketSocketAddress` e resolve o emissor com
`StationEndpointRegistry::GetByMac()`.

## 3. Alternativas rejeitadas

1. **Manter UDP documentado.** Rejeitada por não representar o perfil
   ETSI, por introduzir uma porta de aplicação fictícia e por impedir a
   validação de identidade no link.
2. **Usar `RawSocket`/`Pcap` diretamente.** Rejeitada por duplicar a
   integração com o `WifiNetDevice` e por não preservar as tags ns-3
   (`PacketIdTag`) usadas na correlação TX/RX.
3. **Inferir o emissor pelo endereço IPv4.** Rejeitada porque o bearer
   nativo não transporta IPv4 e porque MAC e IPv4 são identidades
   independentes.

## 4. Compatibilidade e fronteiras

- O caminho UDP antigo permanece apenas como compatibilidade de testes
  focados que injetam `InetSocketAddress`; o runtime de produção usa
  exclusivamente o bearer nativo.
- A identidade ITS continua a ser `stationId`/GN_ADDR. O MAC de link é
  usado apenas para resolver a estação emissora; não substitui a
  identidade GeoNetworking.
- O PDU é entregue intacto ao router Vanetza. O adaptador não acrescenta
  length-prefix, cabeçalho proprietário ou assinatura adicional.
- O MTU do link é respeitado; o teste de aceitação cobre um PDU de 1400
  bytes.

## 5. Evidência de aceitação

Teste de runtime
`scratch/test/Red/Access/test_geo_net_link_bearer.py` (harness
`test_geo_net_link_bearer.cc`):

- duas estações 802.11p independentes;
- envio de PDUs de 320, 1400 e 1 byte;
- recetor observa `PacketSocketAddress` (nunca `InetSocketAddress`);
- EtherType observado `0x8947`;
- MAC de origem igual ao MAC do emissor;
- payload recebido byte a byte igual ao enviado;
- MTU respeitado.

Teste de contrato
`scratch/test/Red/Access/test_geo_net_link_contract.py`:

- os builders de veículo e de estação ITS usam
  `CreateGeoNetLinkSocket()`;
- não existe `UdpSocketFactory` nem a porta 5000 nesses builders;
- o access adapter não usa `10.0.0.255` nem `InetSocketAddress`;
- o RX resolve o emissor por MAC.

## 6. Consequências

- O tráfego de produção deixa de depender de IPv4.
- O recetor passa a ter uma identidade de link verificável e distinta da
  identidade GeoNetworking.
- Os testes de runtime deixam de precisar de uma rede IPv4 configurada
  para o bearer.
- A validação aplicacional (CAM/DENM/VAM) continua a depender da PKI e
  das CRLs configuradas; o bearer não altera essa fronteira.
