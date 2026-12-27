---
title: "Etapa 12 — Roadmap V2X Release 2 — Especificação Mestre"
status: "PROPOSED"
type: "ARCHITECTURE AND MULTI-PROTOCOL DELIVERY SPECIFICATION"
date: 2026-12-27
project: "ns-3.47 + Vanetza + SUMO V2X Integration"
stage: "ETAPA 12"
scope: "Shared protocol foundation and ten individual V2X protocol plans"
baseline_commit: "b6a78d49351d0db6df5aa82a63dc5747626ad2fe"
baseline_branch: "feat/ssem-e2e-closeout-12-2-15-17-20261225"
baseline_worktree: "DIRTY — 20 modified/untracked paths observed 2026-12-27; preserve SREM/SSEM, evidence and plan work"
upstream_vanetza_commit: "12eb84d6fac022d1b5d942bad08707a0c9a1291a"
upstream_vanetza_version: "26.09"
installed_vanetza_version: "26.02"
previous_stage: "ETAPA 11 — VAM / DONE_WITH_SCOPE_LIMITS — TX/RX validado"
related_plan:
  - "[[ETAPA_10_CPM_PLANO]]"
  - "[[ETAPA_11_VAM_PLANO]]"
  - "[[ETAPA_9_SPATEM_PLANO]]"
  - "[[ETAPA_12_INDICE]]"
related_state:
  - "[[CURRENT_STATE]]"
  - "[[DOCUMENT_STATUS]]"
---

# Etapa 12 — Roadmap V2X Release 2 — Especificação Mestre

## 1. Objetivo

Esta especificação define a arquitetura, os gates, a sequência e os contratos comuns para dez novos planos individuais de protocolos V2X, integrados no projeto existente ns-3.47 + Vanetza + SUMO.

O resultado pretendido não é uma coleção de codecs isolados. Cada protocolo deverá demonstrar, quando implementado, um percurso verificável:

```text
source / application state
    -> protocol-specific generation and lifecycle
    -> neutral domain model
    -> ASN.1 / UPER codec
    -> security with the correct ITS-AID and SSP
    -> shared BTP / GeoNetworking / ns-3 access path
    -> shared RX verification and decode
    -> protocol-specific semantic validation and replay policy
    -> LDM or application delivery
    -> PacketContext, logging and v2x_analyzer evidence
```

Esta etapa produz **documentação de planeamento**. Não implementa código, não altera a configuração de produção, não cria commits e não publica alterações.

## 2. Decisões aprovadas

1. **Cobertura:** máxima cobertura viável, com dez planos individuais e exclusões fundamentadas.
2. **Arquitetura:** kernel partilhado mínimo e módulos neutros finos por protocolo.
3. **Vanetza:** o upstream 26.09 foi construído e os seus 117 testes passaram isoladamente, mas a integração ns-3 falha numa incompatibilidade de tipo na API de `DefaultSignHeaderPolicy` e num `-Werror` do GCC 15. Manter a instalação 26.02 até haver correção upstream ou adaptação compatível e regressão da integração.
4. **Normativa:** somente especificações Release 2 publicadas no baseline; drafts são registados separadamente.
5. **Serviços transversais:** DCC, PKI/CRL, PoTi, LDM, SAEM e MRM são fundação partilhada, não planos duplicados por mensagem.
6. **Destino:** `scratch/docs/<PROTOCOLO>/`, com índice mestre em `scratch/docs/RELEASE2/`.
7. **Validação:** TDD RED→GREEN e evidência separada de source, build e runtime.
8. **Git:** preservar todas as alterações PKI/CRL não commitadas; nenhum push sem autorização explícita.

## 3. Estado atual e evidência

### 3.1 Baseline do projeto

