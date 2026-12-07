---
title: "Etapa 11.0 — Revalidação da baseline no checkout atual"
project: "V2X_Project"
stage: "ETAPA_11.0"
status: "REVALIDATED_WITH_PRESERVED_WORKTREE"
date: "2026-12-02"
branch: "fix/v2x-remediation-20261201"
validation_head: "acc7131741355e54056e50bd57195731d643d065"
historical_freeze_commit: "dd24ba9539f676b7c31e3ab21630115f9ad99a0d"
historical_freeze_status: "COMPLETED"
previous_stage_status: "CLOSED_WITH_SCOPE_LIMITS"
next_stage: "ETAPA 11.1 — Auditoria ETSI, Vanetza, ASN.1 e CDD"
---

# Etapa 11.0 — Revalidação da baseline no checkout atual

## 1. Objetivo

Este documento complementa o registo histórico
`ETAPA_11_0_VAM_BASELINE_FREEZE.md`.

O objetivo é confirmar a continuidade documental da baseline CPM,
reproduzir as principais verificações no checkout atual e registar
explicitamente as alterações locais que permanecem por preservar.

Este documento não altera retroativamente os resultados históricos,
não substitui o closeout CPM e não declara a working tree limpa.

## 2. Decisão histórica e continuidade Git

O freeze histórico da Etapa 11.0 permanece `COMPLETED`, com base em:

- Commit: `dd24ba9539f676b7c31e3ab21630115f9ad99a0d`
- Branch no freeze: `feature/vam-etapa11`
- Data: 2026-11-04
- Decisão: entrada na Etapa 11.1 autorizada.

O commit histórico é antecessor do HEAD validado neste documento.

O closeout CPM mantém o estado `CLOSED_WITH_SCOPE_LIMITS`.
O documento encontra-se atualmente em:

`scratch/docs/CPM/Etapa/ETAPA_10_CLOSEOUT.md`

O histórico Git identifica a reorganização de 2026-11-20 como
renomeação R100 do caminho anterior. A comparação entre o documento
no commit do freeze e o documento atual não apresentou diferenças.

## 3. Estado do checkout validado

| Elemento | Resultado |
|---|---|
| Branch | `fix/v2x-remediation-20261201` |
| HEAD | `acc7131741355e54056e50bd57195731d643d065` |
| Último commit | `fix(access): reject malformed GeoNetworking TX packets before send` |
| Working tree | Alterada; oito caminhos locais preservados |
| `git diff --check` | PASS |

A validação deste documento corresponde ao checkout identificado pelo
HEAD acima, juntamente com as alterações locais enumeradas na secção 5.

## 4. Evidência reproduzida

| Área | Resultado observado |
|---|---|
| Build limpo do target de produção `ns3.47-v2x_sumo-default` | PASS |
| Suite VAM | 133/133 PASS |
| `v2x_analyzer` | 11/11 PASS |
| Regressões CAM/DENM/SPATEM/CPM | 61/61 PASS |
| CPM RX pipeline focado | PASS |
| CPM synthetic E2E com PKI | PASS |
| `git diff --check` | PASS |

### 4.1 Build de produção

Comando executado:

`cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2`

Resultado: build limpo do target de produção concluído com código
de saída zero.

O target auxiliar `v2x_test_pki_issuer`, removido pelo clean-first
por não pertencer ao target de produção, foi posteriormente
reconstruído para a execução do teste CPM synthetic E2E.

### 4.2 Suite VAM

Comando executado:

`python3 -m unittest discover -s scratch/test/Red/VAM -p 'test_*.py' -v`

Resultado: 133 testes aprovados, zero falhas.

A suite inclui a validação da preservação de permissões GeoNetworking
como metadados não confiáveis, incluindo os estados ausente,
presente-vazio e presente-com-conteúdo.

### 4.3 Analyzer

Comando executado:

`PYTHONPATH=scratch PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s scratch/v2x_analyzer/tests -v`

Resultado: 11 testes aprovados.

A execução usa `unittest` da biblioteca standard Python, conforme
as instruções do README atual do analyzer.

### 4.4 Regressões de protocolo

A campanha agregada das suites CAM, DENM, SPATEM e CPM reportou
61/61 testes aprovados.

O resumo foi preservado em:

`/tmp/v2x-11.0-protocol-baseline.OTStbm/summary.tsv`

Foram também executadas validações focadas de identidade CAM,
freshness DENM, temporização semântica SPATEM e pipeline RX CPM.

### 4.5 CPM synthetic E2E

O cenário synthetic E2E com PKI terminou com código de saída zero.
Foi observada a geração, transmissão através de ns-3/Vanetza,
verificação criptográfica V3 e entrega semântica CPM no recetor.

Esta evidência não representa uma campanha SUMO de perceção CPM
nem interoperabilidade OTA.

## 5. Alterações locais preservadas

As seguintes oito alterações estavam presentes no checkout e foram
deliberadamente preservadas:

Modificados:

- `scratch/test/Red/VAM/test_vam_real_dcc_access.py`
- `scratch/test/Red/VAM/test_vam_ssp_metadata_wiring.py`
- `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc`
- `scratch/vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.cc`
- `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc`

Não versionados:

- `scratch/test/Red/VAM/test_vam_rx_permissions_integration.cc`
- `scratch/test/Red/VAM/test_vam_rx_permissions_integration.py`
- `scratch/vanetza_integration/rx/rx_context/geonet_rx_permissions.h`

Estas alterações dizem respeito à captura, propagação e teste de
permissões GeoNetworking recebidas como metadados não confiáveis.

Não foram executados `git reset`, `git clean`, stash, reversões ou commits
sobre estas alterações durante esta revalidação. O `cmake --clean-first`
foi usado exclusivamente para limpar e reconstruir o target de produção.

## 6. Limites que permanecem

1. O relatório 10.16 conserva o estado histórico `PARTIAL_OPEN` da
   campanha de 2026-11-02. O closeout CPM de 2026-11-03 documenta
   uma execução tripla posterior com entrega CAM, DENM e SPATEM.
   Os dois resultados devem ser preservados com as respetivas datas.

2. O closeout CPM permanece `CLOSED_WITH_SCOPE_LIMITS`.

3. Não foi demonstrada uma execução simultânea dos quatro serviços
   CAM, DENM, SPATEM e CPM.

4. A evidência atual não constitui certificação ETSI, conformidade
   formal integral nem interoperabilidade OTA.

5. A cobertura criptográfica deve continuar a ser avaliada por
   protocolo e AID. Não se presume segurança de produção uniforme
   para todos os serviços.

6. A revalidação foi feita com oito alterações locais presentes.
   Não representa um freeze de working tree limpa.

## 7. Decisão do gate 11.0

A decisão histórica `ETAPA 11.0 = COMPLETED` mantém-se.

A revalidação do checkout atual fica registada como
`REVALIDATED_WITH_PRESERVED_WORKTREE`, com as exceções e limites
documentados neste relatório.

A Etapa 11.1 permanece autorizada para iniciar a auditoria técnica
e normativa VAM.

Até à conclusão dos respetivos gates, não introduzir código funcional
dependente da edição ASN.1, AID, SSP ou transporte ainda por confirmar.

## 8. Próxima fase

`ETAPA 11.1 — Auditoria ETSI, Vanetza, ASN.1 e CDD`

A auditoria deve identificar a edição normativa aplicável, os módulos
ASN.1/CDD efetivamente instalados, a API Vanetza disponível e os
requisitos de identidade, AID, SSP, segurança e transporte.

A implementação deve reutilizar a arquitetura comum do projeto.
