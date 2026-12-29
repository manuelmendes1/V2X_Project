---
title: "Etapa 12.1 — SREM — Plano de Implementação e Validação"
status: "PROPOSED"
type: "FUNCTIONAL DEVELOPMENT AND VALIDATION PLAN"
date: 2026-12-29
project: "ns-3.47 + Vanetza + SUMO V2X Integration"
stage: "ETAPA 12.1"
scope: "SREM — Signal Request Extended Message / Traffic Light Control Request Service"
normative_reference: "ETSI TS 103 301 V2.3.1 (2026-04)"
message_profile: "messageId=9; protocolVersion=2; ITS-AID=140; BTP destination port=2007"
baseline_commit: "a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b"
baseline_branch: "feat/srem-normative-gate-12-1-1-20261228"
baseline_worktree: "DIRTY — alterações SREM/SSEM e trabalho pré-existente não relacionado; preservar todos os caminhos existentes"
upstream_vanetza_commit: "12eb84d6fac022d1b5d942bad08707a0c9a1291a"
upstream_vanetza_version: "26.09"
installed_vanetza_version: "26.02"
previous_stage: "ETAPA 12 — Roadmap V2X Release 2"
next_stage: "ETAPA 12.2 — SSEM, após fecho do contrato de correlação"
related_plan:
  - "[[ETAPA_12_ROADMAP_V2X_RELEASE2]]"
  - "[[ETAPA_10_CPM_PLANO]]"
  - "[[ETAPA_11_VAM_PLANO]]"
  - "[[ETAPA_9_SPATEM_PLANO]]"
related_state:
  - "[[CURRENT_STATE]]"
  - "[[DOCUMENT_STATUS]]"
---

# Etapa 12.1 — SREM — Plano de Implementação e Validação

> **Estado atual:** a implementação das tarefas técnicas descritas abaixo já existe nesta worktree. Este plano serve também como ledger de evidência; o gate normativo `G-12.1-NORM`/`G-12.1-VANETZA` (tarefa 12.1.1) foi encerrado com desvio documentado em 2026-12-29, mantendo a baseline executável V2.1.1/Vanetza 26.02 e sem alegação de conformidade V2.3.1. A validação PKI de resposta em produção continua aberta e impede qualquer alegação de conformidade/global closeout, não apagando o estado de implementação já observado.

**Goal:** Implementar e validar um serviço SREM funcional que gere pedidos de prioridade e preempção, atualizações e cancelamentos, os codifique em UPER, assine com ITS-AID 140/SSP correto, transporte por BTP 2007/GeoNetworking, valide no recetor e produza evidência runtime correlacionável com SSEM e SPATEM.

**Architecture:** O SREM usa o núcleo comum de `PacketContext`, BTP, GeoNetworking, segurança, logging e analyzer. Um modelo neutro separa aplicação/SUMO das estruturas ASN.1; um gestor de pedidos possui IDs, sequência, timers e cancelamento; o codec e a validação SSP ficam em adaptadores Vanetza específicos. O primeiro percurso é Vehicle ITS-S → RSU/controlador sintético através do canal ns-3, sem controlo real de semáforos.

**Tech Stack:** ns-3.47, C++17, Vanetza 26.02 instalado e upstream 26.09 auditado, ASN.1 C/UPER, ETSI ITS Security V3, BTP-B, GeoNetworking SHB, Python 3/unittest, SUMO/TraCI, `v2x_analyzer`.

**Spec:** `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md`; ETSI TS 103 301 V2.3.1, cláusulas 8.1–8.4.3.2 e Anexo A; perfis CPM/VAM existentes como referência de método, não de semântica SREM.

## Global Constraints