| Elemento | Evidência | Interpretação |
|---|---|---|
| Commit atual | `b6a78d49351d0db6df5aa82a63dc5747626ad2fe` | Baseline em `origin/main`; árvore equivalente ao HEAD local `164f350` |
| Snapshot histórico da escrita original | `754a4b4f366f2c2b788922f86dbfa48d63b3d8ae` | Baseline mais recente observado durante a escrita dos planos |
| Snapshot inicial do audit | `8e061910929c8888a692d84101d426bafb8e9cc4` | Estado no início da auditoria |
| Snapshot intermédio | `1266d8a264b3beb58c1854a54deca6d51d05309d` | Baseline histórico usado pelos primeiros planos 12.0–12.2 |
| Branch | `feat/ssem-e2e-closeout-12-2-15-17-20261225` | Branch de trabalho local; `origin/main` em `b6a78d4` |
| Worktree | 20 paths modificados/não rastreados no snapshot observado em 2026-12-27 | SREM/SSEM, evidência e planos; preservar e revalidar sempre antes de implementação |
| Vanetza instalado | `~/opt/vanetza-cpm-gcc11`, versão 26.02 | Prefixo efetivamente ligado |
| Vanetza upstream | `12eb84d6fac022d1b5d942bad08707a0c9a1291a`, versão 26.09 | Referência de capacidades, não baseline binário |
| Produção | `scratch/CMakeLists.txt:437-456` | Um único executável `v2x_sumo`; alvos objeto por protocolo |
| Testes | `scratch/test/run_tests.py:14-27,69-78` | Descoberta automática em `Green/` e `Red/` |

A configuração local exige segurança V3 e bibliotecas R2 em `scratch/CMakeLists.txt:9-20,83-100`. Isso não demonstra que todos os AIDs têm signer/verifier configurado. No fecho desta sessão apareceram, por outro processo, alterações em `.github/workflows/v2x-ci.yml` e `scratch/test/Green/Support/test_v2x_ci_workflow.py`; não foram tocadas e devem ser preservadas.

### 3.2 Arquitetura local confirmada

| Componente | Evidência | Estado |
|---|---|---|
| Dispatcher BTP por porta | `wrappers/vanetza/btp/vanetza_btp_adapter.cc:100-123,518` | Reutilizável |
| Handlers CAM/DENM/CPM/SPATEM/VAM | `vanetza_runtime/vanetza_runtime.cc:275-277,420-422,488-490,577-579,660-662` | Existentes, mas duplicados |
| PacketContext | `context/packet/packet_context.h:45-169` | Fronteira neutra comum |
| PayloadType | `context/packet/packet_types.h:11-42` | Só CAM, DENM, SPATEM, CPM e VAM |
| Segurança V3 | `wrappers/vanetza/security/v2x_v3_security_profile.h:16-30` | Só AIDs 36, 37, 137 e 639 |
| Fail-closed para AID desconhecido | `wrappers/vanetza/security/v2x_v3_verify_service.cc:157-193` | Bom padrão a preservar |
| CPM RX | `cpm/rx/cpm_rx_pipeline.cc` | Melhor referência RX R2 |
| SPATEM RSU | `spatem/emitter/spatem_rsu_runtime.cc:43-209` | Melhor referência de origem RSU |
| VAM | `docs/etapa11-vam/ETAPA_11_VAM_CLOSEOUT_v2.md` | `DONE_WITH_SCOPE_LIMITS`; TX/RX, assinatura, verificação e cluster validados |
| Analyzer | `v2x_analyzer/metrics/cpm.py`, `rx_pipeline.py`, `tx_pipeline.py` | Métricas por protocolo, parcialmente hardcoded |

### 3.3 Capacidades Vanetza confirmadas

