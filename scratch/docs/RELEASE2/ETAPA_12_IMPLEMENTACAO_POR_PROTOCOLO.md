# ETAPA 12 — implementação por pasta de documentação

**Estado:** inventário de 2026-12-13 · **Escopo:** `scratch/docs/`

Este inventário cruza as 15 sub-pastas de `scratch/docs/` com o código em
`scratch/vanetza_integration/`, `scratch/v2x/`, `scratch/v2x_analyzer/` e
`scratch/test/`. Planos `PROPOSED` com gates normativos fechados não são
implementados por omissão: criar codecs ou handlers antes desses gates
contradiz os próprios planos.

| Pasta | Protocolo / tema | Documentação | Código | Estado real |
|---|---|---|---|---|
| `CAM/`* | CAM | planos e ensaios em `scratch/docs`/Etapa | `vanetza_integration/cam/`, wrappers, testes, analyzer | implementado |
| `CPM/` | Collective Perception | `ETAPA_10_CPM_PLANO.md` agora `EXECUTED_WITH_SCOPE_LIMITS`; `Etapa/ETAPA_10_CLOSEOUT.md` `CLOSED_WITH_SCOPE_LIMITS` | `cpm/`, codec, RX, replay, `metrics/cpm.py` | implementado; `ETAPA_10_16` ainda `PARTIAL_OPEN` |
| `GEONET/` | Bearer nativo 802.11p | `DECISAO_TRANSPORTE_NATIVO_P0_5.md` aceite | `transport/geo_net_link.h`, `PacketSocket`, ADR-004 | implementado; sem ITS-G5 externo |
| `IMZM/` | Interference Management Zone | `ETAPA_12_7_IMZM_PLANO.md` PROPOSED; `protocolVersion UNKNOWN`, gates bloqueados | nenhum | **por implementar — gate normativo aberto** |
| `IVIM/` | In-Vehicle Information | `ETAPA_12_4_IVIM_PLANO.md` PROPOSED; gates bloqueados | nenhum | **por implementar — gate normativo aberto** |
| `MAPEM/` | Map Extended Message | `ETAPA_12_3_MAPEM_PLANO.md` PROPOSED; lacunas explícitas | nenhum | **por implementar — gate normativo aberto** |
| `MIM/` | Manoeuvre Information | `ETAPA_12_8_MIM_PLANO.md` PROPOSED; `protocolVersion UNKNOWN` | nenhum | **por implementar — gate normativo aberto** |
| `MVM/` | Marshalling Vehicle Message | `ETAPA_12_9_MVM_PLANO.md` PROPOSED | nenhum | **por implementar — gate normativo aberto** |
| `PIM/` | Parking Information | `ETAPA_12_10_PIM_PLANO.md` PROPOSED / `implementation_status: BLOCKED` | nenhum | **por implementar — gate normativo aberto** |
| `POIM/` | Parking Availability | `ETAPA_12_6_POIM_PLANO.md` PROPOSED | nenhum | **por implementar — gate normativo aberto** |
| `RELEASE2/` | Fundação e roadmap | `ETAPA_12_0_*_PLANO.md` PROPOSED; roadmap actualizado para VAM `DONE_WITH_SCOPE_LIMITS` | componentes comuns (PacketContext, registo BTP, perfis V3) existem; `ProtocolDescriptor`/LDM dedicados não | **parcial** |
| `RTCMEM/` | Correções GNSS RTCM | `ETAPA_12_5_RTCMEM_PLANO.md` PROPOSED; lacunas confirmadas | nenhum | **por implementar — gate normativo aberto** |
| `SPATEM/` | Signal Phase and Timing | `ETAPA_9_SPATEM_PLANO.txt` CLOSED/VALIDATED | `spatem/`, RSU, wrappers, testes | implementado |
| `SREM/` | Signal Request Extended | `ETAPA_12_1_SREM_PLANO.md` PROPOSED mas lista de lacunas actualizada | `srem/`, handler 2007, AID 140, codec UPER Vanetza, assinatura e verificação V3, `metrics/srem.py` | **implementado com limites**: falta o par SSEM e a correlação SREM↔SSEM em runtime |
| `SSEM/` | Signal Status Extended | `ETAPA_12_2_SSEM_PLANO.md` com gate 12.2.1 encerrado por decisão documentada | codec UPER, política BTP 2008/AID 637, analyzer e fixtures | **implementado com limites**: baseline ASN.1 V2.1.1 instalado; correlação plena SREM↔SSEM por validar |
| `VAM/` | VRU Awareness | `ETAPA_11_VAM_PLANO.md` agora `EXECUTED_WITH_SCOPE_LIMITS`; `docs/etapa11-vam/ETAPA_11_VAM_CLOSEOUT_v2.md` | `vam/`, `vru/`, codec, cluster, `metrics/vam.py` | implementado; limitações de evidência documentadas |

\* A pasta `CAM/` não existe como sub-pasta imediata de `scratch/docs/` neste
checkout; o CAM é rastreado nos planos de etapa e no código/analyzer.

## Critério para novas implementações

Os planos de 10 protocolos estão explicitamente bloqueados por versão
normativa, OID/hash ASN.1 ou `protocolVersion` desconhecido. Implementar
esses protocolos exige primeiro fechar o gate normativo de cada plano.
Não se deve criar codec manual, handler BTP ou perfil de segurança apenas
para "preencher" a pasta. SSEM é a excepção funcional mais próxima: é o
par de SREM já implementado, mas o seu plano também exige auditoria da
edição TS 103 301 V2.3.1 antes do código.