- A referência normativa é exclusivamente **ETSI TS 103 301 V2.3.1 (2026-04)**; `messageId=9`, `protocolVersion=2`, ITS-AID `140` e porta BTP `2007`.
- O ASN.1 upstream inspecionado é **TS 103 301 V2.1.1**; o hash local é `652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf`, diferente do hash V2.3.1 publicado `8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596`. A compatibilidade só pode ser decidida no gate 12.1.1.
- Não misturar headers, bibliotecas, CDD ou tipos gerados de Vanetza 26.02 e 26.09; qualquer upgrade/backport usa prefixo isolado e regressão dupla.
- O snapshot inicial de 2026-11-29 está preservado na secção 3.1 como histórico. O baseline operacional em 2026-12-29 é `origin/main` `a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b` (merge do PR #76), branch `feat/srem-normative-gate-12-1-1-20261228`, worktree dirty com alterações SREM/SSEM e trabalho pré-existente não relacionado. Preservar todas as alterações existentes; não fazer stash, reset ou clean. A única alteração de `.gitignore` autorizada neste gate é a allowlist de `scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md` e `scratch/docs/SREM/normative/**`.
- A implementação SREM já existe nesta worktree. Este gate 12.1.1 versiona apenas os artefactos normativos SREM, decisão, perfil, teste e evidência; alterações não relacionadas pré-existentes (incluindo `scratch/CMakeLists.txt`, analyzer e integrações de outros protocolos) são preservadas e não entram no commit. A publicação usa PR novo sobre `origin/main` `a53fa4e`, preservando os PRs já integrados.
- O modelo de domínio, fonte SUMO e analyzer não podem depender de structs ASN.1, tipos Vanetza ou IDs TraCI usados como identidades ITS.
- Segurança é obrigatória desde o primeiro TX/RX: envelope V3, certificado/cadeia/CRL, AID 140 e SSP semântico. Não existe fallback para envelope legado, `DummySignService` ou `DummyVerifyService`.
- O pipeline de produção mantém um único executável `v2x_sumo`; testes e probes usam os mecanismos existentes em `scratch/test/Green/` e `scratch/test/Red/`, sem novos targets de diagnóstico no build de produção.
- Toda tarefa termina com teste RED observado, implementação mínima, teste GREEN, evidência e regressão focada. `PASS` exige comportamento observável, não apenas compilação ou round-trip.
- Evidência é separada em **source**, **build**, **runtime**, **security** e **regression**, com comando, código de saída, artefacto e critério verificado.
- Nenhum valor normativo desconhecido é adivinhado. As decisões em aberto são gates explícitos e bloqueiam a fase que delas depende.

---

## 1. Objetivo e caso de uso inicial

A Etapa 12.1 introduz o **TLC Request Service** através de SREM. O serviço permite que uma ITS-S peça prioridade ou preempção para atravessar uma interseção ou sequência de interseções, atualize o pedido e o cancele. A resposta de estado pertence a SSEM e é tratada como contrato de correlação, não como uma segunda implementação escondida neste plano.

O primeiro percurso funcional é:

```text
aplicação / fonte sintética / fonte SUMO controlada
    -> pedido neutro de prioridade ou preempção
    -> gestor de lifecycle, IDs, sequência e timers
    -> SREM neutro
    -> codec ASN.1 / UPER
    -> segurança V3: AID 140 + SSP SREM
    -> BTP-B porta 2007
    -> GeoNetworking SHB
    -> acesso/canal ns-3
    -> GeoNetworking/BTP RX
    -> verificação criptográfica
    -> decode UPER
    -> validação semântica e autorização SSP
    -> freshness/replay
    -> entrega ao consumidor de pedidos
    -> PacketContext/logs/analyzer
    -> correlação opcional com SSEM e SPATEM
```

### 1.1 Casos de uso

| ID | Cenário | Perfil inicial | Resultado observável |
|---|---|---|---|
| UC-SREM-01 | Autocarro pede prioridade numa interseção | `publicTransport`, `priorityRequest` | SREM assinado entregue ao consumidor RSU com intersection/request/lane/ETA/duration corretos |
| UC-SREM-02 | Ambulância pede preempção | `ambulance`, `priorityRequest` | O mesmo mecanismo, com papel e SSP distintos; não existe enum `preemption` em `PriorityRequestType` |
| UC-SREM-03 | Atualização do mesmo pedido | `priorityRequestUpdate`, mesmo `requestId` | `sequenceNumber` incrementado; SSEM correlaciona a nova versão |
| UC-SREM-04 | Cancelamento do pedido | `priorityCancellation`, mesmo `requestId` | Sequência incrementada, estado terminal, retries parados e pedido removido da entrega ativa |
| UC-SREM-05 | Rota com várias interseções | Uma mensagem, vários pacotes de pedido | Codec suporta 1–32 pedidos; E2E inicial usa um pedido |
| UC-SREM-06 | Fonte SUMO controlada | Intenção explícita + contexto TraCI | A cena SUMO altera o pedido de forma determinística, sem inferir prioridade do ID do veículo |

### 1.2 Fora do primeiro baseline

- controlo real de semáforos ou alteração do estado SPATEM;
- decisão automática de conceder prioridade;
- implementação completa do serviço SSEM, MAPEM ou TCC;
- comunicação indireta/celular e perfis geocast avançados;
- inferência de ETA, role ou necessidade de prioridade a partir de dados SUMO não validados;
- hardware ITS-G5/PC5, interoperabilidade OTA ou certificação ETSI;
- extensões regionais e todos os containers opcionais do requestor.

Uma limitação do MVP não pode ser apresentada como conformidade integral do TLC.

---

## 2. Referência normativa e matriz de decisões

### 2.1 Cláusulas usadas

| Cláusula | Conteúdo aplicado |
|---|---|
| TS 103 301 V2.3.1, 8.1 | Prioridade para transporte público, preempção para segurança pública, sequência de interseções e resposta SSEM |
| 8.3 | SREM/SSEM definidos no Anexo A; `protocolVersion=2` |
| 8.4.1 | Identificação única do pedido e `sequenceNumber` incrementado quando o pedido muda |
| 8.4.2 | Disparo pela aplicação, repetição dependente da implementação e terminação por pedido da aplicação ou expiração do conteúdo |
| 8.4.3.1 | SREM on-demand ou automático; uma ou mais transmissões; SSEM como resposta |
| 8.4.3.2, Tabela 18 | Perfil direto, porta 2007, broadcast/geocast, integridade, não repúdio e autenticação de origem |
| Tabelas 19–21 e Anexo B | Validade de autorização, SSP SREM de 7 octetos e codificação do provedor |
| Anexo A, Tabela A.4 | Hashes SHA-256 dos módulos SREM/SSEM da release V2.3.1 |

### 2.2 Matriz normativa

| Elemento | Valor adotado | Fonte | Estado |
|---|---|---|---|
| Mensagem | SREM | TS 103 301 V2.3.1, 8.3 | CONFIRMED |
| `messageId` | `9` | Roadmap Release 2, linha 235; header ASN.1 | CONFIRMED |
| `protocolVersion` | `2` | TS 103 301 V2.3.1, 8.3 | CONFIRMED |
| ITS-AID | `140` (`TLC_R`) | Roadmap Release 2, linha 235; `vanetza/common/its_aid.hpp:24` | CONFIRMED |
| BTP destination port | `2007` | TS 103 301 V2.3.1, Tabela 18; `vanetza/btp/ports.hpp:23` | CONFIRMED |
| BTP header | Type B | Perfil do adaptador comum do projeto | PROPOSED — confirmar no gate de transporte |
| GeoNetworking | SHB no baseline direto | `vanetza_btp_adapter.cc:482-490`; perfil broadcast do projeto | PROPOSED — gate 12.1.7 |
| Destino | Broadcast quando MDA está no alcance; geocast quando não está | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED; apenas SHB no MVP |
| Segurança | Integridade, não repúdio e autenticação de origem | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED |
| Confidencialidade | Não exigida no perfil direto | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED |
| SSP SREM | 7 octetos; versão 3 no octeto 0 | TS 103 301 V2.3.1, Tabela 20 | CONFIRMED |
| `requestType` | `priorityRequest=1`, `priorityRequestUpdate=2`, `priorityCancellation=3` | `PriorityRequestType.h:22-30` | CONFIRMED |
| Preempção | Papel de veículo de segurança + política da aplicação | TS 103 301 V2.3.1, 8.1 | CONFIRMED; não criar enum inexistente |
| `sequenceNumber` | `MsgCount` 0–127 | `vanetza/asn1/tests/srem_ssem.cpp:195` | CONFIRMED |
| `requestId` | 0–255 | `vanetza/asn1/tests/srem_ssem.cpp:192` | CONFIRMED |
| `intersectionId` | 0–65535 | `vanetza/asn1/tests/srem_ssem.cpp:193` | CONFIRMED |
| `region` | Opcional | `IntersectionReferenceID.h:23-30` | CONFIRMED |
| Lane de entrada/saída | 0–255 no perfil `lane` | `vanetza/asn1/tests/srem_ssem.cpp:194` | CONFIRMED |
| Lista de pedidos | Ausente permitida pelo ASN.1; presente com 1–32 elementos | `vanetza/asn1/tests/srem_ssem.cpp:223-255` | CONFIRMED; perfil de produção exige lista não vazia |
| Timestamp SREM | `minuteOfTheYear` opcional + `second` obrigatório | `SignalRequestMessage.h:31-37` | CONFIRMED; perfil de produção exige minuto para freshness |
| ETA | `minute` e `second` opcionais, tempo absoluto | `SignalRequestPackage.h:29-35` | CONFIRMED |
| Duração | `DSecond`, 0–65535 ms | `priority_functions.cpp:37-44`; `srem_ssem.cpp:197` | CONFIRMED |
| Repetição/expiração | Sem valor numérico fixo na cláusula 8.4.2 | TS 103 301 V2.3.1, 8.4.2 | GATE — política configurável e justificada |
| SSEM | `messageId=10`, `protocolVersion=2`, AID 637, porta 2008, SSP versão 1 | Roadmap Release 2, linha 236; TS 103 301 V2.3.1, Tabela 22 | CONFIRMED; implementação pertence a 12.2 |

### 2.3 SSP SREM

O octeto 0 contém a versão `3`. Os octetos 1–3 contêm permissões de conteúdo e o octeto 3 contém também a permissão `ocit`. Os octetos 4–6 identificam o provedor. Bits não usados são zero.

| Papel/container | Octeto | Bit | Máscara |
|---|---:|---:|---:|
| `SREM.srm.requests` | 1 | 0 | `0x80` |
| `publicTransport` | 1 | 1 | `0x40` |
| `specialTransport` | 1 | 2 | `0x20` |
| `dangerousGoods` | 1 | 3 | `0x10` |
| `roadWork` | 1 | 4 | `0x08` |
| `roadRescue` | 1 | 5 | `0x04` |
| `emergency` | 1 | 6 | `0x02` |
| `safetyCar` | 1 | 7 | `0x01` |
| `truck` | 2 | 0 | `0x80` |
| `motorcycle` | 2 | 1 | `0x40` |
| `police` | 2 | 2 | `0x20` |
| `fire` | 2 | 3 | `0x10` |
| `ambulance` | 2 | 4 | `0x08` |
| `dot` | 2 | 5 | `0x04` |
| `transit` | 2 | 6 | `0x02` |
| `slowMoving` | 2 | 7 | `0x01` |
| `cyclist` | 3 | 0 | `0x80` |
| `pedestrian` | 3 | 1 | `0x40` |
| `military` | 3 | 2 | `0x20` |
| `tram` | 3 | 3 | `0x10` |
| `requestor.ocit` | 3 | 4 | `0x08` |
| `serviceProviderId` | 4–6 | todos | Codificação do provedor segundo B.1 |

Vetores de teste candidatos, promovidos apenas depois do gate SSP:

```text
publicTransport + requests: 03 C0 00 00 00 00 00
ambulance + requests:       03 80 08 00 00 00 00
pedestrian + requests:      03 80 00 40 00 00 00
```

A autorização não termina na verificação da assinatura. O recetor tem de comparar o SSP do certificado com o conteúdo descodificado: bit de pedidos, papel do requestor, `ocit` e provedor. Um certificado com AID 140 mas sem a permissão de papel não pode autorizar a entrega.

### 2.4 Gates explícitos

| Gate | Questão a fechar | Evidência exigida | Bloqueia |
|---|---|---|---|
| G-12.1-NORM | O módulo V2.1.1 upstream é compatível com V2.3.1? | Diff campo a campo, imports CDD/DSRC, hash normativo e probe UPER | Codec e modelo dependentes de ASN.1 |
| G-12.1-VANETZA | Usar 26.09 isolado, backport seletivo ou perfil compatível em 26.02? | Build/link nos dois prefixos e regressão CAM/DENM/SPATEM/CPM/VAM | Sign/verify e codec finais |
| G-12.1-TIMERS | Valores de retry, TTL, response timeout, cancel hold, freshness e replay | Decisão fundamentada em 8.4.2, DCC/acesso e caso de uso; sem alegar valor normativo fixo | Lifecycle e E2E |
| G-12.1-SSP | Codificação do provedor e credenciais por papel | Tabela 21, B.1, manifesto PKI e vetores positivos/negativos | Segurança produção |
| G-12.1-GN | BTP-B/SHB, lifetime, traffic class e política de destino | Parâmetros efetivos do pedido TX e restrições do adapter | Transporte runtime |
| G-12.1-SUMO | Mapeamento TLS/link/lane e origem de role/ETA/duration | Mapa TraCI validado contra cenário controlado; campos ausentes não são inferidos | Integração SUMO |
| G-12.1-SSEM | Contrato de correlação e semântica de cancelamento | Chave `(intersection, requestor, requestId, requestSequence)` e fixtures SSEM | Correlação runtime; não bloqueia codec SREM isolado |
| G-12.1-SPATEM | Relação lane ↔ movement/signal group | MAPEM ou mapa explícito aprovado; `laneId` não é tratado como `signalGroup` | Consistência semântica |

---

## 3. Estado atual e evidência source

### 3.1 Baseline reproduzível

Comandos executados apenas para leitura durante a escrita deste plano:

```bash
git -C /home/mmendes/final/ns-3.47 rev-parse HEAD
git -C /home/mmendes/final/ns-3.47 status --short --branch
git -C /home/mmendes/final/ns-3.47 log -1 --oneline
git -C /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream rev-parse HEAD
```

Resultado observado:

```text
HEAD local:      1266d8a264b3beb58c1854a54deca6d51d05309d
branch local:    integration/v2x-f2c-pki-crl
worktree local:  cinco ficheiros modificados, incluindo PKI/CRL e harness CPM
upstream HEAD:   12eb84d6fac022d1b5d942bad08707a0c9a1291a
```

Este bloco preserva o snapshot histórico de 2026-11-29. O commit `8e061910929c8888a692d84101d426bafb8e9cc4` no roadmap é um snapshot anterior; o baseline operacional atual está no cabeçalho (`origin/main` `a53fa4e`, branch `feat/srem-normative-gate-12-1-1-20261228`).

Durante a escrita deste plano surgiram, por outro processo, dois ficheiros não rastreados em `scratch/test/Red/Security/`: `test_v3_identity_binding_e2e.cc` e `test_v3_identity_binding_e2e.py`. Esta tarefa não os criou nem alterou; o gate 12.1.0 deve inventariá-los e preservá-los como trabalho externo.

### 3.2 Capacidades confirmadas

| Área | Evidência atual | Conclusão |
|---|---|---|
| Codec SREM instalado | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/asn1/srem.hpp:13-18` | Wrapper UPER existe; não prova serviço |
| Codec SSEM instalado | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/asn1/ssem.hpp:13-18` | Disponível para fixtures de correlação |
| Porta/AID | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/btp/ports.hpp:23-24`; `vanetza/common/its_aid.hpp:24-25` | 2007/2008 e 140/637 já conhecidos pelo Vanetza |
| Builders upstream | `vanetza-upstream/vanetza/facilities/priority_functions.hpp:35-101` | Apenas construção de mensagem; sem header, transporte ou estado |
| Limitação dos builders | `vanetza-upstream/docs/recipes/srem-ssem.md:5-11` | Não são prioridade state machine nem prova de concessão |
| Testes upstream | `vanetza-upstream/vanetza/asn1/tests/srem_ssem.cpp:128-293` | Round-trip, limites, truncagem e cardinalidade são referência |
| Vida de pedido | `vanetza-upstream/vanetza/facilities/priority_functions.cpp:69-94` | `add_request` só acrescenta; não atualiza, cancela ou gere retries |
| Tipo de pedido | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/asn1/its/PriorityRequestType.h:22-30` | Inclui request, update e cancellation |
| Requestor | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/asn1/its/RequestorDescription.h:33-56` | ID, tipo, posição, nome, rota e estado de trânsito disponíveis |
| PayloadType | `scratch/vanetza_integration/context/packet/packet_types.h:11-42` | SREM ainda não existe |
| PacketContext | `scratch/vanetza_integration/context/packet/packet_context.h:45-169` | Contexto físico e metadados de segurança/BTP reutilizáveis |
| Dispatch BTP | `scratch/vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.cc:100-123,505-528` | Registry por porta reutilizável |
| Runtime RX | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:488-567,577-651` | Handlers CPM/SPATEM são padrão; não há 2007 |
| Signer veicular | `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc:159-200` | Apenas `DenmV3SignService`; AID 140 falha |
| Verificador | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h:8-30` | Inclui AID 140 (`SremVehicle`); signer/verifier dedicados ainda por ligar |
| Fail-closed | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc:157-193` | Padrão correto a preservar |
| Autorização de conteúdo SSP | `scratch/vanetza_integration/srem/security/srem_ssp_validator.cc` | Validação SSP implementada; integração com verificação V3 dedicada pendente |
| RX SPATEM | `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc:81-441` | Referência de validação, identidade, freshness e entrega |
| Replay SPATEM | `scratch/vanetza_integration/spatem/replay/spatem_replay_protection.cc:39-249` | Referência; política SREM precisa de sequência e requestId |
| Modelo SPATEM | `scratch/vanetza_integration/spatem/types/spatem_input.h:45-65` | Contém region/intersection/revision/movements para consistência |
| Fonte TLS SUMO | `scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_publisher.py:59-98` | Publica estado `SUMO_TLS`; não publica intenção SREM |
| CMake | `scratch/CMakeLists.txt:286-313,343-362,437-480` | Objetos por protocolo e único executável de produção |
| Analyzer | `scratch/v2x_analyzer/metrics/srem.py`, `report.py` | Métricas SREM integradas no relatório e JSON (19 testes do analyzer) |

### 3.3 Estado actual das lacunas (actualizado 2026-12-13)

1. modelo neutro: implementado em `scratch/vanetza_integration/srem/types/`;
2. gestão de `requestId`/sequência: implementada em `srem/lifecycle/srem_request_manager.cc`;
3. codec de aplicação: `wrappers/vanetza/srem/vanetza_srem_codec.cc` usa agora `vanetza::asn1::Srem` (módulo ASN.1 instalado), com validação antes de codificar e depois de descodificar; round-trip semântico e rejeição de truncamento em `test_srem_uper_codec.py`;
4. `PayloadType::SREM`, handler 2007 e perfil de transporte: implementados;
5. assinatura e verificação V3: `DenmV3SignService` autoriza AID 140 por ticket (`m_sremAuthorized`) e `DenmV3VerifyService` tem perfil `Srem` que só aceita AID 140, ligado por `V2xV3VerifyService`;
6. validação SSP: implementada em `srem/security/srem_ssp_validator.cc`;
7. replay/freshness: implementado em `srem/replay/srem_replay_protection.cc`;
8. fonte sintética: implementada em `srem/source/srem_synthetic_source.cc`;
9. métricas do analyzer: integradas em `metrics/srem.py` e `report.py`;
10. E2E completo e conformidade UPER/V3: **em aberto**; a SREM não tem ainda par SSEM em runtime.

O plano mantém-se PROPOSED quanto ao gate de PKI de resposta em produção;
o gate normativo foi encerrado com desvio documentado em 2026-12-29. A lista
anterior descrevia o estado de 2026-11 e não reflecte o código atual.

### 3.4 Actualização 2026-12-16 — produtor/responder SSEM

Desde a actualização acima, o par SREM↔SSEM avançou na branch atual:

11. produtor SSEM implementado em `ssem/correlation/srem_ssem_status_builder.cc`
    (chave de correlação preservada, estados `Granted`/`Processing`/`Rejected`,
    construção transacional), `ssem/transport/ssem_transport_gateway.h`
    (BTP 2008 / AID 637) e `ssem/service/ssem_service.cc` (encode → metadata →
    submissão com `TxCompletion`); `PayloadType::SSEM` classificado;
12. respondedor ligado ao limite RX SREM em `VanetzaRuntime`, com consumidor
    local (não estático) para correção em cenários multi-nó;
13. configuração opt-in `--enableSremSsemResponder` via
    `SimulationContext::sremSsemResponderEnabled`, desligada por omissão.

Evidência local: contratos RED e testes GREEN do construtor de estado,
build de produção PASS e 25 ficheiros de teste SREM/SSEM PASS.

### 3.5 Actualização 2026-12-16 — E2E sintético fechado

A tarefa 12.1.14 passou a ter prova observável em
`scratch/test/Red/SREM/test_srem_ssem_e2e_runtime.{cc,py}`. O harness
constrói duas estações ns-3 802.11p com PKIs distintas (`vehicle-srem` e
`vehicle-ssem`) e demonstra, num único percurso:

```text
SREM UPER -> V3 AID 140 -> BTP 2007/SHB -> ns-3
  -> verificação criptográfica (`report=SUCCESS`)
  -> decode UPER -> SremSsemStatusBuilder -> SSEM UPER
  -> V3 AID 637 -> BTP 2008/SHB -> ns-3
  -> verificação criptográfica (`report=SUCCESS`)
  -> decode UPER -> SremRequestManager::OnStatus -> granted
```

Marcadores observados: `SREM_SIGNED_AID_140`, `SREM_VERIFIED_AID_140`,
`SREM_DECODED_OVER_CHANNEL`, `SSEM_BUILT_CORRELATED`, `SSEM_SIGNED_AID_637`,
`SSEM_VERIFIED_AID_637`, `SSEM_DECODED_OVER_CHANNEL`,
`SSEM_CORRELATED_TO_SREM` e `SREM_SSEM_E2E=PASS`.

**Ainda em aberto:** conversão desta prova em cenário de produção com
PKI configurada para o respondedor (a flag `--enableSremSsemResponder` já
existe), além da tarefa 12.1.16 (robustez/closeout).

### 3.6 Actualização 2026-12-17 — Fonte SUMO controlada

A tarefa 12.1.15 ficou coberta por contrato RED/GREEN em
`scratch/test/Red/SREM/test_srem_sumo_source.{cc,py}`. A fonte SUMO é
composta por:

- `sumo_srem_request_mapper.py`: valida intenção explícita contra o perfil
  (`tls_id`, `link_index`, `inbound_lane`/`outbound_lane`, `role`,
  `request_type`, ETA e duração) e valida a tabela de links controlados do
  TraCI; rejeita TLS desconhecido, link sem mapa, role inválido e relógio
  inconsistente sem emitir datagrama.
- `sumo_srem_request_publisher.py`: publica `SUMO_SREM_REQUEST` via UDP
  usando o relógio de simulação do TraCI; nenhum identificador TraCI de
  veículo entra no registo.
- `sumo_srem_request_parser.{h,cc}`: parser neutro do registo, sem
  dependências ASN.1/Vanetza/SUMO.
- `sumo_srem_request_source.{h,cc}`: converte datagramas validados em
  `SremRequestCommand`, preservando `stationId` atribuído pela autoridade
  ITS (`4711` nos testes), recusando inputs não mapeados, timestamps não
  monotónicos e `requestType` inválido, e convertendo o timestamp em
  `SremUtcTime` (minuto do ano + `dSecond` em milissegundos).
- `srem_sumo_profile.json` e `scratch/test/fixtures/SREM/sumo_srem_scenario.json`:
  perfil TLS/link/lane e cenário determinístico (`bus_1`, `tls_1`, link 2,
  lanes 2/10, interseção 42, role 10, ETA e duração explícitos).

Marcadores observados: `SREM_SUMO_SOURCE_CASES=8`,
`SREM_SUMO_SOURCE_PASSED=8`, `SREM_SUMO_SOURCE_FAILED=0`,
`SREM_SUMO_SOURCE_TESTS=PASS` e `SREM_SUMO_SOURCE=PASS`; regressão focada
SREM/SSEM e analyzer 27/27 PASS.

### 3.7 Actualização 2026-12-17 — Robustez, regressão e closeout

A tarefa 12.1.16 foi executada após o build de produção limpo:

- matriz negativa em `scratch/test/Red/SREM/test_srem_robustness_matrix.py`:
  14 categorias (`header`, `cardinality`, `ids`, `lanes`, `time`,
  `duration`, `ssp`, `certificate`, `signature`, `crl`, `replay`, `stale`,
  `cancel`, `concurrency`) e casos diretos C++ para validação do modelo,
  SSP, replay atómico, correlação de lanes/duração e cancelamento;
  marcadores `SREM_ROBUSTNESS_CATEGORIES=14`,
  `SREM_ROBUSTNESS_MATRIX=PASS` e `SREM_ROBUSTNESS_DIRECT=PASS`;
- build de produção limpo
  (`cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2`):
  PASS, 1167/1167 passos, 1126 s, após rebuild de `v2x_test_pki_issuer`;
- suite completa (`python3 scratch/test/run_tests.py --suite all`): PASS,
  634 executados, 0 falhas, 0 erros, 1034 s;
- analyzer com pytest (`PYTHONPATH=scratch`, venv `v2x-analyzer-venv`):
  27 passed;
- foco runtime: `SREM_SUMO_SOURCE=PASS` (8/8 casos) e
  `SREM_SSEM_E2E=PASS` com verificação criptográfica AID 140/AID 637 e
  correlação `SSEM_CORRELATED_TO_SREM`;
- `git diff --check` limpo; alterações SUMO não relacionadas preservadas
  sem staging.

Evidência persistida em `scratch/test/Green/SREM/evidence/`:
`build.log` (log completo do build limpo), `regression.log` (comandos,
códigos de saída, durações e marcadores) e `SHA256SUMS.txt` (60 ficheiros no snapshot original; 110 ficheiros
verificados com `sha256sum -c` no gate normativo de 2026-12-29).

**Estado do plano:** o closeout técnico e de regressão da 12.1.16 está
PASS. Em 2026-12-29 o gate normativo `G-12.1-NORM`/`SREM-02` foi encerrado
com desvio documentado (baseline executável V2.1.1/Vanetza 26.02, bindings
V2.3.1 apenas em prova isolada, sem alegação de conformidade V2.3.1); o
wiring de PKI de resposta em cenário de produção continua fora do âmbito
desta validação sintética.

#### Revalidação pontual 2026-12-26

No checkout `edf1f87`, passaram os seis testes adicionados na verificação do
mapa de ficheiros (§5.5.1): PacketContext/analyzer, UPER truncado/malformado,
header errado, dispatch BTP, fail-closed e perfil PKI. A matriz
`SHA256SUMS.txt` foi reconciliada com as versões atuais dos ficheiros de
código e evidência e `sha256sum -c` terminou sem divergências.

Em 2026-12-27, sobre a árvore equivalente a `origin/main` (`b6a78d4`, após o
merge dos PRs #72–#74), os seis testes e os focos runtime/security SREM foram
repetidos com sucesso; o build incremental de `ns3.47-v2x_sumo-default` estava
atualizado e `sha256sum -c` voltou a passar na matriz de evidência.

Esta revalidação é pontual: não repetiu o build limpo nem a suite completa
634/634 registada em 2026-12-17. Na altura, os gates `G-12.1-NORM` e PKI de
resposta em produção continuavam abertos; o gate normativo foi encerrado com
desvio documentado em 2026-12-29, mantendo-se aberta a validação PKI de
resposta em produção.

---

## 4. Arquitetura SREM

### 4.1 Fronteiras

```text
SremSyntheticRequestSource / SremSumoRequestSource
                    |
                    v
       SremRequestManager (lifecycle)
                    |
                    v
             SremMessage
                    |
                    v
       VanetzaSremCodec (UPER)
                    |
                    v
     V2xV3SignDispatcher (AID 140/SSP)
                    |
                    v
       SremTransportGateway (2007/SHB)
                    |
                    v
     BTP / GeoNetworking / ns-3 access
                    |
                    v
     handler BTP 2007 / SremRxPipeline
                    |
          verify -> decode -> SSP
                    |
          semantic -> freshness/replay
                    |
                    v
       ISremRequestConsumer / analyzer
```

O consumidor não recebe structs ASN.1. O codec não conhece timers. O gestor de lifecycle não conhece BTP. A segurança não decide se um pedido é útil; apenas autentica e autoriza. O analyzer não cria identidades.

### 4.2 Responsabilidades

| Componente | Responsabilidade | Não faz |
|---|---|---|
| `SremRequestManager` | IDs, sequência, estados, update, cancel, retry e expiração | Serializar ou assinar |
| `SremMessage` | Representação neutra do PDU e do pedido | Conter `packetId`, certificado ou estado de rede |
| `VanetzaSremCodec` | Converter modelo ↔ ASN.1 e UPER | Criar politica de prioridade |
| `SremSspValidator` | Comparar SSP autenticado com conteúdo | Substituir verificação criptográfica |
| `SremTransportGateway` | Compor `BtpTxRequest` 2007/AID140/SHB | Conhecer campos SREM |
| `SremRxPipeline` | Orquestrar validação e entrega | Aceitar mensagem não verificada |
| `SremReplayProtection` | Duplicado, ordem, conflito e wrap de sequência | Usar `packetId` como chave semântica |
| `ISremRequestConsumer` | Receber pedidos válidos | Controlar semáforo real |
| `SremStatusView` | View neutra de SSEM para correlação | Implementar o serviço SSEM |
| `SremSpatemConsistency` | Diagnosticar coerência de interseção/tempo/map | Tratar lane como signal group |

### 4.3 Separação de identidades

| Identificador | Autoridade | Uso proibido |
|---|---|---|
| `stationId` | Autoridade de identidade ITS | Copiar de TraCI, MAC ou GN_ADDR |
| GN_ADDR | Rede GeoNetworking | Usar como requestor station ID |
| MAC | Camada de acesso | Usar como identidade semântica |
| `packetId` | `PacketContext` | Usar como `requestId` ou chave de replay |
| `requestId` | `SremRequestManager` por requestor | Reutilizar enquanto o pedido estiver ativo |
| `intersectionId`/`region` | Mapa de interseções | Confundir com `tlsId` sem mapa explícito |
| `laneId` | Mapa lane ↔ acesso | Confundir com `linkIndex` ou `signalGroup` |
| `sequenceNumber` | Gestor SREM | Incrementar em retry sem mudança de conteúdo |
| TraCI vehicle/TLS/link | Fonte SUMO | Entrar diretamente no PDU |

### 4.4 Modelo neutro proposto

```cpp
namespace ns3 {

enum class SremRequestType : std::uint8_t {
    PriorityRequest = 1,
    PriorityRequestUpdate = 2,
    PriorityCancellation = 3
};

struct SremUtcTime {
    std::uint32_t minuteOfYear{0};
    std::uint16_t dSecond{0};
};

struct SremIntersectionReference {
    std::optional<std::uint16_t> region;
    std::uint16_t id{0};
};

struct SremLaneAccess {
    std::uint8_t lane{0};
};

struct SremRequestPackage {
    SremIntersectionReference intersection;
    std::uint8_t requestId{0};
    SremRequestType requestType{SremRequestType::PriorityRequest};
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::optional<SremUtcTime> estimatedArrival;
    std::optional<std::uint16_t> durationMs;
};

struct SremServiceProvider {
    std::string countryCode;
    std::uint16_t identifier{0};
};

struct SremRequestor {
    std::uint32_t stationId{0};
    std::uint16_t role{0};
    std::optional<std::uint16_t> vehicleType;
    std::optional<SremServiceProvider> serviceProvider;
    std::optional<std::string> name;
    std::optional<std::string> routeName;
};

struct SremMessage {
    SremUtcTime timestamp;
    std::optional<std::uint8_t> sequenceNumber;
    SremRequestor requestor;
    std::optional<std::vector<SremRequestPackage>> requests;
};

struct SremReceiveMetadata {
    std::uint64_t receivedAtSimUs{0};
    std::uint32_t senderStationId{0};
    std::uint32_t senderNodeId{0};
};

struct SremTimingPolicy {
    std::chrono::milliseconds retryInterval{0};
    std::uint32_t maxRetries{0};
    std::chrono::milliseconds contentTtl{0};
    std::chrono::milliseconds responseTimeout{0};
    std::chrono::milliseconds cancelHold{0};
    std::uint32_t maximumAgeMs{0};
    std::uint32_t maximumFutureSkewMs{0};
    std::uint32_t replayWindowMs{0};
};

class ISremRequestConsumer {
public:
    virtual ~ISremRequestConsumer() = default;
    virtual bool OnSrem(const SremMessage& message,
                        const SremReceiveMetadata& metadata) = 0;
};

} // namespace ns3
```

O perfil de produção exige `sequenceNumber`, timestamp completo, requestor com papel e pelo menos um pedido. O codec preserva a diferença ASN.1 entre campo ausente e zero presente; o validador de produção é mais estrito sem alterar a semântica do schema.

### 4.5 Lifecycle

```text
IDLE
  -> ACTIVE_PENDING       # priorityRequest
  -> ACTIVE_ACCEPTED      # SSEM processing/granted
  -> ACTIVE_PENDING       # priorityRequestUpdate
  -> TERMINAL_REJECTED    # SSEM rejected/maxPresence/reserviceLocked
  -> TERMINAL_CANCELLED   # priorityCancellation
  -> TERMINAL_EXPIRED     # TTL/content expiry
```

| Evento | requestId | sequenceNumber | Retry | Entrega ativa |
|---|---|---|---|---|
| Novo pedido | Novo ID livre | Incrementa se já existe mensagem ativa | Sim até limite/TTL | Sim |
| Retry sem mudança | Mesmo | Mesmo | Respeita intervalo e DCC | Sim |
| Update | Mesmo | Incrementa | Reinicia espera de resposta | Substitui versão anterior |
| Cancellation | Mesmo | Incrementa | Limitado pelo `cancelHold`/limite | Remove da entrega ativa |
| SSEM processing/granted | Correlacionado | Eco da sequência | Política de refresh | Atualiza estado |
| SSEM rejected/terminal | Correlacionado | Eco da sequência | Não | Remove |
| TTL expirado | Mesmo | Não inventado | Não | Remove e regista expiração |

O `sequenceNumber` é `MsgCount` 0–127. O wrap `127 → 0` é válido; a comparação usa aritmética serial módulo 128 com meio-intervalo 64, decisão de projeto a validar no gate de replay. Incrementar por mudança de qualquer pedido da mesma mensagem é coerente com 8.4.1; repetições sem mudança mantêm a sequência.

### 4.6 Timers, retry e cancelamento

A cláusula 8.4.2 não fixa intervalos numéricos. Por isso `SremTimingPolicy` é obrigatório e não recebe default de produção antes de G-12.1-TIMERS.

- `retryInterval`: intervalo mínimo entre tentativas, limitado pelo acesso/DCC;
- `maxRetries`: limite por versão do pedido;
- `contentTtl`: expiração do conteúdo fornecido pela aplicação;
- `responseTimeout`: espera máxima por SSEM antes de diagnóstico/retry;
- `cancelHold`: janela para enviar/repetir o cancellation;
- `maximumAgeMs` e `maximumFutureSkewMs`: freshness no recetor;
- `replayWindowMs`: retenção local de duplicados recentes.

O timestamp de transmissão pode ser renovado num retry sem mudar o conteúdo nem a sequência, desde que G-12.1-TIMERS confirme esta interpretação. Um atraso de fonte não pode ser disfarçado como ETA atual.

O cancelamento é um `SignalRequestPackage` com `requestType=priorityCancellation`, o mesmo intersection/requestId e lanes coerentes. Não existe estado SSEM chamado `cancelled`; o contrato de 12.2 deve definir qual resposta encerra a espera sem inventar um enum.

### 4.7 Replay e freshness

A chave semântica proposta é:

```text
(authenticated certificate/signer, requestor.stationId,
 intersection.region, intersection.id, requestId)
```

Decisões:

| Caso | Resultado |
|---|---|
| Primeiro pedido válido | Aceita e regista sequência |
| Mesmo pacote assinado reenviado | Drop no replay comum |
| Mesma chave, mesma sequência, mesmo conteúdo | Drop por duplicado semântico |
| Mesma chave, mesma sequência, conteúdo diferente | Rejeição por conflito |
| Sequência mais antiga | Drop por out-of-order |
| Sequência mais recente | Atualiza estado |
| Timestamp stale ou futuro além da política | Drop por freshness |
| Certificate/signer diferente | Nova chave; identidade continua validada |

O replay não usa `packetId`, `stationId` isolado ou `requestId` isolado como chave universal. Na comparação de conteúdo, o timestamp de transmissão é excluído; role/type, provedor, pedidos, lanes, ETA e duration são incluídos. Assim, um retry com timestamp renovado e mesma sequência é repetição semântica, não conflito.

### 4.8 Relação com SSEM

A view neutra de SSEM deve preservar:

```text
intersection.region/id
requester.stationId
requester.requestId
requester.requestSequence
requester.role
inboundOn/outboundOn
status
minute/second/duration
signalStatus.sequenceNumber
```

A correlação exige intersection + requestor + requestId + requestSequence. Role, lanes e duração são verificações de coerência, não substituem a chave. Um SSEM para outro pedido não pode encerrar o lifecycle local. Um SSEM `processing` não significa `granted`.

### 4.9 Relação com SPATEM

- `region/intersectionId` do SREM deve existir no contexto SPATEM/MAPEM quando disponível;
- `revision` e timestamp SPATEM são metadados de comparação; SREM não os contém;
- `inBoundLane` só pode ser relacionado a um movement através de MAPEM ou mapa explícito;
- `laneId != signalGroup` por definição;
- uma atualização de prioridade não altera SPATEM automaticamente;
- inconsistências são registadas com motivo e não produzindo falsa prova de controlo.

### 4.10 Contratos auxiliares exatos

```cpp
enum class SremRequestState : std::uint8_t {
    Idle,
    ActivePending,
    ActiveAccepted,
    TerminalRejected,
    TerminalCancelled,
    TerminalExpired
};

struct SremRequestIntent {
    SremIntersectionReference intersection;
    SremRequestType requestType{SremRequestType::PriorityRequest};
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::optional<SremUtcTime> estimatedArrival;
    std::optional<std::uint16_t> durationMs;
};

struct SremRequestCommand {
    std::uint32_t requestorStationId{0};
    std::uint16_t role{0};
    std::optional<std::uint16_t> vehicleType;
    std::optional<SremServiceProvider> serviceProvider;
    SremRequestIntent intent;
    SremUtcTime timestamp;
    std::optional<std::uint8_t> existingRequestId;
};

struct SremRequestKey {
    std::uint32_t requestorStationId{0};
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint8_t requestId{0};
};

struct SremReplayKey {
    std::string certificateIdHex;
    SremRequestKey request;
};

struct SremReplayEntry {
    bool hasSequence{false};
    std::uint8_t sequence{0};
    std::uint64_t timestampUs{0};
    std::vector<std::uint64_t> fingerprints;
};

bool operator==(const SremRequestKey& left, const SremRequestKey& right);
bool operator==(const SremReplayKey& left, const SremReplayKey& right);

struct SremReplayKeyHash {
    std::size_t operator()(const SremReplayKey& key) const noexcept;
};

struct SremReplayContext {
    std::unordered_map<SremReplayKey, SremReplayEntry, SremReplayKeyHash> database;
};

struct SremGenerationDecision {
    enum class Action { Send, Suppress };
    Action action{Action::Suppress};
    std::optional<SremMessage> message;
    std::string reason;
};

struct SremCodecResult {
    bool success{false};
    std::vector<std::uint8_t> bytes;
    std::optional<SremMessage> message;
    std::string error;
};

struct SremSspVerdict {
    bool allowed{false};
    std::string reason;
};

struct SremStatusView {
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint32_t requesterStationId{0};
    std::uint8_t requestId{0};
    std::uint8_t requestSequence{0};
    std::optional<std::uint16_t> role;
    SremLaneAccess inbound;
    std::optional<SremLaneAccess> outbound;
    std::uint16_t status{0};
    std::optional<SremUtcTime> timestamp;
    std::optional<std::uint16_t> durationMs;
    std::uint8_t statusSequence{0};
};

struct SremCorrelationResult {
    bool matched{false};
    bool terminal{false};
    std::string reason;
};

struct SremSpatemConsistencyReport {
    bool intersectionKnown{false};
    bool timingFresh{false};
    bool laneMappingKnown{false};
    std::vector<std::string> warnings;
};

using SremTimestamp = std::chrono::microseconds;

class SremRequestManager {
public:
    SremGenerationDecision Submit(const SremRequestCommand& command);
    SremCorrelationResult OnStatus(const SremStatusView& status);
    bool Cancel(const SremRequestKey& key);
    void Tick(const SremTimestamp& now);
};

class ISremRequestSource {
public:
    virtual ~ISremRequestSource() = default;
    virtual std::vector<SremRequestCommand> Poll(const SremTimestamp& now) = 0;
};

class VanetzaSremCodec {
public:
    static SremCodecResult Encode(const SremMessage& message);
    static SremCodecResult Decode(const std::vector<std::uint8_t>& bytes);
};

class SremSspValidator {
public:
    static SremSspVerdict Validate(const std::vector<std::uint8_t>& ssp,
                                   const SremMessage& message);
};

class SremTransportGateway {
public:
    using SendFunction = std::function<bool(
        PacketContext&, const BtpTxRequest&, const std::vector<std::uint8_t>&)>;
    explicit SremTransportGateway(SendFunction sendFunction);
    bool Send(PacketContext& context, const std::vector<std::uint8_t>& payload) const;
};

class SremReplayProtection {
public:
    bool Process(PacketContext& context,
                 const SremMessage& message,
                 SremReplayContext& replay);
};

class SremRxPipeline {
public:
    bool Process(PacketContext& context,
                 const std::vector<std::uint8_t>& payload,
                 SremMessage& message,
                 SremReceiveMetadata& metadata,
                 SremReplayContext& replay,
                 ISremRequestConsumer& consumer);
};
```

`SremRequestIntent` não contém `requestId`; o allocator do gestor atribui-o. Para update/cancel, `existingRequestId` identifica o pedido existente e o gestor valida a chave antes de incrementar a sequência. O gestor mantém um registo por pedido e compõe a mensagem com o conjunto ativo do mesmo requestor; uma mudança em qualquer pedido incrementa a sequência da mensagem.

---

## 5. Mapa de ficheiros exatos (versão atualizada)

Todos os caminhos são relativos a `/home/mmendes/final/ns-3.47`. Os ficheiros **Manter** existem. Os que o plano original pedia como **Criar** mas que não existem foram **removidos/superseded** — ver §3.3 e `RELATORIO_VERIFICACAO_PLANO_SREM.md`.

### 5.1 Domínio, lifecycle e codec

| Estado | Ficheiro | Responsabilidade |
|---|---|---|
| Manter | `scratch/vanetza_integration/srem/types/srem_message.h` | Modelo neutro e enums |
| Manter | `scratch/vanetza_integration/srem/types/srem_status.h` | View SSEM e consistência SPATEM |
| Manter | `scratch/vanetza_integration/srem/profile/srem_normative_profile.json` | Constantes e decisões normativas |
| Manter | `scratch/vanetza_integration/srem/lifecycle/srem_request_manager.h` | Interface do gestor |
| Manter | `scratch/vanetza_integration/srem/lifecycle/srem_request_manager.cc` | IDs, sequência e estados |
| Manter | `scratch/vanetza_integration/srem/lifecycle/srem_timing_policy.h` | Política de timers |
| Manter | `scratch/vanetza_integration/srem/source/srem_synthetic_source.h` | Fonte sintética |
| Manter | `scratch/vanetza_integration/srem/source/srem_synthetic_source.cc` | Eventos determinísticos |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h` | `Encode`/`Decode` (usa `vanetza::asn1::Srem`) |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.cc` | Orquestração UPER |
| Remover (superseded) | `scratch/vanetza_integration/srem/consumer/srem_request_consumer.h` | Contrato de entrega — `ISremRequestConsumer` já está em `srem/types/srem_message.h`; consumador concreto `SremRuntimeConsumer` |
| Remover (superseded) | `scratch/vanetza_integration/wrappers/vanetza/srem/srem_asn1_builder.h/.cc`, `srem_converter.h/.cc`, `uper/srem_uper_encoder.cc`, `uper/srem_uper_decoder.cc` | superseded: encode/decode delegados ao módulo ASN.1 `vanetza::asn1::Srem` |

### 5.2 Transporte, RX e segurança

| Estado | Ficheiro | Responsabilidade |
|---|---|---|
| Manter | `scratch/vanetza_integration/srem/transport/srem_transport_policy.h` | Porta 2007, AID 140, SHB |
| Manter | `scratch/vanetza_integration/srem/transport/srem_transport_gateway.h` | Envio pelo gateway comum |
| Manter | `scratch/vanetza_integration/srem/service/srem_service.h` | Serviço TX |
| Manter | `scratch/vanetza_integration/srem/service/srem_service.cc` | Geração/encode/TX |
| Manter | `scratch/vanetza_integration/srem/rx/srem_rx_pipeline.h` | Interface RX |
| Manter | `scratch/vanetza_integration/srem/rx/srem_rx_pipeline.cc` | Verify/decode/validate/replay/deliver |
| Manter | `scratch/vanetza_integration/srem/replay/srem_replay_context.h` | Estado de replay |
| Manter | `scratch/vanetza_integration/srem/replay/srem_replay_protection.h` | Interface de replay |
| Manter | `scratch/vanetza_integration/srem/replay/srem_replay_protection.cc` | Ordem, duplicado e conflito |
| Manter | `scratch/vanetza_integration/srem/security/srem_ssp_validator.h` | Contrato de autorização de conteúdo |
| Manter | `scratch/vanetza_integration/srem/security/srem_ssp_validator.cc` | Tabela 21/B.1 |
| Manter | `scratch/vanetza_integration/srem/consistency/srem_spatem_consistency.h` | Contrato de coerência |
| Manter | `scratch/vanetza_integration/srem/consistency/srem_spatem_consistency.cc` | Diagnóstico interseção/tempo/map |
| Remover (superseded) | `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_sign_service.h/.cc` | superseded: `DenmV3SignService` com autorização AID 140 por ticket |
| Remover (superseded) | `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_verify_service.h/.cc` | superseded: perfil `Srem` no `DenmV3VerifyService` |
| Remover (superseded) | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_sign_service.h/.cc` | Roteamento por AID no dispatcher existente |

### 5.3 Fonte SUMO

| Estado | Ficheiro | Responsabilidade |
|---|---|---|
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_publisher.py` | Lê TraCI e publica intenções explícitas |
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_mapper.py` | Valida mapa TLS/link/lane/role |
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_parser.h` | Parser neutro |
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_parser.cc` | Serialização → intenção neutra |
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_source.h` | Fonte C++ |
| Manter | `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_source.cc` | Entrega ao gestor SREM |
| Manter | `scratch/vanetza_integration/sumo_adapter/srem_sumo_profile.json` | Mapa e intenções do perfil |
| Manter | `scratch/test/fixtures/SREM/sumo_srem_scenario.json` | Cenário determinístico de teste |

O registo novo é `SUMO_SREM_REQUEST`. O registo `SUMO_TLS` existente não é sobrecarregado.

### 5.4 Integração e analyzer

| Estado | Ficheiro | Alteração |
|---|---|---|
| Manter | `scratch/vanetza_integration/context/packet/packet_types.h` | `PayloadType::SREM` |
| Manter | `scratch/vanetza_integration/context/packet/packet_types.cc` | `ToString(SREM)` |
| Manter | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.h` | Estado de replay/consumer SREM |
| Manter | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc` | Handler 2007 e wiring RX |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc` | Dispatcher de signers e verifier SREM |
| Manter | `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc` | Chamada do verificador comum |
| Manter | `scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc` | Chamada do verificador comum |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h` | Perfil `SremVehicle` para AID 140 |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc` | Roteamento e configuração SREM |
| Manter | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h` | Diretórios PKI/CRL SREM |
| Manter | `scratch/vanetza_integration/context/simulation_context/simulation_context.h` | Flags/caminhos SREM |
| Manter | `scratch/vanetza_integration/context/simulation_context/simulation_context.cc` | Parsing e validação |
| Manter | `scratch/v2x/v2x_sumo.cc` | Wiring do serviço/fonte no cenário |
| Manter | `scratch/test/support/v3_pki_issuer/main.cpp` | Perfil `srem-vehicle`, AID 140 e SSP |
| Manter | `scratch/v2x_analyzer/metrics/srem.py` | Métricas SREM |
| Manter | `scratch/v2x_analyzer/metrics/rx_pipeline.py` | Eventos RX SREM |
| Manter | `scratch/v2x_analyzer/metrics/tx_pipeline.py` | Eventos TX SREM |
| Manter | `scratch/v2x_analyzer/report.py` | Secção SREM |
| Manter | `scratch/CMakeLists.txt` | Objeto `vanetza_srem_obj` e link no executável |

### 5.5 Testes e evidência

| Estado | Ficheiro | Observação |
|---|---|---|
| Manter | `scratch/test/Green/SREM/test_srem_normative_profile.py` | baseline |
| Manter | `scratch/test/Green/SREM/test_srem_neutral_model_contract.py` | modelo neutro |
| Manter | `scratch/test/Green/SREM/test_srem_spatem_consistency.cc/.py` | consistência SPATEM |
| Manter | `scratch/test/Green/SREM/test_srem_ssem_correlation.cc/.py` | correlação SREM↔SSEM |
| Manter | `scratch/test/Green/SREM/test_srem_transport_policy.py` | política de transporte |
| Manter | `Red/SREM/test_srem_cancel_hold.cc/.py` | cancel hold |
| Manter | `Red/SREM/test_srem_cancellation.cc/.py` | cancelamento |
| Manter | `Red/SREM/test_srem_lifecycle_timing.cc/.py` | lifecycle/timers |
| Manter | `Red/SREM/test_srem_local_tx_retry.cc/.py` | retry de TX local |
| Manter | `Red/SREM/test_srem_replay_protection.cc/.py` | replay |
| Manter | `Red/SREM/test_srem_rx_pipeline.cc/.py` | RX semântico/freshness |
| Manter | `Red/SREM/test_srem_source_lifecycle.cc/.py` | fonte sintética |
| Manter | `Red/SREM/test_srem_ssem_e2e_runtime.cc/.py` | E2E sintético SREM↔SSEM |
| Manter | `Red/SREM/test_srem_sumo_source.cc/.py` | fonte SUMO controlada |
| Manter | `Red/SREM/test_srem_tx_failure.cc/.py` | falhas de TX |
| Manter | `Red/SREM/test_srem_tx_service.py` | serviço TX |
| Manter | `Red/SREM/test_srem_uper_codec.cc/.py` | codec UPER |
| Manter | `Red/SREM/test_srem_vanetzaruntime_shutdown.cc/.py` | shutdown do runtime |
| Manter | `Red/SREM/test_srem_robustness_matrix.py` | matriz negativa (14 categorias) |
| Manter | `Red/Security/test_srem_v3_signer_contract.py` | assinatura V3 AID 140 |
| Manter | `Red/Security/test_srem_v3_verify_contract.py` | verificação/SSP |
| Manter | `Red/Security/test_srem_v3_tx_runtime.cc/.py` | runtime TX V3 |
| Manter | `Red/Security/test_srem_v3_sign_verify_runtime.cc/.py` | sign/verify V3 |
| Manter | `Red/Security/test_srem_v3_rx_e2e_runtime.cc/.py` | RX E2E V3 |
| Manter | `scratch/test/fixtures/SREM/ssem_granted_fixture.json` | fixture SSEM granted |
| Manter | `scratch/test/fixtures/SREM/ssem_processing_fixture.json` | fixture SSEM processing |
| Manter | `scratch/test/fixtures/SREM/ssem_rejected_fixture.json` | fixture SSEM rejected |
| Manter | `scratch/test/fixtures/SREM/sumo_srem_scenario.json` | cenário SUMO |
| Manter | `scratch/test/Green/SREM/evidence/source.md` | evidência source |
| Manter | `scratch/test/Green/SREM/evidence/build.log` | evidência build |
| Manter | `scratch/test/Green/SREM/evidence/regression.log` | evidência regressão |
| Manter | `scratch/test/Green/SREM/evidence/SHA256SUMS.txt` | hashes da evidência |

### 5.5.1 Fichiros adicionais (criados na verificação)

| Estado | Ficheiro | Observação |
|---|---|---|
| Criar | `scratch/test/Green/SREM/test_srem_packet_context_logging.py` | Classificação PacketContext e presença de métricas SREM no analyzer |
| Criar | `Red/SREM/test_srem_uper_decoder_malformed.cc` / `.py` | Rejeição de payload truncado e bytes malformados (`SREM_UPER_MALFORMED_REJECTED=PASS`) |
| Criar | `Red/SREM/test_srem_codec_wrong_header.cc` / `.py` | Rejeição de header corrompido (`SREM_WRONG_HEADER_REJECTED=PASS`) |
| Criar | `Red/SREM/test_srem_rx_dispatch_wiring.py` | Wiring do handler BTP 2007 no `VanetzaRuntime` |
| Criar | `Red/SREM/test_srem_security_fault_injection.py` | Fail-closed sem verificação criptográfica |
| Criar | `Red/Security/test_srem_pki_fixture.py` | Perfil PKI `vehicle-srem` (AID 140) no `v3_pki_issuer` |
| Criar | `scratch/test/fixtures/SREM/srem_golden_vectors.json` | Golden vector semântico SREM |
| Criar | `scratch/test/fixtures/SREM/generate_golden_vectors.py` | Validação dos golden vectors |
| Criar | `scratch/test/Green/SREM/evidence/commands.txt` | Comandos de reprodução |
| Criar | `scratch/test/Green/SREM/evidence/runtime.log` | Evidência runtime (SUMO source, SREM↔SSEM E2E) |
| Criar | `scratch/test/Green/SREM/evidence/security.log` | Evidência security (V3 AID 140/637, fail-closed) |

## 6. Sequência oficial de fases

```text
12.1.0  Gate de baseline e autorização
  |
12.1.1  Gate normativo ASN.1 V2.3.1 ↔ upstream V2.1.1
  |
12.1.2  Modelo neutro e perfil de mensagem
  |
12.1.3  Codec UPER e golden vectors
  |
12.1.4  IDs, sequência e lifecycle
  |
12.1.5  Timers, retry, update e cancelamento
  |
12.1.6  Fonte sintética
  |
12.1.7  Transporte BTP/GN e dispatch
  |
12.1.8  PKI, SSP e autorização de conteúdo
  |
12.1.9  Signer/verifier V3 e fail-closed
  |
12.1.10 Serviço TX
  |
12.1.11 RX semântico, freshness e replay
  |
12.1.12 Correlação SSEM e consistência SPATEM
  |
12.1.13 PacketContext e analyzer
  |
12.1.14 E2E sintético
  |
12.1.15 Fonte SUMO
  |
12.1.16 Robustez, regressão e closeout
```

A ordem só muda se uma dependência técnica for demonstrada. Nenhuma fase de segurança ou transporte precede o fecho do perfil ASN.1.

---

## 7. Tarefas de implementação

### Tarefa 12.1.0 — Gate de baseline e preservação

**Ficheiros:**
- Criar: `scratch/test/Green/SREM/evidence/commands.txt`
- Criar: `scratch/test/Green/SREM/evidence/source.md`
- Modificar: nenhum ficheiro de produção

**Interfaces:**
- Consumes: roadmap Release 2, planos CPM/VAM, estado Git atual.
- Produces: baseline reproduzível e lista de alterações preservadas.

- [x] **RED — escrever o teste de baseline**

Criar `scratch/test/Green/SREM/test_srem_normative_profile.py` com uma asserção que exige `scratch/test/Green/SREM/evidence/source.md` e o commit `1266d8a264b3beb58c1854a54deca6d51d05309d`.

```bash
cd /home/mmendes/final/ns-3.47
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_normative_profile.py
```

Resultado esperado: falha RED porque a evidência ainda não existe.

- [x] **GREEN — registar o baseline sem o alterar**

Executar os comandos Git de leitura, build e regressão abaixo. Guardar saídas e códigos de saída em `commands.txt`; resumir paths/lines em `source.md`.

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests
```

Resultado esperado: build e suites anteriores PASS; diferenças face ao baseline são explicadas antes de avançar.

- [x] **Entregável:** baseline source/build/regression verificável; worktree sujo preservado; nenhum stash/reset/clean.

---

### Tarefa 12.1.1 — Gate normativo e compatibilidade Vanetza

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/profile/srem_normative_profile.json`
- Criar: `scratch/test/Green/SREM/evidence/source.md`
- Modificar: `scratch/test/Green/SREM/test_srem_normative_profile.py`

**Interfaces:**
- Consumes: `TS103301v211-SREM.asn`, TS 103 301 V2.3.1, CDD/DSRC, prefixos Vanetza.
- Produces: perfil normativo congelado e decisão de prefixo.

- [x] **RED — exigir o perfil e os hashes**

Adicionar asserções para `messageId=9`, `protocolVersion=2`, AID 140, porta 2007, SSP versão 3 e hash V2.3.1 `8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596`.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_normative_profile.py
```

Resultado esperado: RED por perfil ausente ou hash divergente.

- [x] **GREEN — fechar G-12.1-NORM e G-12.1-VANETZA**

Obter o módulo `release2_v2.3.1` e dependências CDD/DSRC; comparar constraints, enums, imports e campos com o arquivo V2.1.1. Compilar um probe nos prefixos isolados 26.02/26.09. Criar o JSON apenas com a decisão aprovada.

```bash
sha256sum scratch/docs/SREM/normative/v211/TS103301v211-SREM.asn
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_normative_profile.py
```

Resultado esperado: `SREM_NORMATIVE_PROFILE=PASS` e `SREM_ASN1_V231_HASH=PASS`.

Resultado observado em 2026-12-29: cinco módulos V2.3.1 verificados por
SHA-256 e auditados estruturalmente (`SREM_ASN1_V231_HASH=PASS`,
`ASN1_AUDIT=PASS`); bindings r5 gerados/normalizados/compilados e probes
UPER positivos/negativos executados em isolamento
(`SREM_NORMATIVE_PROBE_EVIDENCE=PASS`, `SREM_PROBE_VALIDATION=PASS`,
`SREM_NEGATIVE_CONFORMANCE=PASS`). Decisão: manter Vanetza 26.02 /
TS 103 301 V2.1.1 em produção, sem alegação de conformidade V2.3.1; dois
gaps de enumeração extensível r5 e a ausência de serialização de
`serviceProviderId`/`ocit` no codec 26.02 ficam documentados.

- [x] **Entregável:** decisão escrita de schema/prefixo; nenhum header de uma versão ligado a biblioteca de outra (`scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md`).

---

### Tarefa 12.1.2 — Modelo neutro e perfil de mensagem

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/types/srem_message.h`
- Criar: `scratch/test/Green/SREM/test_srem_neutral_model_contract.cc`
- Criar: `scratch/test/Green/SREM/test_srem_neutral_model_contract.py`

**Interfaces:**
- Consumes: tipos e constantes da tarefa 12.1.1.
- Produces: `SremMessage`, `SremRequestPackage`, `SremRequestor`, `SremUtcTime`, `SremReceiveMetadata`.

- [x] **RED — compilar o contrato neutro**

O teste C++ cria um pedido `publicTransport`, intersection 42, requestId 7, lanes 2/10, ETA e duração 8000 ms, valida provedor com país de duas letras e identificador 0–16383 quando presente, e verifica que nenhum header ASN.1 é incluído.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_neutral_model_contract.py
```

Resultado esperado: RED porque `srem_message.h` não existe.

- [x] **GREEN — implementar o modelo mínimo**

Criar o header com os tipos da secção 4.4 e validações de limites sem dependência Vanetza.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_neutral_model_contract.py
```

Resultado esperado: `SREM_NEUTRAL_MODEL=PASS`.

- [x] **Entregável:** modelo compilável e testável isoladamente; limites e ausência/presença opcional representados.

---

### Tarefa 12.1.3 — Codec UPER e golden vectors

**Ficheiros:**
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/srem_asn1_builder.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/srem_asn1_builder.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/srem_converter.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/srem_converter.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/vanetza_srem_codec.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/uper/srem_uper_encoder.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/srem/uper/srem_uper_decoder.cc`
- Criar: `scratch/test/Green/SREM/test_srem_uper_roundtrip.cc`
- Criar: `scratch/test/Green/SREM/test_srem_uper_roundtrip.py`
- Criar: `scratch/test/Red/SREM/test_srem_uper_decoder_malformed.cc`
- Criar: `scratch/test/Red/SREM/test_srem_uper_decoder_malformed.py`
- Criar: `scratch/test/Red/SREM/test_srem_codec_wrong_header.cc`
- Criar: `scratch/test/Red/SREM/test_srem_codec_wrong_header.py`
- Criar: `scratch/test/fixtures/SREM/generate_golden_vectors.py`
- Criar: `scratch/test/fixtures/SREM/srem_golden_vectors.json`

**Interfaces:**
- Consumes: `SremMessage`, schema V2.3.1 aprovado, APIs UPER do prefixo escolhido.
- Produces: `SremCodecResult VanetzaSremCodec::Encode(const SremMessage&)` e `Decode(const std::vector<std::uint8_t>&)`.

- [x] **RED — round-trip e casos negativos**

Escrever testes para request/update/cancellation, campos opcionais, limites 0/255/65535/127, lista 1/32/33, truncagem, header errado e duração 65536.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_codec_wrong_header.py
```

Resultado esperado: RED por codec ausente.

- [x] **GREEN — implementar codec e fixtures**

Gerar vectors com o script, verificar bytes com decoder independente quando disponível e congelar SHA-256 no JSON. O encoder rejeita valores inválidos antes de chamar UPER.

```bash
python3 scratch/test/fixtures/SREM/generate_golden_vectors.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_codec_wrong_header.py
```

Resultado esperado: `SREM_UPER_ROUNDTRIP=PASS`, `SREM_UPER_MALFORMED_REJECTED=PASS` e `SREM_WRONG_HEADER_REJECTED=PASS`.

- [x] **Entregável:** UPER determinístico, limites e rejeições verificados; schema congelado.

---

### Tarefa 12.1.4 — IDs, sequência e lifecycle

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/lifecycle/srem_request_manager.h`
- Criar: `scratch/vanetza_integration/srem/lifecycle/srem_request_manager.cc`
- Criar: `scratch/test/Green/SREM/test_srem_request_lifecycle.cc`
- Criar: `scratch/test/Green/SREM/test_srem_request_lifecycle.py`

**Interfaces:**
- Consumes: `SremMessage`, `SremRequestType`.
- Produces: `SremGenerationDecision SremRequestManager::Submit(SremRequestCommand)`, `OnStatus(SremStatusView)`, `Cancel(SremRequestKey)` e `Tick(SremTimestamp)`.

- [x] **RED — capturar allocator e transições**

Testar novo pedido, update, cancellation, colisão de requestId, wrap 127→0 e esgotamento dos 256 IDs.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_request_lifecycle.py
```

Resultado esperado: RED porque o gestor não existe.

- [x] **GREEN — implementar estado mínimo**

Criar o registo por `(stationId, intersection, requestId)`, manter sequência por mensagem e não reutilizar ID ativo.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_request_lifecycle.py
```

Resultado esperado: `SREM_REQUEST_LIFECYCLE=PASS`.

- [x] **Entregável:** nenhuma colisão silenciosa; update/cancel mantêm requestId e incrementam sequência.

---

### Tarefa 12.1.5 — Timers, retry, update e cancelamento

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/lifecycle/srem_timing_policy.h`
- Modificar: `scratch/vanetza_integration/srem/lifecycle/srem_request_manager.cc`
- Criar: `scratch/test/Green/SREM/test_srem_timers.cc`
- Criar: `scratch/test/Green/SREM/test_srem_timers.py`

**Interfaces:**
- Consumes: `SremTimingPolicy`, relógio de simulação injetado.
- Produces: decisões determinísticas de retry, expiração e cancel hold.

- [x] **RED — fechar G-12.1-TIMERS com testes**

Usar um `FixturePolicy` explícito, sem o apresentar como valor normativo. Testar retry sem mudança de sequência, limite de retries, TTL, response timeout e paragem após cancel.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_timers.py
```

Resultado esperado: RED por política/timers ausentes.

- [x] **GREEN — implementar temporização no gestor**

Não criar defaults de produção antes da decisão do gate; injetar política completa e registar motivo de supressão/expiração.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_timers.py
```

Resultado esperado: `SREM_TIMERS=PASS`.

- [x] **Entregável:** retry/update/cancel/expiração observáveis e sem sequência inventada.

---

### Tarefa 12.1.6 — Fonte sintética

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/source/srem_synthetic_source.h`
- Criar: `scratch/vanetza_integration/srem/source/srem_synthetic_source.cc`
- Criar: `scratch/test/Green/SREM/test_srem_synthetic_source.cc`
- Criar: `scratch/test/Green/SREM/test_srem_synthetic_source.py`

**Interfaces:**
- Consumes: relógio de simulação e cenário determinístico.
- Produces: `ISremRequestSource` que emite `SremRequestCommand` para o gestor.

- [x] **RED — cenário priority/update/cancel**

Criar eventos em tempos controlados para `publicTransport` e `ambulance`, com intersection 42, requestId 7, lanes 2/10, ETA 20 s e duração 8 s.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_synthetic_source.py
```

Resultado esperado: RED por fonte ausente.

- [x] **GREEN — implementar agenda determinística**

A fonte não conhece ASN.1, BTP ou certificados.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_synthetic_source.py
```

Resultado esperado: `SREM_SYNTHETIC_SOURCE=PASS`.

- [x] **Entregável:** eventos reproduzíveis e separados do codec/transporte.

---

### Tarefa 12.1.7 — Transporte BTP/GN e dispatch

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/transport/srem_transport_policy.h`
- Criar: `scratch/vanetza_integration/srem/transport/srem_transport_gateway.h`
- Criar: `scratch/test/Green/SREM/test_srem_transport_policy.cc`
- Criar: `scratch/test/Green/SREM/test_srem_transport_policy.py`
- Criar: `scratch/test/Red/SREM/test_srem_rx_dispatch_wiring.py`

**Interfaces:**
- Consumes: `BtpTxRequest`, gateway BTP comum.
- Produces: `MakeSremBtpRequest()` e handler RX 2007 isolado.

- [x] **RED — verificar parâmetros e isolamento**

Testar porta 2007, AID 140, SHB, ausência de destination area e não substituição dos handlers 2001/2002/2004/2009/2018.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_transport_policy.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_rx_dispatch_wiring.py
```

Resultado esperado: RED por perfil/handler ausentes.

- [x] **GREEN — implementar política e registry**

Fechar G-12.1-GN com os parâmetros efetivamente observados no pedido TX.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_transport_policy.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_rx_dispatch_wiring.py
```

Resultado esperado: `SREM_TRANSPORT_POLICY=PASS` e `SREM_RX_DISPATCH=PASS`.

- [x] **Entregável:** 2007/AID140/SHB comprovados; dispatch dos restantes protocolos preservado.

---

### Tarefa 12.1.8 — PKI, SSP e autorização de conteúdo

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/security/srem_ssp_validator.h`
- Criar: `scratch/vanetza_integration/srem/security/srem_ssp_validator.cc`
- Criar: `scratch/test/Green/SREM/test_srem_ssp_validator.cc`
- Criar: `scratch/test/Green/SREM/test_srem_ssp_validator.py`
- Criar: `scratch/test/Red/Security/test_srem_pki_fixture.py`
- Modificar: `scratch/test/support/v3_pki_issuer/main.cpp`
- Criar: `certificates/SREM/README.md`
- Criar: `certificates/SREM/manifest/profile.json`

**Interfaces:**
- Consumes: `SremMessage`, SSP autenticado, perfil PKI.
- Produces: `SremSspVerdict Validate(const std::vector<std::uint8_t>& ssp, const SremMessage& message)`.

- [x] **RED — vetores SSP e fixture PKI**

Testar os três vetores da secção 2.3, bit de pedidos ausente, papel não autorizado, versão errada, bits reservados e provedor incompatível.

```bash
cmake --build cmake-cache --target v2x_test_pki_issuer -j2
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssp_validator.py
python3 scratch/test/run_tests.py --test Red/Security/test_srem_pki_fixture.py
```

Resultado esperado: RED por validador/perfil PKI ausentes.

- [x] **GREEN — implementar Tabela 21/B.1**

O fixture usa certificados temporários não produtivos; nenhuma chave privada é versionada.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssp_validator.py
python3 scratch/test/run_tests.py --test Red/Security/test_srem_pki_fixture.py
```

Resultado esperado: `SREM_SSP_VALIDATOR=PASS` e `SREM_PKI_FIXTURE=PASS`.

- [x] **Entregável:** AID 140 e SSP de conteúdo autorizam separadamente; G-12.1-SSP fechado.

---

### Tarefa 12.1.9 — Signer/verifier V3 e fail-closed

**Ficheiros:**
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_sign_service.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_sign_service.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_verify_service.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/srem_v3_verify_service.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_sign_service.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_sign_service.cc`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc`
- Modificar: `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc`
- Modificar: `scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc`
- Criar: `scratch/test/Red/SREM/test_srem_v3_security_probe.cc`
- Criar: `scratch/test/Red/SREM/test_srem_v3_security_probe.py`
- Criar: `scratch/test/Red/SREM/test_srem_security_fault_injection.py`

**Interfaces:**
- Consumes: credenciais `srem-vehicle`, runtime/position provider, CRL.
- Produces: dispatcher de sign por AID e verifier SREM; falha explícita para AID não configurado.

- [x] **RED — assinatura e falhas**

Testar AID 140 válido, AID 36 indevido no signer SREM, assinatura inválida, cadeia inválida, certificado expirado/revogado, CRL ausente e SSP de papel errado.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_security_fault_injection.py
```

Resultado esperado: RED por signer/verifier ausentes.

- [x] **GREEN — integrar dispatcher e verifier**

Preservar CAM/DENM no dispatcher; AID 140 só usa SREM. Atualizar todas as chamadas do verificador comum, incluindo runtimes SPATEM e CPM. A rotação de pseudónimo recarrega a credencial ativa sem associar identidades TraCI e sem reutilizar um signer de outro perfil. Nenhuma falha cai para dummy.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_security_fault_injection.py
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: `SREM_V3_SECURITY=PASS`; build PASS; falhas não geram entrega.

- [x] **Entregável:** TX assinado e RX autenticado/autorizado, com evidência security separada.

---

### Tarefa 12.1.10 — Serviço TX

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/service/srem_service.h`
- Criar: `scratch/vanetza_integration/srem/service/srem_service.cc`
- Criar: `scratch/test/Green/SREM/test_srem_tx_service.cc`
- Criar: `scratch/test/Green/SREM/test_srem_tx_service.py`
- Modificar: `scratch/CMakeLists.txt`

**Interfaces:**
- Consumes: `SremMessage`, `SremTransportGateway`, `PacketContext`.
- Produces: `bool SremService::Send(const std::shared_ptr<PacketContext>&, const SremMessage&, const SremTransportGateway&, const std::string&)`.

- [x] **RED — pipeline TX com gateway de teste**

Verificar `GENERATE → ENCODE → SIGN → BTP_TX → GEONET_TX → ACCESS_TX → SEND → TX_COMPLETE`, tipo SREM e metadados 2007/140.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_tx_service.py
```

Resultado esperado: RED por serviço/objeto CMake ausentes.

- [x] **GREEN — implementar serviço e ligar objeto**

Usar `TxBridgeContext` e o gateway comum; não duplicar adapter BTP.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_tx_service.py
cmake --build cmake-cache --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: `SREM_TX_SERVICE=PASS`; build PASS.

- [x] **Entregável:** TX completo com payload e metadados corretos.

---

### Tarefa 12.1.11 — RX semântico, freshness e replay

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/rx/srem_rx_pipeline.h`
- Criar: `scratch/vanetza_integration/srem/rx/srem_rx_pipeline.cc`
- Criar: `scratch/vanetza_integration/srem/replay/srem_replay_context.h`
- Criar: `scratch/vanetza_integration/srem/replay/srem_replay_protection.h`
- Criar: `scratch/vanetza_integration/srem/replay/srem_replay_protection.cc`
- Criar: `scratch/test/Green/SREM/test_srem_semantic_validation.cc`
- Criar: `scratch/test/Green/SREM/test_srem_semantic_validation.py`
- Criar: `scratch/test/Green/SREM/test_srem_replay_protection.cc`
- Criar: `scratch/test/Green/SREM/test_srem_replay_protection.py`
- Modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.h`
- Modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc`

**Interfaces:**
- Consumes: payload BTP, `PacketContext`, SSP verificado, `SremMessage`.
- Produces: entrega neutra ou razão de rejeição; estado de replay.

- [x] **RED — semântica e replay**

Testar header, role, IDs, lanes, ETA/duration, timestamp, lista vazia, duplicado, out-of-order, conflito, wrap 127→0 e stale.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_replay_protection.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_rx_dispatch_wiring.py
```

Resultado esperado: RED por pipeline/replay ausentes.

- [x] **GREEN — implementar RX**

Ordem: `VERIFY` do envelope, `DECODE`, autorização SSP, semântica, freshness/replay e entrega. Nenhuma rejeição gera `DELIVER_OK`.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_replay_protection.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_rx_dispatch_wiring.py
```

Resultado esperado: `SREM_SEMANTIC_VALIDATION=PASS`, `SREM_REPLAY=PASS` e `SREM_RX_DISPATCH=PASS`.

- [x] **Entregável:** pedido válido entregue; inválido, duplicado, conflituoso ou stale descartado com causa distinta.

---

### Tarefa 12.1.12 — Correlação SSEM e consistência SPATEM

**Ficheiros:**
- Criar: `scratch/vanetza_integration/srem/types/srem_status.h`
- Criar: `scratch/vanetza_integration/srem/consistency/srem_spatem_consistency.h`
- Criar: `scratch/vanetza_integration/srem/consistency/srem_spatem_consistency.cc`
- Criar: `scratch/test/Green/SREM/test_srem_ssem_correlation.cc`
- Criar: `scratch/test/Green/SREM/test_srem_ssem_correlation.py`
- Criar: `scratch/test/Green/SREM/test_srem_spatem_consistency.cc`
- Criar: `scratch/test/Green/SREM/test_srem_spatem_consistency.py`
- Criar: `scratch/test/fixtures/SREM/ssem_processing_fixture.json`
- Criar: `scratch/test/fixtures/SREM/ssem_granted_fixture.json`
- Criar: `scratch/test/fixtures/SREM/ssem_rejected_fixture.json`

**Interfaces:**
- Consumes: fixtures SSEM e `SpatemMessage`.
- Produces: `SremCorrelationResult` e `SremSpatemConsistencyReport`.

- [x] **RED — correlação exata**

Testar intersection/requestor/requestId/sequence, role/lanes divergentes, SSEM de outro pedido e `processing != granted`.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssem_correlation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_spatem_consistency.py
```

Resultado esperado: RED por contratos/consistência ausentes.

- [x] **GREEN — implementar views e diagnósticos**

Fechar G-12.1-SSEM e G-12.1-SPATEM. Não implementar SSEM TX/RX neste plano.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssem_correlation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_spatem_consistency.py
```

Resultado esperado: `SREM_SSEM_CORRELATION=PASS` e `SREM_SPATEM_CONSISTENCY=PASS`.

- [x] **Entregável:** correlação sem falsos matches; interseção/tempo/map coerentes ou limitação explícita.

---

### Tarefa 12.1.13 — PacketContext, logging e analyzer

**Ficheiros:**
- Modificar: `scratch/vanetza_integration/context/packet/packet_types.h`
- Modificar: `scratch/vanetza_integration/context/packet/packet_types.cc`
- Criar: `scratch/test/Green/SREM/test_srem_packet_context_logging.py`
- Criar: `scratch/v2x_analyzer/metrics/srem.py`
- Modificar: `scratch/v2x_analyzer/metrics/rx_pipeline.py`
- Modificar: `scratch/v2x_analyzer/metrics/tx_pipeline.py`
- Modificar: `scratch/v2x_analyzer/report.py`
- Criar: `scratch/v2x_analyzer/tests/test_srem_metrics.py`

**Interfaces:**
- Consumes: eventos SREM, `PacketContext`, parser existente.
- Produces: métricas separadas de pacotes, mensagens e pedidos.

- [x] **RED — classificação e métricas**

Testar `PayloadType::SREM`, correlação TX/RX por `packetId`, contagem de requests, retries, update/cancel, security/decode/semantic/replay e tamanho.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_packet_context_logging.py
python3 -m pytest scratch/v2x_analyzer/tests/test_srem_metrics.py
```

Resultado esperado: RED por tipo/métricas ausentes.

- [x] **GREEN — implementar classificação e relatório**

Uma mensagem com N pedidos continua a ser um pacote físico e uma mensagem SREM.

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_packet_context_logging.py
python3 -m pytest scratch/v2x_analyzer/tests
```

Resultado esperado: `SREM_PACKET_CONTEXT=PASS`; suite analyzer PASS.

- [x] **Entregável:** relatório distingue pacote, mensagem, pedido, versão e motivo de rejeição.

---

### Tarefa 12.1.14 — E2E sintético

**Ficheiros:**
- Criar: `scratch/test/Red/SREM/test_srem_synthetic_e2e.cc`
- Criar: `scratch/test/Red/SREM/test_srem_synthetic_e2e.py`
- Criar: `scratch/test/Green/SREM/evidence/runtime.log`
- Criar: `scratch/test/Green/SREM/evidence/security.log`

**Interfaces:**
- Consumes: fonte sintética, serviço TX, runtime RX, PKI `srem-vehicle`, consumidor de teste.
- Produces: prova A → ns-3 → B com conteúdo e segurança correlacionados.

- [x] **RED — escrever o harness E2E**

Seguir o mecanismo de `test_cpm_synthetic_e2e.py`: extrair receitas Ninja, compilar harness temporário e executar com PKI temporária.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
```

Resultado esperado: RED porque o harness/serviço ainda não está ligado.

- [x] **GREEN — executar o percurso real**

Confirmar station 4711 → RSU 1, intersection 42, request 7, sequência 5, lanes 2/10, ETA/duration, AID 140, SSP, BTP 2007, SHB, verificação criptográfica e entrega.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
```

Resultado esperado: `SREM_SYNTHETIC_E2E=PASS`, `SREM_SYNTHETIC_E2E_SEMANTICS=PASS` e `SREM_SYNTHETIC_E2E_SECURITY=PASS`.

- [x] **Entregável:** evidência runtime/security com `packetId`, fingerprint UPER e conteúdo TX/RX equivalentes.

---

### Tarefa 12.1.15 — Fonte SUMO controlada

**Ficheiros:**
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_publisher.py`
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_mapper.py`
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_parser.h`
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_parser.cc`
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_source.h`
- Criar: `scratch/vanetza_integration/sumo_adapter/sumo_srem_request_source.cc`
- Criar: `scratch/vanetza_integration/sumo_adapter/srem_sumo_profile.json`
- Criar: `scratch/test/fixtures/SREM/sumo_srem_scenario.json`
- Criar: `scratch/test/Red/SREM/test_srem_sumo_source.py`

**Interfaces:**
- Consumes: TraCI, tempo SUMO, mapa TLS/link/lane e intenções explícitas.
- Produces: `ISremRequestSource` que emite `SremRequestCommand`; `stationId` continua resolvido pela autoridade ITS.

- [x] **RED — mapa e rejeição de campos ausentes**

Cenário: `bus_1`, TLS `tls_1`, linkIndex 2, intersection 42, lanes 2/10, role `publicTransport`, intenção em tempo controlado. Testar TLS desconhecido, link sem mapa, role inválido e relógio inconsistente.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_sumo_source.py
```

Resultado esperado: RED por fonte/mapa ausentes.

- [x] **GREEN — implementar publisher/parser/source**

Fechar G-12.1-SUMO. Não inferir prioridade, ETA ou lane de IDs TraCI sem regra validada.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_sumo_source.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
```

Resultado esperado: `SREM_SUMO_SOURCE=PASS`; E2E sintético continua PASS.

- [x] **Entregável:** mudança controlada da cena SUMO produz mudança verificável no pedido, sem identidade TraCI no PDU.

---

### Tarefa 12.1.16 — Robustez, regressão e closeout

**Ficheiros:**
- Criar: `scratch/test/Red/SREM/test_srem_robustness_matrix.py`
- Criar: `scratch/test/Green/SREM/evidence/build.log`
- Criar: `scratch/test/Green/SREM/evidence/regression.log`
- Criar: `scratch/test/Green/SREM/evidence/SHA256SUMS.txt`
- Modificar: `scratch/docs/SREM/ETAPA_12_1_SREM_PLANO.md` apenas para registar resultados executados

**Interfaces:**
- Consumes: todas as fases anteriores.
- Produces: matriz de aceitação, evidência e decisão de DONE.

- [x] **RED — matriz negativa completa**

Executar casos de header, cardinalidade, IDs, lanes, tempo, duração, SSP, certificado, assinatura, CRL, replay, stale, cancel e concorrência.

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_robustness_matrix.py
```

Resultado esperado: RED enquanto algum caso não estiver coberto.

- [x] **GREEN — regressão total**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_sumo_source.py
git diff --check
git status --short --branch
```

Resultado esperado: todos PASS; nenhuma regressão CAM/DENM/SPATEM/CPM/VAM; worktree preservado.

- [x] **Entregável:** evidências source/build/runtime/security/regression com hashes e matriz de aceitação fechada.

---

## 8. Contratos de consome/produz entre fases

| De | Para | Contrato |
|---|---|---|
| 12.1.1 | 12.1.2/12.1.3 | Schema, versão, constantes e prefixo Vanetza |
| 12.1.2 | 12.1.3/12.1.4 | `SremMessage` e enums neutros |
| 12.1.3 | 12.1.10/12.1.11 | `Encode`/`Decode` UPER e erros tipados |
| 12.1.4 | 12.1.5/12.1.6 | `SremGenerationDecision`, request keys e estados |
| 12.1.5 | 12.1.10/12.1.14 | Política de timers e decisões de retry/cancel |
| 12.1.7 | 12.1.10/12.1.11 | `BtpTxRequest` 2007/AID140/SHB e dispatch |
| 12.1.8 | 12.1.9/12.1.11 | `SremSspVerdict` e credenciais de teste |
| 12.1.9 | 12.1.10/12.1.14 | Sign/verify V3 fail-closed |
| 12.1.10 | 12.1.14 | Serviço TX e taxonomia de eventos |
| 12.1.11 | 12.1.14/12.1.15 | Entrega neutra e rejeições |
| 12.1.12 | 12.2 SSEM | `SremStatusView` e chave de correlação |
| 12.1.13 | 12.1.16 | Métricas e relatório SREM |
| 12.1.14 | 12.1.15 | E2E sintético aprovado |
| 12.1.15 | 12.1.16 | Fonte SUMO validada |

---

## 9. Comandos de teste e resultados esperados

### 9.1 Descoberta e execução

```bash
python3 scratch/test/run_tests.py --list
python3 scratch/test/run_tests.py --suite green
python3 scratch/test/run_tests.py --suite red
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: descoberta exclui `evidence`, `historical` e `__pycache__`; todos os ficheiros SREM são encontrados; suite global sem erros.

### 9.2 Testes focados

```bash
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_normative_profile.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_neutral_model_contract.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_request_lifecycle.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_timers.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_transport_policy.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssp_validator.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_replay_protection.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_ssem_correlation.py
python3 scratch/test/run_tests.py --test Green/SREM/test_srem_spatem_consistency.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_codec_wrong_header.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_rx_dispatch_wiring.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_security_fault_injection.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_sumo_source.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_robustness_matrix.py
python3 scratch/test/run_tests.py --test Red/Security/test_srem_pki_fixture.py
```

Resultado esperado: marcadores `...=PASS` definidos em cada tarefa; casos negativos retornam sucesso do teste apenas porque a rejeição esperada ocorreu.

### 9.3 Analyzer

```bash
python3 -m pytest scratch/v2x_analyzer/tests/test_srem_metrics.py -v
python3 -m pytest scratch/v2x_analyzer/tests -v
```

Resultado esperado: métricas SREM e regressões CPM/existentes PASS.

### 9.4 Build

```bash
cmake --build cmake-cache --target v2x_test_pki_issuer -j2
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: compilação e link completos; símbolos SREM presentes; nenhum target de diagnóstico no executável de produção.

### 9.5 Runtime

```bash
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SREM/test_srem_sumo_source.py
```

Resultado esperado: logs TX/RX com `packetId`, porta 2007, AID 140, SSP, resultado criptográfico, sequência, requestId e entrega semântica.

---

## 10. Matriz de aceitação

| ID | Critério | Evidência esperada | Estado observado em 2026-12-29 |
|---|---|---|---|
| SREM-01 | Baseline e worktree preservados | Git status/diff e baseline atualizados | PASS — alterações preservadas; HEAD/branch documentados |
| SREM-02 | TS 103 301 V2.3.1 e hashes | Perfil normativo, diff ASN.1, CDD/DSRC e vetores | PASS com desvio documentado — V2.3.1 verificado (hash/diff/imports/bindings/probes isolados); produção mantém V2.1.1/26.02 sem alegação de conformidade V2.3.1 |
| SREM-03 | Prefixo Vanetza coerente | Probe e regressão por prefixo | PASS — decisão KEEP_26_02; 26.09 rejeitado (API V3/GCC 15 e SREM V2.1.1 no mesmo hash); sem ligação cruzada de headers |
| SREM-04 | Modelo neutro | Teste sem headers ASN.1/SUMO | PASS — contrato neutro e teste presentes |
| SREM-05 | UPER request/update/cancel | Round-trip e vectors locais | PASS — codec UPER executável e testado no baseline 26.02 |
| SREM-06 | Limites/cardinalidade | Boundaries e cardinalidades | PASS — limites cobertos pelo codec/robustness |
| SREM-07 | Payload malformado | Truncagem/header/enum rejeitados | PASS — testes de malformed UPER e header incorreto |
| SREM-08 | requestId único | Allocator e colisão testados | PASS — lifecycle e source tests |
| SREM-09 | Sequência e wrap | Update/cancel e 127→0 | PASS — testes de lifecycle/sequence |
| SREM-10 | Retry sem mudança | Mesma sequência e intervalo | PASS — retry e temporização cobertos |
| SREM-11 | Expiração/cancel hold | Estado terminal e sem retry | PASS — cancel/hold tests |
| SREM-12 | Fonte sintética | Agenda determinística | PASS — cenário e E2E sintéticos |
| SREM-13 | BTP 2007/AID140/SHB | Pedido TX e dispatch RX | PASS — transporte e dispatch no runtime/E2E |
| SREM-14 | Isolamento de handlers | Regressão dos protocolos existentes | PASS nos testes executados; suite global tem erro de setup externo CRL |
| SREM-15 | PKI SREM | Fixture AID140/SSP e CRL | PASS — fixture PKI local; produção externa continua gate separado |
| SREM-16 | SSP de conteúdo | Papel/pedidos/provedor autorizados | PASS para o perfil V2.1.1 local (modelo neutro e validador SSP comparam provedor quando presente); `serviceProviderId`/`ocit` V2.3.1 só provados em bindings isolados, não serializados no codec 26.02 |
| SREM-17 | Signer V3 | Assinatura real AID140 | PASS — assinatura real coberta por E2E |
| SREM-18 | Verifier V3 | Cadeia/assinatura/CRL | PASS para fixtures locais; aceitação de PKI de resposta no cenário de produção pendente |
| SREM-19 | Fail-closed | AID/credencial/SSP inválidos sem entrega | PASS — fault injection e testes de segurança |
| SREM-20 | TX produção | Taxonomia completa e `TX_COMPLETE` | PASS — serviço TX e fault handling cobertos |
| SREM-21 | RX semântico | Header/IDs/lanes/tempo válidos | PASS — pipeline e validação semântica |
| SREM-22 | Freshness | stale/future reject | PASS — freshness coberta pelo pipeline/runtime |
| SREM-23 | Replay | Duplicado/out-of-order/conflito/wrap | PASS — proteção e matriz de robustez |
| SREM-24 | SSEM correlação | Chave completa e estados distintos | PASS — E2E SREM→SSEM com estados processing/granted distintos |
| SREM-25 | SPATEM coerência | Interseção/tempo/map sem lane=group | PASS — teste de consistência SREM/SPATEM |
| SREM-26 | PacketContext | Um contexto por pacote | PASS — teste de contexto/analyzer |
| SREM-27 | Analyzer | Pacote/mensagem/pedido separados | PASS — campos de logging e testes analyzer |
| SREM-28 | E2E sintético | A → ns-3 → B assinado e entregue | PASS — evidência E2E correlacionada |
| SREM-29 | SUMO fonte | Cena controlada → pedido coerente | PASS — 8/8 casos no closeout anterior; sem alegação de controlo real |
| SREM-30 | Robustez | Matriz Red/Green completa | PASS — 14 categorias históricas + testes diretos; UPER/security negativos atuais passam |
| SREM-31 | Regressão | CAM/DENM/SPATEM/CPM/VAM PASS | PARTIAL — 686 testes descobertos, zero falhas de teste, um setup error de CRL |
| SREM-32 | Build produção | `ns3.47-v2x_sumo-default` PASS | PASS — clean build 1177/1177 e rebuild após fixes SREM 3/3 |
| SREM-33 | Evidência | Source/build/runtime/security/regression | PASS — evidências e SHA256 atualizados |
| SREM-34 | Documentação | Plano, estado, comandos e resultados | PASS — este ledger foi reconciliado com a execução atual |
| SREM-35 | DONE | Todos os gates obrigatórios fechados | NOT ACCEPTED — G-12.1-NORM encerrado com desvio documentado; validação PKI de resposta de produção permanece aberta |

---

## 11. Evidência mínima por fase

### 11.1 Source

```text
paths e linhas do modelo, lifecycle, codec, transporte, segurança e RX
decisões normativas com cláusula e hash
testes unitários e fixtures
diff limitado aos ficheiros da tarefa
```

### 11.2 Build

```text
comando completo
código de saída
compilador/prefixo Vanetza
símbolos e libs ligados
ausência de mistura 26.02/26.09
log de regressão dupla quando houver upgrade/backport
```

### 11.3 Runtime

```text
packetId TX/RX
stationId/GN_ADDR separados
requestId/intersection/lanes
sequenceNumber e requestType
timestamp/ETA/duration
porta/AID/transporte
encoded bytes e fingerprint
resultado de entrega e motivo de rejeição
```

### 11.4 Security

```text
certificado digest sem segredo
AID 140
SSP bytes e verificação de papel
cadeia/trust/issuer
validade e CRL
resultado criptográfico
casos negativos sem DELIVER_OK
```

### 11.5 Regression

```text
CAM-only
DENM-only
SPATEM-only
CPM-only
VAM-only
SREM-only
CAM + SREM
DENM + SREM
SPATEM + SREM
CPM + SREM
VAM + SREM
CAM + DENM + SPATEM + CPM + VAM + SREM
```

Se algum cenário combinado não for suportado pelo harness, registar a limitação e testar os caminhos afetados; não afirmar E2E não executado.

Cada `PASS` regista comando, código de saída, artefacto e critério. Logs antigos não provam a build atual.

---

## 12. Riscos e mitigação

| Risco | Impacto | Mitigação |
|---|---|---|
| Confundir ASN.1 V2.1.1 com V2.3.1 | Campos/constraints incompatíveis | Gate 12.1.1, hash e diff CDD/DSRC |
| Misturar Vanetza 26.02/26.09 | ABI/codec/segurança instáveis | Prefixo isolado e regressão dupla |
| Tratar builder upstream como serviço | Codec sem lifecycle/transporte | Exigir gestor, TX/RX e E2E |
| Inventar timers normativos | Comportamento não conformante | Política injetada e gate 12.1-TIMERS |
| Reutilizar requestId ativo | Respostas SSEM ambíguas | Allocator e teste de colisão/esgotamento |
| Incrementar sequência em retry | Falsa atualidade e conflito | Retry mantém conteúdo/sequência |
| Criar enum de preempção inexistente | PDU inválido | Papel + política de aplicação |
| Confundir lane/link/signal group | Pedido encaminhado ao movimento errado | Mapa explícito e gate SPATEM |
| Validar só assinatura/AID | SSP autoriza papel não pretendido | `SremSspValidator` depois do decode |
| Signer veicular rejeita AID 140 | SREM nunca transmitido | Dispatcher de signers |
| Verifier rejeita AID 140 | SREM nunca entregue | Perfil/verifier e fail-closed |
| Certificado sem permissões | Autorização indevida | Fixture PKI e testes de papel/provedor |
| Replay por packetId | Duplicado semântico aceite | Chave autenticada + sequência/requestId |
| Wrap de MsgCount | Update legítimo descartado | Aritmética serial e testes 127→0 |
| Clock drift | Freshness incorreto | Tempo ITS explícito e limites configurados |
| SUMO omnisciente | Prioridade/ETA fictícia | Intenção e mapa explícitos; sem inferência |
| Estabilidade TraCI como identidade | Privacidade/colisão | stationId pela autoridade ITS |
| SSEM de outro pedido | Encerramento falso | Chave completa de correlação |
| `processing` tratado como `granted` | Falsa prioridade | Estados e testes distintos |
| SPATEM alterado por SREM | Controlo não implementado | SREM não muta SPATEM no MVP |
| Contar requests como pacotes | Métricas incorretas | Contadores separados |
| Regressão de handlers/segurança | Protocolos anteriores quebram | Registry e matriz de regressão |
| Perda de trabalho PKI/CRL | Baseline corrompido | Preservar worktree; sem reset/stash/clean |

---

## 13. Definição de DONE

SREM está `DONE` apenas quando o projeto demonstra, em runtime:

```text
pedido de prioridade/preempção válido
    -> IDs e sequência corretos
    -> UPER V2.3.1
    -> assinatura V3 AID 140 + SSP autorizado
    -> BTP 2007 / GeoNetworking SHB / ns-3
    -> verificação criptográfica
    -> decode e validação semântica
    -> freshness/replay
    -> entrega neutra
    -> PacketContext e analyzer
    -> correlação SSEM/consistência SPATEM
    -> regressão completa
```

Critérios adicionais:

- request, update e cancellation demonstrados;
- retry, TTL e response timeout justificados e testados;
- nenhuma mensagem inválida, não autorizada, duplicada, conflituosa ou stale gera `DELIVER_OK`;
- E2E sintético e fonte SUMO controlada PASS;
- SSEM correlaciona sem falsos matches; `processing` não é `granted`;
- SPATEM não é alterado e lane não é confundido com signal group;
- métricas distinguem pacote, mensagem e pedido;
- CAM/DENM/SPATEM/CPM/VAM e build de produção PASS;
- evidência source/build/runtime/security/regression completa e com hashes;
- worktree preservado e alterações documentadas.

`DONE` não significa interoperabilidade OTA, controlo real de semáforos ou certificação ETSI.

---

## 14. Próximo passo após aprovação

A tarefa **12.1.0** e o gate **12.1.1** foram executados; o gate normativo encerrou com desvio documentado (baseline executável V2.1.1/Vanetza 26.02; bindings V2.3.1 isolados apenas como prova, sem ligação cruzada de headers e sem alegação de conformidade V2.3.1). O próximo passo bloqueante é a validação PKI de resposta em produção.

Depois do fecho de SREM, a Etapa 12.2 consome `SremStatusView` e a chave de correlação para implementar SSEM sem duplicar identidade, transporte ou análise.

---

## 15. Referências

### Normativas

- [ETSI TS 103 301 V2.3.1 (2026-04) — Facilities Layer; Infrastructure Services; Release 2](https://etsi.org/deliver/etsi_ts/103300_103399/103301/02.03.01_60/ts_103301v020301p.pdf)
- [ETSI TS 103 248 V2.5.1 — Basic Transport Protocol](https://etsi.org/deliver/etsi_TS/103200_103299/103248/02.05.01_60/ts_103248v020501p.pdf)
- [ETSI TS 102 965 V2.4.1 — ITS-AID](https://etsi.org/deliver/etsi_ts/102900_102999/102965/02.04.01_60/ts_102965v020401p.pdf)
- [ETSI TS 103 097 — ITS Security](https://etsi.org/deliver/etsi_ts/103000_103099/103097/)
- [ETSI ASN.1 TS 103 301 — repositório](https://forge.etsi.org/rep/ITS/asn1/is_ts103301)

### Implementação e projeto

- `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md`
- `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md`
- `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md`
- `scratch/docs/SPATEM/ETAPA_9_SPATEM_PLANO.txt`
- `vanetza-upstream/asn1/TS103301v211-SREM.asn`
- `vanetza-upstream/vanetza/facilities/priority_functions.hpp`
- `vanetza-upstream/vanetza/facilities/priority_functions.cpp`
- `vanetza-upstream/vanetza/asn1/tests/srem_ssem.cpp`
- `vanetza-upstream/docs/recipes/srem-ssem.md`
- `scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_publisher.py`
- [Vanetza upstream](https://github.com/riebl/vanetza), commit auditado `12eb84d6fac022d1b5d942bad08707a0c9a1291a`

---

**Estado do documento:** PROPOSED — implementação local autorizada e existente; gate normativo `G-12.1-NORM`/`G-12.1-VANETZA` encerrado com desvio documentado em 2026-12-29; validação PKI de resposta de produção continua por fechar.
**Próxima fase:** reproduzir a aceitação PKI de resposta no cenário de produção; qualquer adoção futura de V2.3.1 em produção exige novo prefixo compatível (ou bindings isolados aprovados), integração de `serviceProviderId`/`ocit`, resolução/verificação dos gaps de enumeração e regressão completa.

## 16. Addendum de auditoria — diferença ASN.1 V2.3.1

**Data da auditoria:** 2026-12-27; **reconciliação:** 2026-12-29
**Estado:** gate `G-12.1-NORM`/`G-12.1-VANETZA` encerrado com desvio documentado; não declarar conformidade V2.3.1 para o codec de produção. O projeto mantém a implementação executável V2.1.1 em Vanetza 26.02 (`vanetza::asn1::Srem`) e a integração 26.09 foi rejeitada pelo gate de compatibilidade.

A revisão da árvore ASN.1 oficial ETSI confirma que a mudança V2.3.1 é estrutural, não apenas uma atualização de digest. O repositório ETSI `is_ts103301` documenta que `RequestorDescription` adiciona o campo opcional `serviceProviderId` (`Provider`, proveniente do CDD) para autorização e passa a declarar `ocit` como opcional. A revisão também atualiza a dependência ETSI-ITS-CDD para `major-version-4 (4) minor-version-1 (1)` (CDD 4.1), coincidindo com o OID do módulo e o import de `SREM-PDU-Descriptions.asn`; o README oficial continha a versão 4.4 e foi corrigido/registado. A implementação vendorizada local continua a usar `vanetza-upstream/asn1/TS103301v211-SREM.asn` como baseline executável, portanto não declara conformidade V2.3.1.

O fecho de SREM-02 comparou os módulos e dependências completos (SREM, DSRC, REGION, AddGrpC e CDD), verificou os hashes oficiais, gerou os bindings V2.3.1 com toolchain identificada (`asn1c-NOGIT-2026-12-22`, SHA-256 `5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96`), compilou 547 objetos gerados + 213 de skeleton sem warnings/erros e executou dois probes isolados. Resultados versionados em `scratch/docs/SREM/normative/evidence/`: `SREM_ASN1_V231_HASH=PASS`, `ASN1_AUDIT=PASS`, `SREM_REQUESTOR_DESCRIPTION_UPER=PASS` (7/7 vetores, incluindo `ocit` e `serviceProviderId`), `SREM_NEGATIVE_CONFORMANCE=PASS` (13 escalares inválidos rejeitados, cardinalidades regionais 1..4 e lista 1..32, controlo `CountryCode` de 10 bits), `SREM_PROBE_VALIDATION=PASS` e `SREM_NORMATIVE_PROBE_EVIDENCE=PASS`. Ficam documentados dois gaps de enumeração extensível r5 (`BatteryStatus_EXTENSION_4` e `PriorityRequestType_EXTENSION_4`) e a ausência de serialização de `serviceProviderId`/`ocit` no codec 26.02, apesar de o modelo neutro ter `SremServiceProvider` e o validador SSP comparar país/identificador quando presentes.

Decisão e evidência completas:
- `scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md`
- `scratch/docs/SREM/normative/V211_V231_COMPATIBILITY_REPORT.md`
- `scratch/docs/SREM/normative/evidence/` e manifestos SHA-256
- `scratch/vanetza_integration/srem/profile/srem_normative_profile.json`
- `scratch/test/Green/SREM/test_srem_normative_profile.py` (`SREM_NORMATIVE_PROFILE=PASS`, `SREM_ASN1_V231_HASH=PASS`)

Evidência consultada: [repositório ASN.1 ETSI TS 103 301](https://forge.etsi.org/rep/ITS/asn1/is_ts103301) e [documentação ETSI da alteração V2.3.1](https://forge.etsi.org/rep/ITS/asn1/is_ts103301/-/merge_requests/5/diffs). A adoção de V2.3.1 em produção continua a exigir novo prefixo compatível (ou bindings isolados aprovados), integração semântica de provider/ocit, resolução/verificação dos gaps de enum e regressão completa.