| Camada | Upstream 26.09 | Instalação local 26.02 | Consequência |
|---|---|---|---|
| ASN.1 R1 | CAM, DENM, CPM, MAPEM, SPATEM, IVIM, RTCMEM, SREM, SSEM | Wrappers MAPEM/IVIM/RTCMEM/SREM/SSEM presentes | Codec não implica serviço |
| ASN.1 R2 | CAM, DENM, CPM, VAM, POIM | R2 e security R2 ligados | POIM local é schema legado |
| Facilities | CAM, MAP, SPAT, prioridade SREM/SSEM, path | Só CAM/path history expostos | Builders upstream não estão disponíveis localmente |
| Aplicações | Exemplos e testes; sem facility completa integrada com SUMO | Integração própria do projeto | Lifecycle e transporte são responsabilidade do projeto |
| BTP | Portas e dispatcher A/B | Dispatcher próprio por porta | Novos protocolos podem reutilizar abstração |
| GeoNetworking | SHB/GBC; GUC/GAC/TSB rejeitados | SHB/GBC no adapter | Perfis que exijam GUC/GAC ficam bloqueados |
| Segurança v3 | Política/cadeia/trust/revocation; validador padrão não verifica assinaturas de certificados | Comportamento binário exato ainda não reproduzido | Gate de validação criptográfica da cadeia é obrigatório |

Fontes upstream principais:

- `vanetza/facilities/CMakeLists.txt:1-14`
- `vanetza/facilities/priority_functions.hpp:18-101`
- `docs/recipes/srem-ssem.md:5-11`
- `vanetza/btp/ports.hpp:16-47`
- `vanetza/common/its_aid.hpp:19-43`
- `vanetza/asn1/asn1c_its_sources.txt:52,54,111,243,338,465,534-536`
- `vanetza/asn1/asn1c_its_r2_sources.txt:40,71,88,254,410`
- `vanetza/geonet/router.cpp:361-374`
- `vanetza/security/v3/certificate_validator.cpp:69-104,168-173,222-225`

## 4. Arquitetura alvo

### 4.1 Princípio

Criar um **núcleo de protocolo mínimo**, não um framework genérico. O núcleo descreve contratos comuns; cada protocolo mantém a sua semântica, lifecycle e validação em módulos próprios.

```text
SUMO / synthetic source / service provider
    -> protocol domain service
    -> neutral protocol model
    -> protocol codec adapter
    -> shared security broker
    -> shared transport gateway
    -> BTP / GeoNetworking / ns-3
    -> shared RX boundary
    -> protocol security / decode / semantic validation
    -> replay and freshness policy
    -> LDM or application consumer
    -> shared logging and analyzer
```

### 4.2 `ProtocolDescriptor`

Contrato proposto, ainda não implementado:

| Campo | Responsabilidade |
|---|---|
| `id` / `name` | Identificador interno e nome estável para logs/analyzer |
| `familyId` | Agrupa variantes que partilham semântica, AID ou transporte, como AVM e POIM |
| `profileId` | Distingue variantes dentro da família, como MIM/MVM ou POIM genérico/PA |
| `messageId` | Valor ASN.1 do header quando aplicável |
| `protocolVersion` | Valor exigido pela edição normativa quando aplicável |
| `transportProfile` | Perfil neutro `btp-gn`, `ip-tls`, `ip-dtls`, `https` ou outro aprovado |
| `btpPort` / `btpType` | Metadados opcionais, obrigatórios apenas no perfil BTP |
| `itsAid` | AID usado na segurança; pode ser partilhado dentro da mesma família |
| `sspPolicy` | Validação semântica do SSP |
| `codec` | Encode/decode do modelo neutro |
| `generator` | Política de geração e lifecycle |
| `validator` | Validação semântica RX |
| `replayPolicy` | Chave, janela e ordenação |
| `consumer` | LDM ou aplicação |
| `analyzerProfile` | Métricas específicas |

O descriptor não deve conter tipos ASN.1, tipos Vanetza ou tipos SUMO. A ligação ocorre em adaptadores por protocolo. O registry usa `(familyId, profileId, messageId)` como identidade lógica; porta BTP e AID podem repetir-se dentro da mesma família, mas dispatch e segurança continuam fail-closed.

### 4.3 Fronteiras obrigatórias

1. **Domínio neutro:** SUMO, aplicação e analyzer não conhecem structs ASN.1.
2. **Codec isolado:** UPER, CDD e OIDs ficam nos wrappers.
3. **Segurança central:** AID/SSP, certificados, CRL e verificação são serviços partilhados.
4. **Transporte comum:** BTP/GeoNetworking/access e gateways IP/TLS/DTLS/HTTPS não são copiados por protocolo.
5. **Replay semântico:** cada protocolo define a chave e a janela, usando a infraestrutura comum.
6. **Entrega explícita:** LDM ou aplicação, com freshness e remoção.
7. **Observabilidade comum:** `PacketContext`, taxa de sucesso/falha e correlação TX/RX.

