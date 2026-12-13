# ADR-004 — Bearer GeoNetworking nativo no link 802.11p do ns-3

**Estado:** aceite (P0-5) · **Data:** 2026-12-13 · **Substitui:** bearer UDP
por omissão descrito na ADR-001

## Contexto

A decisão P0-5, registada em
`scratch/docs/GEONET/DECISAO_TRANSPORTE_NATIVO_P0_5.md`, trocou o bearer
por omissão: o PDU GeoNetworking passou a ser transportado diretamente no
link 802.11p do ns-3 com EtherType `0x8947`, em vez de dentro de um
datagrama UDP broadcast. A ADR-001 continua a descrever a ponte UDP como
mecanismo da Fase 1 e, por isso, ficou desatualizada relativamente ao
código de produção.

## Decisão

1. O runtime de produção usa exclusivamente
   `scratch/vanetza_integration/transport/geo_net_link.h` com
   `PacketSocket` ns-3 e endereço MAC de broadcast.
2. A ponte UDP permanece apenas em harnesses de teste que injetam
   `InetSocketAddress`; não é o bearer por omissão e não é apresentada como
   ITS-G5 nativo.
3. Não existe interoperabilidade externa com equipamentos ITS-G5 reais.
   A prova é interna ao simulador ns-3/Vanetza/SUMO.
4. A identidade continua a ser `stationId`/GN_ADDR; o MAC de link apenas
   resolve a estação emissora no recetor.

## Consequências

- A ADR-001 deve ser lida como histórico da decisão anterior; para o bearer
  atual prevalece esta ADR e o documento P0-5.
- Testes de aceitação: `test_geo_net_link_bearer.py` (EtherType, MTU e
  endereço MAC de origem) e as suítes completas V2X.
- Nenhuma alegação de conformidade ETSI ou interoperabilidade OTA decorre
  desta decisão.