### 4.4 Estratégia de migração

A primeira migração será **CPM ou SPATEM**, escolhida no gate 12.0.4 após medir o acoplamento atual. O objetivo é provar o descriptor sem mudar comportamento externo.

Ordem segura:

1. Introduzir descriptor e registo de handlers.
2. Migrar um protocolo já estável.
3. Executar regressão completa.
4. Só então ligar SREM/SSEM/MAPEM.

CAM e DENM não devem ser migrados na primeira fatia por serem caminhos críticos e já consolidados.

## 5. Fundação transversal 12.0

### 12.0.1 Gate de baseline e preservação

- Registar HEAD, branch, status e diff.
- Inventariar todas as alterações PKI/CRL não commitadas.
- Não apagar, fazer stash ou sobrescrever trabalho do utilizador.
- A autorização dada nesta conversa permite análise e alterações locais necessárias nesta branch; para alterações locais pendentes não autoriza stage, commit, push ou mudança de branch. Os PRs #72–#74 já integrados são histórico publicado e não autorizam novas publicações automáticas. Preservar todas as alterações preexistentes.

### 12.0.2 Compatibilidade Vanetza 26.02 ↔ 26.09

- Construir 26.09 num prefixo isolado.
- Comparar headers, símbolos, CMake e opções de segurança.
- Compilar e executar regressões CAM/DENM/SPATEM/CPM/VAM contra ambos os prefixos.
- Decidir entre upgrade, backport seletivo ou manutenção do 26.02.
- Não misturar headers de uma versão com bibliotecas de outra.
- Resultado observado em 2026-12-27: manter 26.02. O upstream 26.09 build/ctest/install passou (117/117); o alvo ns-3 falha porque `DefaultSignHeaderPolicy` declara `vanetza::security::CertificateProvider`, incompatível com o provider V3 usado pelo projeto (`vanetza::security::v3::CertificateProvider`). O build isolado também encontrou `-Werror=free-nonheap-object` em `ns3_access_adapter.cc` com GCC 15. A regressão completa cruzada por cinco protocolos continua por executar.

### 12.0.3 Registry de dispatch e transporte

- Generalizar o registo de handlers por porta.
- Migrar CPM ou SPATEM como prova.
- Preservar `PacketContext` e a taxonomia TX/RX.
- Adicionar `PayloadType` e aliases de analyzer por protocolo.

### 12.0.4 Segurança fail-closed

- Registar AID, SSP, certificado, CRL e política por perfil.
- Rejeitar AID desconhecido ou não configurado.
- Validar criptograficamente a cadeia de certificados; não aceitar o comportamento fail-open do validador upstream quando trust/issuer não estão injetados.
- Testar certificado forjado, expirado, revogado, fora da região, sem permissão e com SSP incompatível.
- Não usar `DummySignService` ou `DummyVerifyService` em caminho de produção.

### 12.0.5 LDM, freshness e consumers

- Definir contrato neutro de add/update/expire.
- Separar identidade de estação, GN_ADDR, MAC, packetId e IDs de domínio.
- Definir TTL e ordenação por protocolo.
- Não manter objetos stale indefinidamente.

### 12.0.6 Analyzer e harness

- Generalizar métricas TX/RX sem perder relatórios CPM/SPATEM.
- Criar fixtures UPER válidas, truncadas, adulteradas e fora de domínio.
- Usar `scratch/test/Green/<PROTO>/` e `scratch/test/Red/<PROTO>/`.
- Exigir evidência runtime, não apenas testes estruturais.

### 12.0.7 SAEM e MRM transversais

- **SAEM:** inventário de serviços, descoberta e permissões; TS 104 091 V2.2.1.
- **MRM:** relato de mau comportamento; TS 103 759 V2.2.1; HTTP POST/TLS 1.2 ou 1.3, conteúdo assinado e encriptado. A porta 2023 é registo BTP, não o transporte normativo dessa edição.

## 6. Planos individuais aprovados

| Etapa | Protocolo | Prioridade | Dependência principal | Gate normativo |
|---|---|---:|---|---|
| 12.1 | SREM | P0 | 12.0; TS 103 301 V2.3.1 | AID 140, porta 2007, messageId 9, protocolVersion 2 |
| 12.2 | SSEM | P0 | 12.0; contrato SREM; TS 103 301 V2.3.1 | AID 637, porta 2008, messageId 10, protocolVersion 2 |
| 12.3 | MAPEM | P0 | 12.0; TS 103 301 V2.3.1 | AID 138, porta 2003, messageId 5, protocolVersion 2 |
| 12.4 | IVIM | P1 | 12.0; TS 103 301 V2.3.1 | AID 139, porta 2006, messageId 6, protocolVersion 2 |
| 12.5 | RTCMEM | P1 | 12.0; TS 103 301 V2.3.1 | AID 540802, porta 2013, messageId 13, protocolVersion 1 |
| 12.6 | POIM | P1 | 12.0; migração TS 104 258 V2.1.1 | AID 1619; porta genérica UNKNOWN; 2025 é POIM-PA |
| 12.7 | IMZM | P2 | 12.0; TS 103 724 V2.1.1 | AID 640, porta 2019; protocolVersion UNKNOWN |
| 12.8 | MIM | P2 | 12.0; TS 103 882 V2.1.1; família AVM | AID 71; BTP 2026 apenas no perfil BTP; protocolVersion UNKNOWN |
| 12.9 | MVM | P2 | 12.0; TS 103 882 V2.1.1; família AVM | AID 71; BTP 2026 apenas no perfil BTP; protocolVersion UNKNOWN |
| 12.10 | PIM | P2 | 12.0; TS 104 072 V2.1.1 | AID 1621, porta 2020; protocolVersion UNKNOWN |

`UNKNOWN` não é permissão para adivinhar. O primeiro gate do plano deve fechar o valor com norma publicada e ASN.1/CDD compatível.

### 6.1 Dependências e paralelismo

```text
12.0 Fundação
  |-- 12.1 SREM <----> 12.2 SSEM
  |-- 12.3 MAPEM ----> consistência topology/SPATEM/TLC
  |-- 12.4 IVIM
  |-- 12.5 RTCMEM
  |-- 12.6 POIM ----> fonte comum de POIs/estacionamento
  |-- 12.7 IMZM
  |-- 12.8 MIM <----> 12.9 MVM
  `-- 12.10 PIM
```

O grafo canónico está em `roadmap-dependencies.dot`; a renderização derivada está em `roadmap-dependencies.svg`.

### 6.2 Trabalho que não deve ser duplicado

- **VAM:** a Etapa 11 já existe. Os novos planos devem consumir os contratos VAM quando estabilizados, mas não criar outro plano VAM.
- **SPATEM:** já fechado no seu âmbito. SREM/SSEM/MAPEM devem preservar a regressão SPATEM e a coerência de intersection/revision/signal group.
- **CPM:** já fechado com limites. É referência de RX/segurança R2, não template para copiar handlers.
- **PKI/CRL:** o trabalho atual da branch deve ser fechado ou explicitamente preservado antes de novos perfis de certificados.

## 7. Exclusões e watchlist

| Candidato | Decisão | Justificativa |
|---|---|---|
| DSM | Excluído | messageId 17 reservado; sem TS publicada confirmada |
| MCM | Watchlist | TS 103 561 ainda stable draft 0.0.10; TR 103 578 é pré-normalização |
| MCDM | Excluído salvo requisito | Multimédia fora do objetivo central V2X |
| EV-RSR | Excluído salvo requisito | Carregamento elétrico não é necessidade demonstrada |
| TOM | Não separado | Topologia necessária cabe no MAPEM |
| MCD | Coberto por MCDM | Não criar plano duplicado |
| VRU | Coberto por VAM | Etapa 11 existente |
| CRLM/P2P_CRL | Fundação | Trabalho PKI/CRL já em curso |
| DCC/PoTi/LDM | Fundação | Serviços transversais partilhados |

## 8. Contrato de validação por protocolo

Cada plano individual deve conter, no mínimo:

1. Objetivo e caso de uso inicial.
2. Norma publicada, edição, ASN.1/CDD e matriz de decisões.
3. Gate de entrada e baseline reproduzível.
4. Modelo neutro e separação de identidades.
5. Fonte de dados SUMO ou sintética.
6. Lifecycle, geração, timers e política de repetição.
7. Codec UPER, golden vectors e casos negativos.
8. BTP/GeoNetworking, porta, AID, perfil e limitações.
9. Segurança TX/RX, certificados, SSP e CRL.
10. Replay, freshness, ordenação e plausibilidade.
11. TX/RX runtime e entrega.
12. PacketContext, logging e analyzer.
13. E2E sintético e integração SUMO quando aplicável.
14. Robustez, cardinalidade, tamanho e fragmentação.
15. Regressão CAM/DENM/SPATEM/CPM e, quando relevante, VAM.
16. Matriz de aceitação, evidência, riscos, DONE e referências.

Nenhum gate pode passar apenas por:

```text
classe existe
wrapper compila
codec round-trip passa
build limpo passa
log contém evento
```

A aceitação funcional exige comportamento observável e coerente com a semântica normativa.

## 9. Taxonomia de evidência

| Tipo | O que prova | Exemplos |
|---|---|---|
| Source | O código corresponde ao requisito | path:line, testes unitários, fixtures |
| Build | Compila e liga com a versão correta | clean build, linker, símbolos |
| Runtime | O comportamento ocorre no simulador | logs TX/RX, contadores, E2E |
| Security | Assinatura, cadeia, permissão e replay | vetores positivos/negativos |
| Regression | Os protocolos anteriores continuam corretos | matriz CAM/DENM/SPATEM/CPM |

Cada `PASS` deve registar comando, código de saída, artefacto e critério verificado.

## 10. Riscos principais

| Risco | Impacto | Mitigação |
|---|---|---|
| Misturar Vanetza 26.02 e 26.09 | ABI, codec e segurança incompatíveis | Prefixo isolado e regressão dupla |
| Copiar handlers por protocolo | Deriva e regressões | Registry partilhado e migração incremental |
| AID/SSP incorreto | Mensagem inválida ou rejeitada | Matriz normativa e fail-closed |
| Cadeia v3 sem validação criptográfica | Confiança indevida | Gate de certificados forjados/trust/issuer |
| Codec tratado como serviço | Funcionalidade apenas declarada | Exigir lifecycle e E2E |
| Fonte SUMO omnisciente | Semântica irrealista | Perfil de estação e fonte limitada |
| Stale/replay | Informação perigosa na LDM | Políticas por protocolo e testes negativos |
| Worktree PKI/CRL | Perda de trabalho ou baseline falso | Preservação explícita e gate de autorização |
| Norma/draft confundidos | Implementação prematura | Publicado-only e watchlist |

## 11. Matriz de aceitação da especificação

| ID | Critério | Estado |
|---|---|---|
| R2-01 | Baseline e worktree registados sem alterar PKI/CRL | PASS |
| R2-02 | Upstream e instalação local identificados por versão/commit | PASS |
| R2-03 | Arquitetura partilhada aprovada | PASS |
| R2-04 | Dez planos individuais aprovados | PASS |
| R2-05 | Exclusões e watchlist fundamentadas | PASS |
| R2-06 | Contratos de segurança/transporte/LDM/analyzer definidos | PASS |
| R2-07 | Estratégia TDD e evidência definida | PASS |
| R2-08 | Grafo de dependências produzido | PASS |
| R2-09 | Revisão pelo utilizador da especificação | PASS |
| R2-10 | Escrita dos dez planos individuais | PASS |

## 12. Próximo passo

Após aprovação desta especificação, invocar o processo de escrita de planos e produzir:

- `ETAPA_12_0_FUNDACAO_COMPARTILHADA_PLANO.md`
- `SREM/ETAPA_12_1_SREM_PLANO.md`
- `SSEM/ETAPA_12_2_SSEM_PLANO.md`
- `MAPEM/ETAPA_12_3_MAPEM_PLANO.md`
- `IVIM/ETAPA_12_4_IVIM_PLANO.md`
- `RTCMEM/ETAPA_12_5_RTCMEM_PLANO.md`
- `POIM/ETAPA_12_6_POIM_PLANO.md`
- `IMZM/ETAPA_12_7_IMZM_PLANO.md`
- `MIM/ETAPA_12_8_MIM_PLANO.md`
- `MVM/ETAPA_12_9_MVM_PLANO.md`
- `PIM/ETAPA_12_10_PIM_PLANO.md`
- `ETAPA_12_INDICE.md`

Nenhum código de implementação deve começar antes da aprovação individual de cada plano e do fecho dos gates da fundação.

## 13. Referências normativas

- ETSI TS 103 301 V2.3.1 (2026-04): https://etsi.org/deliver/etsi_ts/103300_103399/103301/02.03.01_60/ts_103301v020301p.pdf
- ETSI TS 104 258 V2.1.1 (2026-10), POIM Format: https://etsi.org/deliver/etsi_ts/104200_104299/104258/02.01.01_60/ts_104258v020101p.pdf
- ETSI TS 103 916 V2.2.1 (2026-10), Parking Availability Service: https://etsi.org/deliver/etsi_TS/103900_103999/103916/02.02.01_60/ts_103916v020201p.pdf
- ETSI TS 104 091 V2.2.1 (2026-10), Services Announcement: https://etsi.org/deliver/etsi_ts/104000_104099/104091/02.02.01_60/ts_104091v020201p.pdf
- ETSI TS 103 724 V2.1.1 (2021-08), IMZM: https://etsi.org/deliver/etsi_TS/103700_103799/103724/02.01.01_60/ts_103724v020101p.pdf
- ETSI TS 103 882 V2.1.1 (2024-05), MIM/MVM: https://etsi.org/deliver/etsi_ts/103800_103899/103882/02.01.01_60/ts_103882v020101p.pdf
- ETSI TS 104 072 V2.1.1 (2025-07), Parking Information Service: https://etsi.org/deliver/etsi_ts/104000_104099/104072/02.01.01_60/ts_104072v020101p.pdf
- ETSI TS 103 759 V2.2.1 (2026-01), Misbehaviour Reporting: https://etsi.org/deliver/etsi_ts/103700_103799/103759/02.02.01_60/ts_103759v020201p.pdf
- ETSI TS 103 300-3 V2.3.1 (2025-12), VRU Awareness: https://etsi.org/deliver/etsi_TS/103300_103399/10330003/02.03.01_60/ts_10330003v020301p.pdf
- ETSI TS 103 248 V2.5.1 (2026-01), BTP: https://etsi.org/deliver/etsi_TS/103200_103299/103248/02.05.01_60/ts_103248v020501p.pdf
- ETSI TS 102 965 V2.4.1, ITS-AID: https://etsi.org/deliver/etsi_ts/102900_102999/102965/02.04.01_60/ts_102965v020401p.pdf
- ETSI TR 103 578 V2.1.1 (2024-04), pré-normalização MCM: https://etsi.org/deliver/etsi_tr/103500_103599/103578/02.01.01_60/tr_103578v020101p.pdf

## 14. Referências de implementação

- Repositório upstream: https://github.com/riebl/vanetza
- Commit auditado: `12eb84d6fac022d1b5d942bad08707a0c9a1291a`
- Checkout local do upstream: `/home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream`
- Plano CPM: `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md`
- Plano VAM: `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md`
- Plano SPATEM: `scratch/docs/SPATEM/ETAPA_9_SPATEM_PLANO.txt`
