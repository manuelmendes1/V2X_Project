---
title: "Etapa 12.2 — SSEM — Plano de Implementação e Validação"
status: "PROPOSED"
type: "FUNCTIONAL DEVELOPMENT AND VALIDATION PLAN"
date: 2026-12-27
project: "ns-3.47 + Vanetza + SUMO V2X Integration"
stage: "ETAPA 12.2"
scope: "SSEM — Signal Status Extended Message / Traffic Light Control Status Service"
normative_reference: "ETSI TS 103 301 V2.3.1 (2026-04)"
message_profile: "messageId=10; protocolVersion=2; ITS-AID=637; BTP destination port=2008; SSP=0x01"
baseline_commit: "b6a78d49351d0db6df5aa82a63dc5747626ad2fe"
baseline_branch: "feat/ssem-e2e-closeout-12-2-15-17-20261225"
baseline_worktree: "DIRTY — alterações SREM/SSEM e evidência; preservar todos os caminhos existentes"
upstream_vanetza_commit: "12eb84d6fac022d1b5d942bad08707a0c9a1291a"
upstream_vanetza_version: "26.09"
installed_vanetza_version: "26.02"
upstream_ssem_asn1_sha256: "802c6fe528fc9c64fb879d42da9427bf0a1c685f1a755ee2cdc255ede42f3b35"
previous_stage: "ETAPA 12.1 — SREM / contrato de correlação obrigatório"
next_stage: "ETAPA 12.3 — MAPEM, após fecho do contrato topológico"
related_plan:
  - "[[ETAPA_12_ROADMAP_V2X_RELEASE2]]"
  - "[[ETAPA_12_1_SREM_PLANO]]"
  - "[[ETAPA_10_CPM_PLANO]]"
  - "[[ETAPA_11_VAM_PLANO]]"
  - "[[ETAPA_9_SPATEM_PLANO]]"
related_state:
  - "[[CURRENT_STATE]]"
  - "[[DOCUMENT_STATUS]]"
---

> **Actualização 2026-12-14:** o gate 12.2.1 foi encerrado com desvio
> documentado em `ETAPA_12_2_NORMATIVE_BASELINE_DECISION.md`: o mantenedor
> aprovou usar o módulo ASN.1 SSEM instalado com Vanetza 26.02 (V2.1.1) como
> baseline de implementação. Não se alega conformidade com V2.3.1.

# Etapa 12.2 — SSEM — Plano de Implementação e Validação

> **Estado atual:** a implementação das tarefas técnicas descritas abaixo já existe nesta worktree. Este plano serve também como ledger de evidência; gates normativos e de compatibilidade ainda bloqueiam qualquer alegação de conformidade/global closeout, não apagam o estado de implementação já observado.

**Goal:** Implementar e validar um serviço SSEM funcional que receba pedidos SREM verificados, mantenha um registo correlacionável por interseção/requestor/requestId/requestSequence, aplique uma política TLS sintética determinística, produza estados SSEM por interseção, os codifique em UPER, assine com ITS-AID 637/SSP `0x01`, transporte por BTP 2008/GeoNetworking e entregue respostas verificadas ao requestor e a consumidores adjacentes.

**Architecture:** O SSEM usa o núcleo comum de `PacketContext`, BTP, GeoNetworking, segurança, logging e analyzer. Um modelo neutro separa o controlador e o codec; `SsemRequestRegistry` possui correlação, sequências e expiração; `SsemController` compõe respostas por interseção; adaptadores SREM, SPATEM/MAPEM e SUMO/TLS permanecem fora do codec. O primeiro percurso é Vehicle ITS-S → RSU/controlador sintético → Vehicle ITS-S através do canal ns-3, sem alterar semáforos reais.

**Tech Stack:** ns-3.47, C++17, Vanetza 26.02 instalado e upstream 26.09 auditado, ASN.1 C/UPER, ETSI ITS Security V3, BTP-B, GeoNetworking SHB, Python 3/unittest, SUMO/TraCI, `v2x_analyzer`.

**Spec:** `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md`; `scratch/docs/SREM/ETAPA_12_1_SREM_PLANO.md`; ETSI TS 103 301 V2.3.1, cláusulas 4.5, 4.6, 8.3, 8.4.1–8.4.3.2, Tabelas 18, 19 e 22 e Anexo A; ISO TS 19091 para a semântica DSRC importada, sujeita ao gate 12.2.1.

## Global Constraints

- A referência normativa é exclusivamente **ETSI TS 103 301 V2.3.1 (2026-04)**; `messageId=10`, `protocolVersion=2`, ITS-AID `637`, porta BTP `2008` e SSP de um octeto `0x01`.
- O ASN.1 upstream inspecionado é **TS 103 301 V2.1.1**; o hash local é `802c6fe528fc9c64fb879d42da9427bf0a1c685f1a755ee2cdc255ede42f3b35`. A compatibilidade com V2.3.1, o hash publicado e os imports CDD/DSRC só podem ser decididos no gate 12.2.1.
- Não misturar headers, bibliotecas, CDD ou tipos gerados de Vanetza 26.02 e 26.09; qualquer upgrade/backport usa prefixo isolado e regressão dupla.
- Baseline inicial histórico: `1266d8a264b3beb58c1854a54deca6d51d05309d`, branch `integration/v2x-f2c-pki-crl`. Estado observado em 2026-12-27: `origin/main` `b6a78d49351d0db6df5aa82a63dc5747626ad2fe` (árvore equivalente ao HEAD local `164f350`), branch `feat/ssem-e2e-closeout-12-2-15-17-20261225`, worktree com alterações SREM/SSEM, evidência e planos. Preservar todas as alterações existentes; não fazer stash, reset, clean ou alterações de `.gitignore`.
- A autorização desta conversa cobre implementação e documentação locais na branch atual. Para as alterações locais pendentes (SREM/SSEM, evidência e planos) não há autorização de criar branch, stage, commit ou push; a integração dos PRs #72–#74 é histórico publicado e não autoriza automaticamente novas publicações.
- O modelo de domínio, o controlador TLS, a fonte SUMO e o analyzer não podem depender de structs ASN.1, tipos Vanetza ou IDs TraCI usados como identidades ITS.
- Segurança é obrigatória desde o primeiro TX/RX: envelope V3, certificado/cadeia/CRL, AID 637 e SSP `0x01`. Não existe fallback para envelope legado, `DummySignService` ou `DummyVerifyService`.
- O pipeline de produção mantém um único executável `v2x_sumo`; testes e probes usam os mecanismos existentes em `scratch/test/Green/` e `scratch/test/Red/`, sem novos targets de diagnóstico no build de produção.
- Toda tarefa termina com teste RED observado, implementação mínima, teste GREEN, evidência e regressão focada. `PASS` exige comportamento observável, não apenas compilação ou round-trip.
- Evidência é separada em **source**, **build**, **runtime**, **security** e **regression**, com comando, código de saída, artefacto e critério verificado.
- Nenhum valor normativo desconhecido é adivinhado. As decisões em aberto são gates explícitos e bloqueiam a fase que delas depende.
- O primeiro baseline não controla semáforos reais, não infere prioridade de IDs SUMO e não apresenta `granted` como prova de que SPATEM mudou.

---

## 1. Objetivo e caso de uso inicial

A Etapa 12.2 introduz o **TLC Status Service** através de SSEM. O serviço responde a SREM, informa o requestor e participantes adjacentes sobre o estado do pedido e revisa essa resposta quando o pedido, a prioridade ou as condições do controlador mudam.

O primeiro percurso funcional é:

```text
SREM verificado e autorizado
    -> SsemSremAdapter
    -> SsemRequestRegistry
    -> política TLS sintética / snapshot SUMO controlado
    -> decisões neutras por interseção
    -> SsemMessage
    -> codec ASN.1 / UPER
    -> segurança V3: AID 637 + SSP 0x01
    -> BTP-B porta 2008
    -> GeoNetworking SHB
    -> acesso/canal ns-3
    -> GeoNetworking/BTP RX
    -> verificação criptográfica e SSP
    -> decode UPER
    -> validação semântica
    -> freshness/replay
    -> correlação SREM ou entrega informativa
    -> PacketContext/logs/analyzer
```

### 1.1 Casos de uso

| ID | Cenário | Perfil inicial | Resultado observável |
|---|---|---|---|
| UC-SSEM-01 | Autocarro pede prioridade | `publicTransport`, intersection 42, request 7, sequência SREM 5 | RSU regista o pedido e emite `processing` em menos de 100 ms de tempo simulado |
| UC-SSEM-02 | Pedido elegível é concedido | Sem conflito, mapa/lane conhecidos e política explícita | SSEM contém `granted`, duração limitada e `requestSequence=5` |
| UC-SSEM-03 | Atualização do mesmo pedido | Mesmo requestId, sequência SREM superior | Registry substitui a versão; sequência SSEM da interseção incrementa |
| UC-SSEM-04 | Pedido concorrente | Veículo de segurança pública chega durante grant de autocarro | Respostas são revistas de forma determinística; `processing` não é tratado como `granted` |
| UC-SSEM-05 | Rejeição sem mapa | Interseção ou lane não mapeados no perfil SUMO | Sem `granted`; rejeição ou espera diagnosticada, sem controle de semáforo |
| UC-SSEM-06 | Cancelamento SREM | `priorityCancellation`, mesmo requestId e sequência superior | Pedido removido; sem inventar estado SSEM `cancelled`; SSEM vazio suprimido |
| UC-SSEM-07 | Múltiplas interseções | Vários `SignalStatus` numa mensagem | Cada interseção tem sequência própria e o conjunto é validado atomicamente |
| UC-SSEM-08 | Fonte SUMO controlada | Snapshot TLS/link/fase e mapa explícito | A cena altera a decisão de forma reproduzível, sem IDs TraCI no PDU |
| UC-SSEM-09 | Recetor adjacente | Estação recebe status de outro requestor | Entrega informativa válida, sem mutar o lifecycle de um pedido local inexistente |

### 1.2 Fora do primeiro baseline

- controle real de semáforos ou chamadas TraCI que alterem fases;
- algoritmo normativo completo de prioridade/preempção além do perfil sintético aprovado;
- implementação SREM, MAPEM ou de um TCC de produção;
- comunicação indireta/celular e perfis geocast avançados;
- inferência de role, ETA, duração, lane ou necessidade de prioridade a partir de dados SUMO não validados;
- hardware ITS-G5/PC5, interoperabilidade OTA ou certificação ETSI;
- extensões regionais e containers opcionais não exigidos pelo perfil inicial.

Uma limitação do MVP não pode ser apresentada como conformidade integral do TLC.

---

## 2. Referência normativa e matriz de decisões

### 2.1 Cláusulas usadas

| Cláusula | Conteúdo aplicado |
|---|---|
| TS 103 301 V2.3.1, 4.5 | Mensagens Facilities usam unaligned PER/UPER |
| 4.6 | `protocolVersion` é independente por mensagem; SSEM usa o cabeçalho ITS |
| 8.3 | SREM e SSEM são definidos no Anexo A; ambos usam `protocolVersion=2` |
| 8.4.1 | O request identification é usado em SREM e SSEM; sequência identifica a sequência de pedidos |
| 8.4.2 | SSEM responde a SREM, pode ser repetido e termina por pedido da aplicação ou expiração do conteúdo |
| 8.4.3.1 | SSEM é enviado como resposta a SREM; ambos podem usar comunicação direta ou indireta |
| 8.4.3.2, Tabela 18 | Porta 2008, perfil direto, integridade, não repúdio, autenticação de origem e resposta em menos de 100 ms |
| Tabela 19 | Validade de autorização e gestão de identidade/pseudónimo do serviço TLC |
| Tabela 22 | SSP SSEM tem apenas o octeto 0, versão `1` |
| Anexo A | Módulos SREM/SSEM e hashes da release publicada |

### 2.2 Matriz normativa

| Elemento | Valor adotado | Fonte | Estado |
|---|---|---|---|
| Mensagem | SSEM — Signal Status Extended Message | TS 103 301 V2.3.1, 8.3 | CONFIRMED |
| `messageId` | `10` | Roadmap Release 2, linha 238; `TS103301v211-SSEM.asn:31-37` | CONFIRMED |
| `protocolVersion` | `2` | TS 103 301 V2.3.1, 8.3; `TS103301v211-SSEM.asn:31-34` | CONFIRMED |
| ITS-AID | `637` (`TLC_S`) | Roadmap Release 2, linha 238; `vanetza/common/its_aid.hpp:25` | CONFIRMED |
| BTP destination port | `2008` | TS 103 301 V2.3.1, Tabela 18; `vanetza/btp/ports.hpp:24` | CONFIRMED |
| BTP header | Type B | Perfil do adaptador comum do projeto | PROPOSTED — confirmar no gate 12.2.8 |
| GeoNetworking | SHB no baseline direto | `scratch/vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.cc:482-490`; perfil broadcast do projeto | PROPOSED — gate 12.2.8 |
| Destino | Broadcast quando MDA está no alcance; geocast quando não está | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED; apenas SHB no MVP |
| Domínio/distância | `site-local`; raio geocast default 400 m | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED; geocast fora do MVP |
| Repetição | Dependente do conteúdo e da implementação | TS 103 301 V2.3.1, 8.4.2 | CONFIRMED; política numérica no gate 12.2.5 |
| Latência de resposta | Menos de 100 ms no perfil direto | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED; medição no gate 12.2.5 |
| Segurança | Integridade, não repúdio e autenticação de origem | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED |
| Confidencialidade | Não exigida no perfil direto | TS 103 301 V2.3.1, Tabela 18 | CONFIRMED |
| SSP SSEM | Um octeto, versão `1`, sem outros campos | TS 103 301 V2.3.1, Tabela 22 | CONFIRMED |
| `ssm.sequenceNumber` | `MsgCount` 0–127, opcional no ASN.1 | `SignalStatusMessage.h:31-35`; `MsgCount.c:22-32` | CONFIRMED; perfil de produção exige-o |
| `SignalStatus.sequenceNumber` | `MsgCount` 0–127, obrigatório | `SignalStatus.h:29-33`; `priority_functions.hpp:73-81` | CONFIRMED |
| `requester.sequenceNumber` | Eco do `sequenceNumber` SREM, 0–127 | `priority_functions.hpp:83-93`; `srem_ssem.cpp:210` | CONFIRMED |
| `requestId` | 0–255 | `srem_ssem.cpp:206` | CONFIRMED |
| `intersectionId` | 0–65535 | `srem_ssem.cpp:207` | CONFIRMED |
| Lane de entrada/saída | 0–255 no perfil `lane` | `srem_ssem.cpp:208` | CONFIRMED |
| Lista de interseções | `SignalStatusList` 1–32 | `srem_ssem.cpp:257-269` | CONFIRMED |
| Lista de respostas por interseção | `SignalStatusPackageList` 1–32 | `srem_ssem.cpp:271-279` | CONFIRMED |
| Timestamp SSEM | `minuteOfTheYear` opcional + `second` obrigatório | `SignalStatusMessage.h:31-35` | CONFIRMED; perfil de produção exige minuto |
| Requester | Opcional no ASN.1; resposta correlacionável exige `stationID` | `SignalStatusPackage.h:32-40` | CONFIRMED; perfil de produção exige-o |
| `PrioritizationResponseStatus` | `unknown=0` … `reserviceLocked=7`; enum extensível | `PrioritizationResponseStatus.h:22-34` | CONFIRMED no upstream V2.1.1; semântica no gate 12.2.1 |
| Duração | `DSecond`, 0–65535 ms | `srem_ssem.cpp:212` | CONFIRMED |
| Cancelamento | Não existe estado SSEM `cancelled` | `PrioritizationResponseStatus.h:22-34` | CONFIRMED; contrato no gate 12.2.13 |

### 2.3 Os três sequências SSEM que não podem ser confundidos

| Campo | Autoridade | Incrementa quando | Uso no replay/correlação |
|---|---|---|---|
| `ssm.sequenceNumber` | Serviço SSEM por estação emissora | O conteúdo semântico da mensagem muda | Ordem da mensagem no recetor |
| `SignalStatus.sequenceNumber` | Controlador por interseção | Qualquer resposta dessa interseção muda | Ordem/freshness por interseção |
| `requester.sequenceNumber` | Pedido SREM original | O pedido SREM muda | Correlação exata com o pedido; nunca é incrementado pelo SSEM |

Repetições sem mudança mantêm as sequências SSEM. O wrap `127 → 0` é válido e usa aritmética serial módulo 128, com meio-intervalo 64, decisão de projeto a validar no gate 12.2.5.

### 2.4 Estados `PrioritizationResponseStatus`

Os valores numéricos vêm do schema upstream V2.1.1. O tratamento abaixo é a política de projeto proposta; a semântica normativa DSRC e as transições permitidas têm de ser fechadas em **G-12.2-STATES** antes de o controlador emitir estados automaticamente.

| Valor | Enum upstream | Tratamento inicial proposto | Efeito no lifecycle local |
|---:|---|---|---|
| 0 | `unknown` | O codec preserva o valor; o validador semântico rejeita-o no perfil inicial | Sem entrega |
| 1 | `requested` | Pedido reconhecido/registado | Pending |
| 2 | `processing` | Pedido está a ser tratado; não significa concessão | Pending |
| 3 | `watchOtherTraffic` | Espera determinística por outro tráfego | Pending |
| 4 | `granted` | Prioridade autorizada pela política; não prova mudança de SPATEM | Granted |
| 5 | `rejected` | Pedido recusado na versão corrente | Terminal para a versão |
| 6 | `maxPresence` | Limite de presença/serviço atingido | Terminal para a versão |
| 7 | `reserviceLocked` | Recurso/serviço bloqueado para a versão corrente | Terminal para a versão |
| >7 | Extensão | Rejeitado pelo perfil inicial com `unsupported_ssem_status` | Sem entrega |

`Cancelled` e `Completed` são estados locais do registry, não valores do enum SSEM.

### 2.5 SSP e segurança RSU

A Tabela 22 define apenas:

```text
octeto 0 = 0x01
```

Não existem bits de conteúdo, role ou provedor no SSP SSEM. A autorização de conteúdo é portanto uma política do controlador: identidade do emissor, mapeamento estação RSU ↔ interseção e coerência do pedido. A assinatura e o SSP não substituem essa validação.

O vetor mínimo positivo é `01`. Vetores negativos obrigatórios são `00`, `02`, `0100`, um SSP ausente e um SSP de SREM versão 3. A credencial RSU tem de autorizar AID 637 e ser validada com cadeia, trust, issuer, validade e CRL.

### 2.6 Gates explícitos

| Gate | Questão a fechar | Evidência exigida | Bloqueia |
|---|---|---|---|
| G-12.2-BASELINE | Qual é o estado reproduzível antes da implementação? | HEAD, branch, status, build e regressões atuais | Todas as tarefas |
| G-12.2-NORM | O módulo V2.1.1 é compatível com TS 103 301 V2.3.1? | Hash publicado do Anexo A, diff campo a campo, imports CDD/DSRC e probe UPER | Modelo/codec dependentes de schema |
| G-12.2-VANETZA | Usar 26.09 isolado, backport seletivo ou perfil 26.02? | Build/link nos dois prefixos e regressão CAM/DENM/SPATEM/CPM/VAM | Codec e segurança finais |
| G-12.2-SREM | O contrato SREM está implementado e verificável? | `SremMessage`, `SremReceiveMetadata`, `ISremRequestConsumer` e teste SREM→SSEM | Registry e E2E; codec isolado pode avançar |
| G-12.2-STATES | Qual é a semântica ISO TS 19091 de cada estado? | Tabela de transições, condições e ausência de `cancelled` | Política automática do controlador |
| G-12.2-TIMING | Quais são retry, TTL, freshness, replay, grant e seleção? | Política injetada, limite normativo <100 ms e medição runtime | Lifecycle e E2E |
| G-12.2-LIMITS | Que cardinalidade cabe no perfil BTP/GN? | Tamanho 1×1, 32×1, 1×32 e 32×32; seleção sem truncagem silenciosa | Geração de mensagens grandes |
| G-12.2-PKI | Que credenciais RSU AID 637/SSP `0x01` estão disponíveis? | Manifesto, cadeia, CRL, relógio e rotação de identidade | Segurança de produção |
| G-12.2-GN | BTP-B/SHB, lifetime, traffic class e destino estão corretos? | Pedido TX efetivo e restrições do adapter | Transporte runtime |
| G-12.2-MAP | TLS/link/lane/intersection/signal group estão mapeados? | Mapa explícito de par de lanes→link SUMO; o mapper do projeto declara `signalGroup = linkIndex`; grupo observado tem de existir no SPATEM | Concessão automática em SUMO |
| G-12.2-CANCEL | Como responder a cancellation sem enum próprio? | Teste de remoção, revisão das restantes respostas e supressão de SSEM vazio | Correlação SREM/SSEM |

---

## 3. Estado atual e evidência source

### 3.1 Baseline reproduzível

Comandos executados apenas para leitura durante a escrita deste plano:

```bash
git -C /home/mmendes/final/ns-3.47 rev-parse HEAD
git -C /home/mmendes/final/ns-3.47 status --short --branch
git -C /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream rev-parse HEAD
sha256sum /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/asn1/TS103301v211-SSEM.asn
git -C /home/mmendes/final/ns-3.47 diff --check
```

Snapshot histórico observado (2026-11-29; o baseline operacional atual está no cabeçalho):

```text
HEAD local:      1266d8a264b3beb58c1854a54deca6d51d05309d
branch local:    integration/v2x-f2c-pki-crl
upstream HEAD:   12eb84d6fac022d1b5d942bad08707a0c9a1291a
SSEM ASN.1 SHA:  802c6fe528fc9c64fb879d42da9427bf0a1c685f1a755ee2cdc255ede42f3b35
diff --check:    exit 0
```

O worktree contém cinco ficheiros modificados e dois ficheiros não rastreados em `scratch/test/Red/Security/`, além das alterações CPM/PKI já identificadas no plano SREM. Estes são trabalho externo e não podem ser removidos ou sobrepostos.

### 3.2 Capacidades confirmadas e lacunas

Todos os caminhos de projeto são relativos a `/home/mmendes/final/ns-3.47`; os caminhos `vanetza-upstream/` são relativos a `/home/mmendes/Documents/Qoder/2026-11-29/e471f35c`.

| Área | Evidência atual | Conclusão |
|---|---|---|
| Módulo SSEM upstream | `vanetza-upstream/asn1/TS103301v211-SSEM.asn:24-38` | `header ItsPduHeader` + `ssm SignalStatusMessage`; V2.1.1 |
| Codec SSEM instalado | `/home/mmendes/opt/vanetza-cpm-gcc11/include/vanetza/asn1/ssem.hpp:13-18` | Wrapper UPER existe; não prova serviço |
| Builders upstream | `vanetza-upstream/vanetza/facilities/priority_functions.hpp:66-101` | Constroem timestamp/status/resposta; não gerem header nem lifecycle |
| Limitação dos builders | `vanetza-upstream/docs/recipes/srem-ssem.md:5-11` | `processing` não é `granted`; helpers não são state machine |
| Testes upstream | `vanetza-upstream/vanetza/asn1/tests/srem_ssem.cpp:157-293` | Round-trip, limites, cardinalidade e truncagem são referência |
| Estrutura SSEM | `SignalStatusMessage.h:30-49`; `SignalStatus.h:29-47`; `SignalStatusPackage.h:32-54` | Timestamp, sequências, listas e requester opcional conhecidos |
| Enum de estados | `PrioritizationResponseStatus.h:22-34` | Valores 0–7 e enum extensível |
| Porta/AID | `vanetza-upstream/vanetza/btp/ports.hpp:23-24`; `vanetza-upstream/vanetza/common/its_aid.hpp:24-25` | 2007/2008 e 140/637 conhecidos |
| Módulo local SSEM | Nenhum ficheiro em `scratch/vanetza_integration/ssem/` na auditoria | Serviço, registry, codec de aplicação e RX ausentes |
| Módulo local SREM | Nenhum ficheiro em `scratch/vanetza_integration/srem/` na auditoria | Contrato 12.1 continua proposto; E2E bloqueado |
| PayloadType | `scratch/vanetza_integration/context/packet/packet_types.h:11-42` | SSEM ainda não existe |
| PacketContext | `scratch/vanetza_integration/context/packet/packet_context.h:45-169` | Contexto físico, BTP, AID e verificação reutilizáveis |
| Registry BTP | `scratch/vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.cc:100-123,505-528` | Dispatch por porta reutilizável |
| Runtime RX | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:488-567,577-651,660-662` | Handlers CPM/SPATEM/VAM; não há 2008 |
| Segurança V3 | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h:8-30` | Só AIDs 36, 37, 137 e 639 |
| Fail-closed | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc:157-193` | Padrão correto a preservar |
| RSU SPATEM | `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc:43-209,228-271` | ManualRuntime, PKI, GN estrito, DCC e gateway são referência |
| RX SPATEM | `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc:81-180,205-283,389-441` | Ordem verify/decode/semântica/freshness/replay/entrega |
| Replay SPATEM | `scratch/vanetza_integration/spatem/replay/spatem_replay_protection.cc:62-163,165-228` | Validação atómica antes de alterar estado |
| Modelo SPATEM | `scratch/vanetza_integration/spatem/types/spatem_input.h:45-65` | Region/intersection/revision/movements disponíveis |
| Fonte TLS SUMO | `scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_publisher.py:59-98` | Publica `SUMO_TLS`; não publica intenção SSEM nem mapa de lanes |
| CMake | `scratch/CMakeLists.txt:286-313,343-362,374-401,437-480` | Objetos por protocolo e único executável de produção |
| Test runner | `scratch/test/run_tests.py:14-27,41-78` | Descoberta Green/Red e exclusão de evidência |

### 3.3 Lacunas que o plano fecha

1. não existe modelo neutro SSEM;
2. não existe registry de pedidos SREM por interseção/requestor/requestId;
3. não existe distinção explícita entre as três sequências;
4. não existe codec de aplicação SSEM no projeto;
5. não existe `PayloadType::SSEM`, handler 2008 ou perfil de transporte;
6. não existe signer/verifier V3 para AID 637;
7. não existe validação do SSP `0x01`;
8. não existe política de freshness/replay específica;
9. não existe controlador TLS sintético ou adaptador SUMO;
10. não existe correlação runtime SREM→SSEM nem coerência SPATEM/MAPEM;
11. não existem métricas/analyzer SSEM;
12. não existe E2E que demonstre o serviço, para além do codec upstream.

### 3.4 Actualização 2026-12-25 — Robustez, regressão e closeout

A tarefa 12.2.17 foi executada após o build de produção limpo:

- matriz negativa em `scratch/test/Red/SSEM/test_ssem_robustness_matrix.py`:
  16 categorias (`header`, `cardinality`, `ids`, `lanes`, `time`,
  `duration`, `enum`, `ssp`, `certificate`, `signature`, `crl`, `replay`,
  `stale`, `cancel`, `concurrency`, `multi_intersection_atomic`) e
  verificações diretas C++ compiladas com `g++-11` para modelo, SSP,
  replay atómico e consistência; marcadores
  `SSEM_ROBUSTNESS_CATEGORIES=16`, `SSEM_ROBUSTNESS_MATRIX=PASS` e
  `SSEM_ROBUSTNESS_DIRECT=PASS`;
- build de produção limpo
  (`cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2`):
  PASS, 1177/1177 passos, 55 s, após rebuild de `v2x_test_pki_issuer`
  (exit 0, 1 s);
- suite completa (`python3 scratch/test/run_tests.py --suite all`) com o
  fixture externo V3 CRL provisionado localmente via `v2x_test_pki_issuer` e
  `scratch/test/Red/Security/generate_v3_crl_live.py`: PASS, 680 executados,
  0 falhas, 0 erros, 855 s, incluindo
  `EXTERNAL_CRL_RUNTIME_ACCEPTANCE=PASS`;
- analyzer com pytest (`PYTHONPATH=scratch`, venv `v2x-analyzer-venv`):
  34 passed in 0.46 s;
- focos runtime: `Red/SSEM/test_ssem_synthetic_e2e.py` PASS (1 executado;
  `SSEM_SYNTHETIC_E2E=PASS`) e `Red/SSEM/test_ssem_sumo_e2e.py` PASS
  (3 executados; `SSEM_SUMO_E2E_CASES=28`, `SSEM_SUMO_E2E_PASSED=28`,
  `SSEM_SUMO_E2E_FAILED=0`, `SSEM_SUMO_E2E=PASS`);
- `git diff --check` limpo; sem alterações não relacionadas no worktree.

Evidência persistida em `scratch/test/Green/SSEM/evidence/`:
`source.md` (âmbito, decisão normativa e limites), `build.log` (log completo
do build limpo), `runtime.log` (consolidação dos runs 12.2.15 e 12.2.16),
`security.log` (AID 637, SSP `01`, BTP 2008/SHB e verificação criptográfica),
`regression.log` (comandos, códigos de saída, durações e marcadores) e
`SHA256SUMS.txt` (109 ficheiros de evidência, implementação e testes
verificados com `sha256sum -c`).

**Matriz de aceitação — fecho 12.2.17:**

| ID | Critério | Resultado | Evidência |
|---|---|---|---|
| SSEM-36 | Robustez | PASS | 16 categorias e verificações diretas C++; `SSEM_ROBUSTNESS_MATRIX=PASS`, `SSEM_ROBUSTNESS_DIRECT=PASS` |
| SSEM-37 | Regressão global | PARTIAL | 686 testes descobertos; zero falhas de teste, um erro de `setUpClass` na classe de CRL por ambiente; a classe passou isoladamente com fixtures temporárias. Não declarar suite integral PASS. |
| SSEM-38 | Build produção | PASS | Build limpo anterior 1177/1177; build incremental após fixes SREM compilou e ligou o alvo `ns3.47-v2x_sumo-default` (3/3 passos) |
| SSEM-39 | Evidência | PASS | source/build/runtime/security/regression + hashes SSEM atualizados; `git diff --check` limpo |
| SSEM-40 | DONE | NOT ACCEPTED — gates globais abertos | E2E SUMO/SPATEM fechado no mapper atual; G-12.2-NORM e G-12.2-VANETZA continuam abertos e a suite global teve erro de setup ambiental |

**Estado do plano:** os closeouts técnicos SSEM (incluindo E2E sintético,
SUMO controlado e coerência com o mapper SPATEM) estão aprovados no âmbito
descrito. A suite global atual tem um erro de setup ambiental de CRL, e os
gates G-12.2-NORM e G-12.2-VANETZA permanecem abertos; por isso, SSEM-40 não
está aceite como DONE global. A validação permanece sintética/SUMO controlado,
sem controlo real de semáforos, interoperabilidade OTA ou certificação ETSI.
A baseline ASN.1 V2.1.1 não constitui declaração de conformidade com TS 103
301 V2.3.1.

### 3.5 Atualização 2026-12-26 — achado de revisão SUMO/SPATEM

A revisão do PR #73 identificou uma lacuna entre o mapa usado pelo teste
controlado e o identificador emitido pelo caminho SPATEM do repositório:

- `SumoTrafficLightMapper::Map()` preenche `SpatemMovement.signalGroup` com
  `SumoTrafficLightState.linkIndex`;
- `scratch/test/fixtures/SSEM/ssem_sumo_scenario.json` configura os lanes 2 e
  10 com os grupos 17 e 23, respetivamente, para `linkIndex` 2;
- `SsemSumoController::MovementPermits()` compara igualdade exata entre o
  grupo do profile e `SsemTrafficSnapshot.movements[].signalGroup`;
- o harness SUMO constrói snapshots de grupos 17/23 e, por isso, não demonstra
  que esses grupos chegam através do mapper SPATEM atual.

Consequência observada inicialmente: os resultados de `SSEM_SUMO_E2E=PASS`
validavam o harness, mas não provavam compatibilidade com snapshots produzidos
pelo caminho SPATEM. A lacuna foi corrigida no profile v2 e confirmada pelo
teste integrado descrito abaixo; o registo histórico desta revisão não deve
ser usado como estado atual do gate:

1. usar o par explícito inbound/outbound para resolver o movimento SUMO;
2. obter o `signalGroup` do movimento através do contrato do mapper SPATEM
   (`signalGroup = linkIndex` nesta implementação); e
3. testar o sinal produzido pelo mapper contra o mapa e a decisão do SSEM.

Não atribuir grupos a lanes individuais: uma lane não identifica por si só
um movimento controlado. O profile agora resolve o par de lanes para o link
SUMO e o grupo usado na decisão é o `linkIndex`, que o mapper SPATEM realmente
emite. A integração só fecha com um teste que passa pelo mapper real e mostra
que o snapshot resultante usa esse mesmo grupo.

Na mesma revisão foram corrigidos dois problemas locais nos PRs #73/#74:
`RolePriorityRank()` limita o índice antes de o converter para `uint8_t`, e
os harnesses E2E verificam o executável depois de o comando Ninja poder
criá-lo. Em 2026-12-26, a validação desta baseline passou:

- `Green/SSEM/test_ssem_sumo_controller.py`: 45/45 verificações C++ e os dois
  casos Python; inclui um profile com 257 papéis e confirma rank 255;
- `Red/SSEM/test_ssem_synthetic_e2e.py`: 1/1, build/link do harness e
  `SSEM_SYNTHETIC_E2E=PASS`;
- `Red/SSEM/test_ssem_sumo_e2e.py`: 3/3, 28/28 casos do cenário e
  `SSEM_SUMO_E2E=PASS`.

Estes resultados verificam os dois fixes locais e os contratos já testados.
O fixture foi atualizado para o grupo produzido pelo mapper. O controlador
Green passou 45/45, a consistência SPATEM 22/22 e o E2E SUMO 28/28; o E2E
agora compara o `signalGroup` real do mapper com o profile e alimenta a decisão
com o snapshot desse movimento. A evidência anterior permanece histórica e
deve ser acompanhada pelo addendum atualizado no runtime log e por hashes
refrescados.

**Estado revisto:** a lacuna SUMO/SPATEM foi fechada para o contrato atual do
repositório. O profile/controller usa par de lanes→linkIndex; o E2E passa pelo
`SumoTrafficLightMapper::Map()`, compara o grupo emitido ao grupo resolvido e
concede apenas quando esse movimento está permissivo. A consistência SSEM ↔
SPATEM usa o mesmo mapeamento e exige que o grupo exista na interseção.
`SSEM-31` passa no âmbito SUMO controlado. A matriz atualizada em 2026-12-27
regista separadamente a suite global (um erro de setup CRL) e os gates
normativo/Vanetza ainda abertos; a evidência de build limpo 1177/1177 já
existe.

### 3.6 Atualização 2026-12-27 — correção e revalidação

O profile SUMO subiu de versão 1 para 2 porque o contrato de topologia mudou:
as lanes declaram só a função de acesso; `links` declara o par inbound/outbound
e esse link é resolvido ao `signalGroup` emitido pelo mapper. O parser rejeita
profiles v1 e o campo obsoleto `signal_group` dentro de uma lane, e rejeita
pares de lanes duplicados que tornariam a resolução ambígua.

Validação nesta worktree:

| Comando | Resultado |
|---|---|
| `python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sumo_controller.py` | PASS, 47/47 verificações C++ + 2 testes Python |
| `python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_spatem_consistency.py` | PASS, 22/22 verificações |
| `python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py` | PASS, 3/3 testes Python e 28/28 casos; mapper real, build/link E2E |
| `python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_robustness_matrix.py` | PASS, 16 categorias e matriz negativa direta |

O E2E confirma `SumoTrafficLightMapper::Map(linkIndex=2) → signalGroup=2`,
alimenta o controlador com esse snapshot e verifica grant no movimento
permissivo, bloqueio no movimento parado, freshness, revisão, lanes e
identidade. A matriz `scratch/test/Green/SSEM/evidence/runtime.log` conserva
os resultados anteriores como histórico e acrescenta os resultados atuais.
Esta revalidação de 2026-12-27 foi focada nos testes acima; não repetiu o build limpo 1177/1177 nem a suite global, cujo estado atual é PARTIAL por um erro de setup CRL ambiental (686 testes descobertos, zero falhas de teste; a classe de CRL passa isoladamente com fixtures temporárias).

---

## 4. Arquitetura SSEM

### 4.1 Fronteiras

```text
SremMessage verificado
        |
        v
SsemSremAdapter --------------------------+
        |                                |
        v                                |
SsemRequestRegistry <---- Tick/expire    |
        |                                |
        v                                |
SsemController <---- ISsemDecisionPolicy  |
        |             ^                   |
        |             |                   |
        |     SsemSyntheticController     |
        |     SsemSumoController          |
        |                                |
+-------+--------------------+-----------+
|                                |
v                                v
SsemMessage                  SsemConsistencyReport
|                                |
v                                v
VanetzaSsemCodec              diagnóstico/analyzer
|
v
V2xV3SignDispatcher (AID 637/SSP 0x01)
|
v
SsemTransportGateway (2008/SHB)
|
v
BTP / GeoNetworking / ns-3
|
v
handler BTP 2008 / SsemRxPipeline
|
+--> verify --> decode --> SSP --> semântica
+--> freshness --> replay --> correlação/entrega
|
v
ISsemStatusConsumer / SremRequestManager / analyzer
```

O codec não conhece timers. O registry não assina. O controlador não conhece BTP. A segurança não decide se um pedido deve ser concedido. O analyzer não cria identidades.

### 4.2 Responsabilidades

| Componente | Responsabilidade | Não faz |
|---|---|---|
| `SsemSremAdapter` | Converter SREM verificado em comandos neutros | Assinar, transportar ou decidir prioridade |
| `SsemRequestRegistry` | Chave, versão, sequência, duplicados, update, cancel e expiração | Serializar ou conceder prioridade |
| `SsemController` | Agregar respostas por interseção e compor mensagens | Conhecer structs ASN.1 |
| `ISsemDecisionPolicy` | Decidir estados e durações a partir de snapshots | Alterar semáforos reais |
| `SsemSyntheticController` | Política determinística de teste/produção sintética | Alegar conformidade de um TCC real |
| `SsemSumoController` | Aplicar mapa explícito a snapshot TLS/SPATEM | Inferir IDs ou prioridade de TraCI |
| `VanetzaSsemCodec` | Converter modelo ↔ ASN.1 e UPER | Criar política de prioridade |
| `SsemSspValidator` | Exigir SSP exato `0x01` | Substituir verificação criptográfica |
| `SsemTransportGateway` | Compor `BtpTxRequest` 2008/AID637/SHB | Conhecer campos SSEM |
| `SsemRxPipeline` | Ordenar verify/decode/validação/replay/entrega | Aceitar mensagem não verificada |
| `SsemReplayProtection` | Duplicado, ordem, conflito e wrap | Usar `packetId` como chave semântica |
| `SsemSpatemConsistency` | Diagnosticar interseção, tempo, revisão e mapa | Tratar lane como signal group |
| `ISsemStatusConsumer` | Receber respostas válidas | Controlar semáforo real |

### 4.3 Separação de identidades

| Identificador | Autoridade | Uso proibido |
|---|---|---|
| `stationId` SSEM | Identidade ITS da RSU/controlador | Copiar de TraCI, MAC ou GN_ADDR |
| GN_ADDR | Rede GeoNetworking | Usar como station ID SSEM |
| MAC | Camada de acesso | Usar como identidade semântica |
| `packetId` | `PacketContext` | Usar como requestId ou chave de replay |
| `requestId` | SREM do requestor | Reutilizar como sequência SSEM |
| `requester.sequenceNumber` | SREM original | Incrementar no SSEM |
| `ssm.sequenceNumber` | Serviço SSEM | Confundir com sequência da interseção |
| `SignalStatus.sequenceNumber` | Controlador por interseção | Usar como sequência do pedido |
| `intersectionId`/`region` | Mapa de interseções | Confundir com `tlsId` sem mapa |
| `laneId` | Mapa lane ↔ acesso | Confundir com `linkIndex` ou `signalGroup` |
| TraCI vehicle/TLS/link | Fonte SUMO | Entrar diretamente no PDU |

### 4.4 Modelo neutro proposto

```cpp
namespace ns3 {

enum class SsemResponseStatus : std::uint8_t {
    Unknown = 0,
    Requested = 1,
    Processing = 2,
    WatchOtherTraffic = 3,
    Granted = 4,
    Rejected = 5,
    MaxPresence = 6,
    ReserviceLocked = 7
};

struct SsemUtcTime {
    std::uint32_t minuteOfYear{0};
    std::uint16_t dSecond{0};
};

struct SsemIntersectionReference {
    std::optional<std::uint16_t> region;
    std::uint16_t id{0};
};

struct SsemLaneAccess {
    std::uint8_t lane{0};
};

struct SsemRequesterResponse {
    std::uint32_t stationId{0};
    std::uint8_t requestId{0};
    std::uint8_t requestSequence{0};
    std::uint16_t role{0};
    SsemLaneAccess inbound;
    std::optional<SsemLaneAccess> outbound;
};

struct SsemStatusPackage {
    SsemRequesterResponse requester;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
    std::optional<SsemUtcTime> responseTime;
    std::optional<std::uint16_t> durationMs;
};

struct SsemIntersectionStatus {
    SsemIntersectionReference intersection;
    std::uint8_t sequenceNumber{0};
    std::vector<SsemStatusPackage> responses;
};

struct SsemMessage {
    std::uint32_t stationId{0};
    SsemUtcTime timestamp;
    std::uint8_t sequenceNumber{0};
    std::vector<SsemIntersectionStatus> intersections;
};

struct SsemReceiveMetadata {
    std::uint64_t receivedAtSimUs{0};
    std::uint32_t senderStationId{0};
    std::uint32_t senderNodeId{0};
};

enum class SsemRequestAction : std::uint8_t {
    New,
    Update,
    Cancellation
};

struct SsemRequestKey {
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
    std::uint32_t requesterStationId{0};
    std::uint8_t requestId{0};
};

struct SsemRequestCommand {
    SsemRequestKey key;
    SsemRequestAction action{SsemRequestAction::New};
    std::uint8_t requestSequence{0};
    std::uint16_t role{0};
    SsemLaneAccess inbound;
    std::optional<SsemLaneAccess> outbound;
    std::optional<SsemUtcTime> estimatedArrival;
    std::optional<std::uint16_t> requestedDurationMs;
    SsemUtcTime requestTimestamp;
    std::string requesterCertificateIdHex;
};

struct SsemRequestRecord {
    SsemRequestCommand command;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
    std::uint64_t lastChangedAtSimUs{0};
    std::uint64_t lastSeenAtSimUs{0};
};

struct SsemRegistryVerdict {
    bool accepted{false};
    bool changed{false};
    std::string reason;
};

struct SsemResponseDecision {
    SsemRequestKey key;
    SsemResponseStatus status{SsemResponseStatus::Unknown};
    std::optional<std::uint16_t> durationMs;
    std::optional<SsemUtcTime> responseTime;
};

struct SsemMovementSnapshot {
    std::uint8_t signalGroup{0};
    std::uint16_t movementState{0};
};

struct SsemTrafficSnapshot {
    SsemIntersectionReference intersection;
    std::optional<std::uint8_t> mapRevision;
    SsemUtcTime observedAt;
    std::vector<SsemMovementSnapshot> movements;
};

struct SsemPolicyDecision {
    std::vector<SsemResponseDecision> responses;
    std::string reason;
};

struct SsemTimingPolicy {
    std::chrono::milliseconds initialResponseDelay{0};
    std::chrono::milliseconds repeatInterval{0};
    std::chrono::milliseconds requestTtl{0};
    std::chrono::milliseconds contentTtl{0};
    std::chrono::milliseconds decisionTimeout{0};
    std::chrono::milliseconds grantDuration{0};
    std::uint32_t maximumAgeMs{0};
    std::uint32_t maximumFutureSkewMs{0};
    std::uint32_t replayWindowMs{0};
    std::uint8_t maximumIntersections{0};
    std::uint8_t maximumResponsesPerIntersection{0};
};

struct SsemCodecResult {
    bool success{false};
    std::vector<std::uint8_t> bytes;
    std::optional<SsemMessage> message;
    std::string error;
};

struct SsemSspVerdict {
    bool allowed{false};
    std::string reason;
};

struct SsemReplayKey {
    std::string certificateIdHex;
    std::uint32_t senderStationId{0};
    std::optional<std::uint16_t> region;
    std::uint16_t intersectionId{0};
};

bool operator==(const SsemReplayKey& left, const SsemReplayKey& right);

struct SsemReplayKeyHash {
    std::size_t operator()(const SsemReplayKey& key) const noexcept;
};

struct SsemMessageReplayKey {
    std::string certificateIdHex;
    std::uint32_t senderStationId{0};
};

bool operator==(const SsemMessageReplayKey& left,
                const SsemMessageReplayKey& right);

struct SsemMessageReplayKeyHash {
    std::size_t operator()(const SsemMessageReplayKey& key) const noexcept;
};

struct SsemReplayEntry {
    bool hasSequence{false};
    std::uint8_t sequence{0};
    std::vector<std::uint64_t> fingerprints;
};

struct SsemReplayContext {
    std::unordered_map<SsemMessageReplayKey, SsemReplayEntry,
                       SsemMessageReplayKeyHash> messages;
    std::unordered_map<SsemReplayKey, SsemReplayEntry,
                       SsemReplayKeyHash> intersections;
};

struct SsemGenerationDecision {
    enum class Action { Send, Suppress };
    Action action{Action::Suppress};
    std::optional<SsemMessage> message;
    std::string reason;
};

struct SsemCorrelationResult {
    bool matched{false};
    bool terminal{false};
    std::string reason;
};

struct SsemConsistencyReport {
    bool intersectionKnown{false};
    bool timingFresh{false};
    bool laneMappingKnown{false};
    bool mapRevisionConsistent{false};
    std::vector<std::string> warnings;
};

class ISsemRequestRegistry {
public:
    virtual ~ISsemRequestRegistry() = default;
    virtual SsemRegistryVerdict Upsert(const SsemRequestCommand& command,
                                       const SsemReceiveMetadata& metadata) = 0;
    virtual std::vector<SsemRequestRecord> Snapshot() const = 0;
    virtual void Tick(const std::chrono::microseconds& now) = 0;
};

class ISsemDecisionPolicy {
public:
    virtual ~ISsemDecisionPolicy() = default;
    virtual SsemPolicyDecision Decide(
        const SsemTrafficSnapshot& snapshot,
        const std::vector<SsemRequestRecord>& requests,
        const SsemTimingPolicy& timing) = 0;
};

class SsemController {
public:
    SsemController(SsemRequestRegistry& registry,
                   ISsemDecisionPolicy& policy,
                   SsemTimingPolicy timing,
                   std::uint32_t stationId);
    SsemGenerationDecision Poll(const std::chrono::microseconds& now);
    void Tick(const std::chrono::microseconds& now);
};

class VanetzaSsemCodec {
public:
    static SsemCodecResult Encode(const SsemMessage& message);
    static SsemCodecResult Decode(const std::vector<std::uint8_t>& bytes);
};

class SsemSspValidator {
public:
    static SsemSspVerdict Validate(const std::vector<std::uint8_t>& ssp);
};

class SsemTransportGateway {
public:
    using SendFunction = std::function<bool(
        PacketContext&, const BtpTxRequest&, const std::vector<std::uint8_t>&)>;
    explicit SsemTransportGateway(SendFunction sendFunction);
    bool Send(PacketContext& context, const std::vector<std::uint8_t>& payload) const;
};

class SsemReplayProtection {
public:
    bool Process(PacketContext& context,
                 const SsemMessage& message,
                 SsemReplayContext& replay);
};

class ISsemStatusConsumer {
public:
    virtual ~ISsemStatusConsumer() = default;
    virtual bool OnSsem(const SsemMessage& message,
                        const SsemReceiveMetadata& metadata) = 0;
};

struct SremMessage;
struct SremReceiveMetadata;

class SsemSremAdapter {
public:
    explicit SsemSremAdapter(SsemRequestRegistry& registry);
    SsemRegistryVerdict Submit(const SremMessage& request,
                               const SremReceiveMetadata& metadata);
};

class SsemRxPipeline {
public:
    bool Process(PacketContext& context,
                 const std::vector<std::uint8_t>& payload,
                 SsemMessage& message,
                 SsemReceiveMetadata& metadata,
                 SsemReplayContext& replay,
                 ISsemStatusConsumer& consumer);
};

} // namespace ns3
```

O perfil de produção exige timestamp completo, `ssm.sequenceNumber`, requester `stationID` e pelo menos uma interseção com uma resposta. O codec preserva a diferença ASN.1 entre campo ausente e zero presente; o validador de produção é mais estrito sem alterar o schema.

`SsemRequestKey`, `SsemReplayKey` e `SsemMessageReplayKey` têm operadores de igualdade/hash no domínio. `SremMessage` e `SremReceiveMetadata` são tipos externos consumidos do contrato proposto pela Etapa 12.1 e só são ligados depois de G-12.2-SREM.

### 4.5 Registry e correlação

A chave do registry é:

```text
(intersection.region, intersection.id, requester.stationId, requestId)
```

O registry é instanciado por controlador/RSU. O certificado autenticado do requestor é guardado no registo para defesa em profundidade, mas não é transmitido em SSEM.

| Evento SREM | requestId | requestSequence | Acção |
|---|---|---|---|
| Novo pedido | Chave nova | Sequência recebida | Criar registo e agenda de resposta |
| Retry SREM | Mesma chave | Mesma sequência e mesmo conteúdo | Duplicado; não altera estado |
| Conflito | Mesma chave | Mesma sequência e conteúdo diferente | Rejeitar com `srem_sequence_conflict` |
| Update | Mesma chave | Sequência superior | Substituir conteúdo e incrementar sequência SSEM da interseção |
| Sequência antiga | Mesma chave | Sequência inferior | Ignorar; não faz rollback |
| Cancellation | Mesma chave | Sequência superior | Remover pedido ativo e rever as restantes respostas |
| Expiração | Mesma chave | Sem novo SREM dentro do TTL | Remover localmente e expirar a view |

O adapter rejeita um SREM sem verificação criptográfica bem-sucedida, AID 140, SSP SREM autorizado, requestor `stationID`, timestamp completo ou lista de pedidos não vazia. Essa validação duplica a fronteira SREM para impedir que um caminho de teste contorne o registry.

### 4.6 Lifecycle local e composição por interseção

```text
Pending
  -> Processing
  -> Granted
  -> Completed / Expired / Rejected / MaxPresence / ReserviceLocked / Cancelled
```

Estados locais não são valores ASN.1. A composição segue estas regras:

1. uma resposta SSEM referencia o `requestSequence` SREM recebido;
2. `SignalStatus.sequenceNumber` incrementa uma vez por lote que altera qualquer resposta da interseção;
3. `ssm.sequenceNumber` incrementa uma vez quando o conteúdo semântico da mensagem SSEM muda;
4. repetições mantêm ambas as sequências SSEM;
5. cada interseção transmitida tem 1–32 respostas;
6. a mensagem transmitida tem 1–32 interseções;
7. se uma interseção fica sem respostas ativas, não é emitido um `SignalStatus` vazio;
8. se a mensagem inteira ficaria vazia, a transmissão é suprimida e a view local expira;
9. `granted` não altera SPATEM nem o estado do semáforo SUMO;
10. a expiração de um grant remove a resposta ativa sem inventar um estado `completed`.

### 4.7 Timers, repetição e seleção

A cláusula 8.4.2 não fixa intervalos numéricos de repetição. `SsemTimingPolicy` é obrigatório e não recebe defaults de produção antes de G-12.2-TIMING.

- `initialResponseDelay`: primeira resposta; o perfil direto tem de cumprir a latência normativa <100 ms;
- `repeatInterval`: repetição do mesmo conteúdo, limitada pelo acesso/DCC;
- `requestTtl`: expiração do pedido SREM não atualizado;
- `contentTtl`: expiração do conteúdo SSEM;
- `decisionTimeout`: espera por uma decisão da política;
- `grantDuration`: duração máxima local de um grant;
- `maximumAgeMs` e `maximumFutureSkewMs`: freshness no recetor;
- `replayWindowMs`: retenção de duplicados recentes;
- `maximumIntersections` e `maximumResponsesPerIntersection`: limites de perfil dentro dos máximos ASN.1.

Uma repetição pode renovar o timestamp de transmissão sem mudar o conteúdo nem as sequências. O fingerprint semântico exclui o timestamp de transmissão e inclui interseção, respostas, estados, requestSequence, lanes, role, duração e tempo de resposta.

Se o conjunto ativo exceder os limites de perfil, o controlador seleciona deterministicamente por prioridade da política, ETA, `requestId` e `requesterStationId`, regista o número de omissões e nunca trunca silenciosamente. Fragmentação só é usada se o gate G-12.2-LIMITS provar suporte BTP/GN e ausência de perda semântica.

### 4.8 Freshness e replay

O replay tem dois níveis:

```text
mensagem:    (verifiedCertificateIdHex, senderStationId)
             -> ssm.sequenceNumber
interseção:  (verifiedCertificateIdHex, senderStationId,
              intersection.region, intersection.id)
             -> SignalStatus.sequenceNumber
```

| Caso | Resultado |
|---|---|
| Primeira resposta válida | Aceita e regista sequência |
| Mesma sequência e mesmo fingerprint | Drop por duplicado semântico |
| Mesma sequência e fingerprint diferente | Rejeição por conflito |
| Sequência antiga | Drop por out-of-order |
| Sequência mais recente | Atualiza a view |
| Timestamp stale | Drop por `ssem_stale` |
| Timestamp futuro além da política | Drop por `ssem_future` |
| Estado extensível >7 | Rejeição por `unsupported_ssem_status` |

A comparação usa aritmética serial módulo 128. O replay de uma mensagem multi-interseção é atómico: todas as interseções são validadas antes de qualquer entrada ser alterada, seguindo o padrão já usado em `spatem_replay_protection.cc:62-69,165-228`.

### 4.9 Relação com SREM

A correlação do requestor usa quatro componentes semânticos; `intersection` inclui `region/id`:

```text
(intersection.region, intersection.id,
 requester.stationId, requester.requestId, requester.requestSequence)
```

Role, lanes e duração são verificações de coerência, não substituem a chave. O recetor também exige que o emissor SSEM seja um controlador autorizado para a interseção.

- Um SSEM para outro requestor não altera o lifecycle local.
- Um SSEM para outro requestSequence não encerra a versão atual.
- `processing`, `requested` e `watchOtherTraffic` não são `granted`.
- Um participante adjacente pode receber a resposta informativamente, mas não a usa para mutar um pedido que não possui.
- O `SremRequestManager` consome a view neutra e aplica a sua própria política de retry/cancel.

### 4.10 Cancelamento e ausência de estado SSEM

Não existe `PrioritizationResponseStatus_cancelled`. O contrato proposto é:

1. o cancellation SREM é correlacionado pela chave e sequência;
2. o registry remove o pedido;
3. se restarem respostas nessa interseção, é emitida uma revisão sem o pacote cancelado;
4. se não restar nenhuma resposta nessa interseção, essa interseção é omitida;
5. se não restar nenhuma interseção, o SSEM não é transmitido e a view expira;
6. nenhum enum sintético é introduzido.

Este contrato só entra em produção após G-12.2-CANCEL.

### 4.11 Coerência SPATEM/MAPEM

O diagnóstico compara:

- `region/intersectionId` entre SREM, SSEM, SPATEM e mapa;
- timestamp SPATEM e timestamp SSEM;
- `revision` MAPEM/SPATEM quando disponível;
- lane de entrada/saída através de mapa explícito ou MAPEM;
- movimento/signal group apenas através desse mapa.

Regras obrigatórias:

- lane e signal group são domínios independentes; não impor desigualdade
  numérica nem deduzir grupo a partir de uma lane;
- `granted` não significa que o sinal está verde;
- SPATEM stale ou mapa desconhecido bloqueia concessão automática no perfil SUMO;
- o perfil sintético pode usar um mapa fixture explícito, identificado como tal;
- inconsistências são registadas com motivo e não produzem falsa prova de controle.

### 4.12 Controlador TLS sintético e SUMO

`SsemSyntheticController` implementa uma política determinística injetável. O cenário inicial cobre novos pedidos, update, competição, rejection, cancel e os estados do enum através de eventos explícitos.

`SsemSumoController` consome snapshots neutros derivados do TLS/SPATEM existente e um perfil JSON que declara:

```text
tlsId -> intersectionId/region
linkIndex -> inboundLane/outboundLane
linkIndex -> signalGroup (contrato do mapper SUMO→SPATEM deste repositório)
lane -> movement (sem inferir signalGroup)
role permitido
janela de serviço
```

O adaptador é read-only no primeiro baseline. Não chama `trafficlight.setPhase`, não altera o programa TLS e não usa o estado global SUMO como fonte omnisciente. Se o mapa ou o snapshot não estiver fresco, a política não emite `granted`.

---

## 5. Mapa de ficheiros exatos

Todos os caminhos são relativos a `/home/mmendes/final/ns-3.47`. **Criar** são ficheiros propostos; **Modificar** já existem.

### 5.1 Domínio, registry e controlador

| Ação | Ficheiro | Responsabilidade |
|---|---|---|
| Criar | `scratch/vanetza_integration/ssem/types/ssem_message.h` | Modelo neutro, estados e sequências |
| Criar | `scratch/vanetza_integration/ssem/types/ssem_request.h` | Chave, comandos e registo de pedidos |
| Criar | `scratch/vanetza_integration/ssem/profile/ssem_normative_profile.json` | Constantes e decisões normativas |
| Criar | `scratch/vanetza_integration/ssem/registry/ssem_request_registry.h` | Interface do registry |
| Criar | `scratch/vanetza_integration/ssem/registry/ssem_request_registry.cc` | Upsert, update, cancel e expiração |
| Criar | `scratch/vanetza_integration/ssem/lifecycle/ssem_timing_policy.h` | Política de temporização |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_controller.h` | Interface do controlador |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_controller.cc` | Composição e sequências |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_decision_policy.h` | Contrato de política |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_synthetic_controller.h` | Política sintética |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_synthetic_controller.cc` | Decisões determinísticas |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_sumo_controller.h` | Política SUMO read-only |
| Criar | `scratch/vanetza_integration/ssem/controller/ssem_sumo_controller.cc` | Aplicação do mapa TLS |
| Criar | `scratch/vanetza_integration/ssem/adapter/ssem_srem_adapter.h` | Adaptador SREM→registry |
| Criar | `scratch/vanetza_integration/ssem/adapter/ssem_srem_adapter.cc` | Conversão e defesa em profundidade |
| Criar | `scratch/vanetza_integration/ssem/consumer/ssem_status_consumer.h` | Contrato de entrega |
| Criar | `scratch/vanetza_integration/ssem/source/ssem_sumo_profile.h` | Perfil TLS/lane neutro |
| Criar | `scratch/vanetza_integration/ssem/source/ssem_sumo_profile.cc` | Parser e validação do perfil |

### 5.2 Codec ASN.1/UPER

| Ação | Ficheiro | Responsabilidade |
|---|---|---|
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_asn1_builder.h` | Modelo → ASN.1 |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_asn1_builder.cc` | Construção do PDU |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_converter.h` | ASN.1 → modelo |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_converter.cc` | Conversão neutra |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h` | `Encode`/`Decode` |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.cc` | Orquestração UPER |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/uper/ssem_uper_encoder.cc` | Encoder UPER |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/ssem/uper/ssem_uper_decoder.cc` | Decoder UPER |

### 5.3 Transporte, RX, replay e segurança

| Ação | Ficheiro | Responsabilidade |
|---|---|---|
| Criar | `scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h` | Porta 2008, AID 637, SHB |
| Criar | `scratch/vanetza_integration/ssem/transport/ssem_transport_gateway.h` | Envio pelo gateway comum |
| Criar | `scratch/vanetza_integration/ssem/service/ssem_service.h` | Serviço TX |
| Criar | `scratch/vanetza_integration/ssem/service/ssem_service.cc` | Geração/encode/TX |
| Criar | `scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.h` | Interface RX |
| Criar | `scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.cc` | Verify/decode/validate/replay/deliver |
| Criar | `scratch/vanetza_integration/ssem/replay/ssem_replay_context.h` | Estado de replay |
| Criar | `scratch/vanetza_integration/ssem/replay/ssem_replay_protection.h` | Interface de replay |
| Criar | `scratch/vanetza_integration/ssem/replay/ssem_replay_protection.cc` | Ordem, duplicado e conflito |
| Criar | `scratch/vanetza_integration/ssem/security/ssem_ssp_validator.h` | Contrato SSP |
| Criar | `scratch/vanetza_integration/ssem/security/ssem_ssp_validator.cc` | Validação exata `0x01` |
| Criar | `scratch/vanetza_integration/ssem/consistency/ssem_spatem_consistency.h` | Contrato de coerência |
| Criar | `scratch/vanetza_integration/ssem/consistency/ssem_spatem_consistency.cc` | Interseção/tempo/mapa |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_sign_service.h` | Signer AID 637 |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_sign_service.cc` | Assinatura SSEM |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_verify_service.h` | Verifier AID 637 |
| Criar | `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_verify_service.cc` | Cadeia/CRL/assinatura |

### 5.4 Integração e analyzer

| Ação | Ficheiro | Alteração |
|---|---|---|
| Modificar | `scratch/vanetza_integration/context/packet/packet_types.h` | Acrescentar `PayloadType::SSEM` |
| Modificar | `scratch/vanetza_integration/context/packet/packet_types.cc` | `ToString(SSEM)` |
| Modificar | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.h` | Registry/replay/consumer SSEM |
| Modificar | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc` | Handler 2008, wiring RX e adapter SREM |
| Modificar | `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc` | Dispatcher de signers/verifier SSEM |
| Modificar | `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc` | Actualizar chamada do verificador comum |
| Modificar | `scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc` | Actualizar chamada do verificador comum |
| Modificar | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h` | Perfil `SsemRsu` para AID 637 |
| Modificar | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h` | Diretórios PKI/CRL SSEM |
| Modificar | `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc` | Roteamento e configuração SSEM |
| Modificar | `scratch/vanetza_integration/context/simulation_context/simulation_context.h` | Flags/caminhos SSEM |
| Modificar | `scratch/vanetza_integration/context/simulation_context/simulation_context.cc` | Parsing e validação |
| Modificar | `scratch/v2x/v2x_sumo.cc` | Wiring do controlador/serviço no cenário |
| Modificar | `scratch/test/support/v3_pki_issuer/main.cpp` | Perfil `ssem-rsu`, AID 637 e SSP |
| Modificar | `scratch/v2x_analyzer/metrics/rx_pipeline.py` | Eventos RX SSEM |
| Modificar | `scratch/v2x_analyzer/metrics/tx_pipeline.py` | Eventos TX SSEM |
| Modificar | `scratch/v2x_analyzer/report.py` | Secção SSEM |
| Criar | `scratch/v2x_analyzer/metrics/ssem.py` | Métricas SSEM |
| Modificar | `scratch/CMakeLists.txt` | Objeto `vanetza_ssem_obj` e link no executável |

O adaptador SREM implementa `ISremRequestConsumer` do contrato proposto em 12.1. A ligação é feita no runtime depois de G-12.2-SREM; não se cria uma cópia do pipeline SREM neste plano.

### 5.5 Testes, fixtures e evidência

| Ação | Ficheiro |
|---|---|
| Criar | `scratch/test/Green/SSEM/test_ssem_normative_profile.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_neutral_model_contract.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_neutral_model_contract.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_uper_roundtrip.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_uper_roundtrip.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_codec_boundaries.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_codec_boundaries.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_request_registry.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_request_registry.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_sequence_numbers.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_sequence_numbers.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_timing_policy.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_timing_policy.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_synthetic_controller.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_synthetic_controller.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_sumo_controller.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_sumo_controller.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_transport_policy.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_transport_policy.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_ssp_validator.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_ssp_validator.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_tx_service.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_tx_service.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_semantic_validation.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_semantic_validation.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_replay_protection.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_replay_protection.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_srem_correlation.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_srem_correlation.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_spatem_consistency.cc` |
| Criar | `scratch/test/Green/SSEM/test_ssem_spatem_consistency.py` |
| Criar | `scratch/test/Green/SSEM/test_ssem_packet_context_logging.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_uper_decoder_malformed.cc` |
| Criar | `scratch/test/Red/SSEM/test_ssem_uper_decoder_malformed.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_codec_wrong_header.cc` |
| Criar | `scratch/test/Red/SSEM/test_ssem_codec_wrong_header.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_rx_dispatch_wiring.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_security_fault_injection.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_v3_security_probe.cc` |
| Criar | `scratch/test/Red/SSEM/test_ssem_v3_security_probe.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_synthetic_e2e.cc` |
| Criar | `scratch/test/Red/SSEM/test_ssem_synthetic_e2e.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_sumo_e2e.py` |
| Criar | `scratch/test/Red/SSEM/test_ssem_robustness_matrix.py` |
| Criar | `scratch/test/Red/Security/test_ssem_pki_fixture.py` |
| Criar | `scratch/test/fixtures/SSEM/generate_golden_vectors.py` |
| Criar | `scratch/test/fixtures/SSEM/ssem_golden_vectors.json` |
| Criar | `scratch/test/fixtures/SSEM/ssem_synthetic_scenario.json` |
| Criar | `scratch/test/fixtures/SSEM/ssem_sumo_scenario.json` |
| Criar | `scratch/test/fixtures/SSEM/ssem_spatem_map_fixture.json` |
| Criar | `scratch/test/Green/SSEM/evidence/commands.txt` |
| Criar | `scratch/test/Green/SSEM/evidence/source.log` |
| Criar | `scratch/test/Green/SSEM/evidence/build.log` |
| Criar | `scratch/test/Green/SSEM/evidence/runtime.log` |
| Criar | `scratch/test/Green/SSEM/evidence/security.log` |
| Criar | `scratch/test/Green/SSEM/evidence/regression.log` |
| Criar | `scratch/test/Green/SSEM/evidence/SHA256SUMS.txt` |
| Criar | `scratch/v2x_analyzer/tests/test_ssem_metrics.py` |

---

## 6. Sequência oficial de fases

```text
12.2.0  Gate de baseline e preservação
  |
12.2.1  Gate normativo ASN.1 V2.3.1 ↔ upstream V2.1.1
  |
12.2.2  Modelo neutro, estados e perfil de mensagem
  |
12.2.3  Codec UPER e golden vectors
  |
12.2.4  Registry de pedidos e correlação
  |
12.2.5  Sequências, lifecycle, timers e repetição
  |
12.2.6  Controlador TLS sintético
  |
12.2.7  Controlador SUMO e mapa TLS/lane
  |
12.2.8  Transporte BTP/GN e dispatch
  |
12.2.9  PKI, SSP e autorização de conteúdo
  |
12.2.10 Signer/verifier V3 e fail-closed
  |
12.2.11 Serviço TX e runtime RSU
  |
12.2.12 RX semântico, freshness e replay
  |
12.2.13 Correlação SREM e coerência SPATEM/MAPEM
  |
12.2.14 PacketContext, logging e analyzer
  |
12.2.15 E2E sintético
  |
12.2.16 E2E SUMO controlado
  |
12.2.17 Robustez, regressão e closeout
```

A ordem só muda se uma dependência técnica for demonstrada. Nenhuma fase de segurança ou transporte precede o fecho do perfil ASN.1.

---

## 7. Tarefas de implementação

### Tarefa 12.2.0 — Gate de baseline e preservação

**Ficheiros:**
- Criar: `scratch/test/Green/SSEM/evidence/commands.txt`
- Criar: `scratch/test/Green/SSEM/evidence/source.log`
- Modificar: nenhum ficheiro de produção

**Interfaces:**
- Consumes: roadmap Release 2, planos SREM/CPM/VAM, estado Git atual.
- Produces: baseline reproduzível e lista de alterações preservadas.

- [ ] **RED — exigir evidência de baseline**

Criar `test_ssem_normative_profile.py` com uma asserção que exige `evidence/source.log`, `evidence/commands.txt` e o commit `1266d8a264b3beb58c1854a54deca6d51d05309d`.

```bash
cd /home/mmendes/final/ns-3.47
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_normative_profile.py
```

Resultado esperado: RED porque a evidência ainda não existe.

- [ ] **GREEN — registar o baseline sem o alterar**

Executar os comandos Git de leitura, build e regressão abaixo. Guardar saídas e códigos de saída em `commands.txt`; registar paths/lines em `source.log`.

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests
```

Resultado esperado: build e suites anteriores PASS; diferenças face ao baseline são explicadas antes de avançar.

- [ ] **Entregável:** baseline source/build/regression verificável; worktree sujo preservado; nenhum stash/reset/clean.

---

### Tarefa 12.2.1 — Gate normativo e compatibilidade Vanetza

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/profile/ssem_normative_profile.json`
- Criar: `scratch/test/Green/SSEM/evidence/source.log`
- Modificar: `scratch/test/Green/SSEM/test_ssem_normative_profile.py`

**Interfaces:**
- Consumes: `TS103301v211-SSEM.asn`, TS 103 301 V2.3.1, CDD/DSRC, prefixos Vanetza.
- Produces: perfil normativo congelado e decisão de prefixo.

- [ ] **RED — exigir perfil, hash e compatibilidade**

Adicionar asserções para `messageId=10`, `protocolVersion=2`, AID 637, porta 2008, SSP `0x01`, hash local `802c6fe528fc9c64fb879d42da9427bf0a1c685f1a755ee2cdc255ede42f3b35` e igualdade entre o hash V2.3.1 registado no perfil e o hash extraído do Anexo A publicado.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_normative_profile.py
```

Resultado esperado: RED por perfil ausente ou hash divergente.

- [ ] **GREEN — fechar G-12.2-NORM e G-12.2-VANETZA**

Obter o módulo `release2_v2.3.1` e dependências CDD/DSRC; comparar constraints, enums, imports e campos com o arquivo V2.1.1. Compilar um probe nos prefixos isolados 26.02/26.09. Criar o JSON apenas com a decisão aprovada.

```bash
sha256sum /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/asn1/TS103301v211-SSEM.asn
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_normative_profile.py
```

Resultado esperado: `SSEM_NORMATIVE_PROFILE=PASS` e `SSEM_ASN1_V231_HASH=PASS`.

- [ ] **Entregável:** decisão escrita de schema/prefixo; nenhum header de uma versão ligado a biblioteca de outra.

---

### Tarefa 12.2.2 — Modelo neutro, estados e perfil de mensagem

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/types/ssem_message.h`
- Criar: `scratch/vanetza_integration/ssem/types/ssem_request.h`
- Criar: `scratch/test/Green/SSEM/test_ssem_neutral_model_contract.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_neutral_model_contract.py`

**Interfaces:**
- Consumes: constantes e schema da tarefa 12.2.1.
- Produces: `SsemMessage`, `SsemResponseStatus`, `SsemRequestKey`, `SsemRequestCommand`, `SsemReceiveMetadata`.

- [ ] **RED — compilar o contrato neutro**

O teste C++ verifica `static_cast<uint8_t>(SsemResponseStatus::ReserviceLocked) == 7`, cria intersection 42/request 7/sequence 5/lanes 2/10, distingue as três sequências e assegura que nenhum header ASN.1 é incluído.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_neutral_model_contract.py
```

Resultado esperado: RED porque os headers não existem.

- [ ] **GREEN — implementar o modelo mínimo**

Criar os headers da secção 4.4, com limites 0–127/0–255/0–65535 e representação explícita de opcionais.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_neutral_model_contract.py
```

Resultado esperado: `SSEM_NEUTRAL_MODEL=PASS`.

- [ ] **Entregável:** modelo compilável e testável isoladamente; estados e sequências sem dependência Vanetza/SUMO.

---

### Tarefa 12.2.3 — Codec UPER e golden vectors

**Ficheiros:**
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_asn1_builder.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_asn1_builder.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_converter.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/ssem_converter.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/uper/ssem_uper_encoder.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/ssem/uper/ssem_uper_decoder.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_uper_roundtrip.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_uper_roundtrip.py`
- Criar: `scratch/test/Green/SSEM/test_ssem_codec_boundaries.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_codec_boundaries.py`
- Criar: `scratch/test/Red/SSEM/test_ssem_uper_decoder_malformed.cc`
- Criar: `scratch/test/Red/SSEM/test_ssem_uper_decoder_malformed.py`
- Criar: `scratch/test/Red/SSEM/test_ssem_codec_wrong_header.cc`
- Criar: `scratch/test/Red/SSEM/test_ssem_codec_wrong_header.py`
- Criar: `scratch/test/fixtures/SSEM/generate_golden_vectors.py`
- Criar: `scratch/test/fixtures/SSEM/ssem_golden_vectors.json`

**Interfaces:**
- Consumes: `SsemMessage`, schema V2.3.1 aprovado, APIs UPER do prefixo escolhido.
- Produces: `SsemCodecResult VanetzaSsemCodec::Encode(const SsemMessage&)` e `Decode(const std::vector<std::uint8_t>&)`.

- [ ] **RED — round-trip, limites e casos negativos**

Escrever testes para todos os estados 0–7, campos opcionais, limites 0/127/255/65535, listas 1/32/33, truncagem, header errado e enum extensível.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_codec_boundaries.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_codec_wrong_header.py
```

Resultado esperado: RED por codec ausente.

- [ ] **GREEN — implementar codec e fixtures**

Gerar vectors com o script, verificar bytes com decoder independente quando disponível e congelar SHA-256 no JSON. O encoder rejeita valores inválidos antes de chamar UPER.

```bash
python3 scratch/test/fixtures/SSEM/generate_golden_vectors.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_codec_boundaries.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_codec_wrong_header.py
```

Resultado esperado: `SSEM_UPER_ROUNDTRIP=PASS`, `SSEM_CODEC_BOUNDARIES=PASS`, `SSEM_UPER_MALFORMED_REJECTED=PASS` e `SSEM_WRONG_HEADER_REJECTED=PASS`.

- [ ] **Entregável:** UPER determinístico, limites e rejeições verificados; schema congelado.

---

### Tarefa 12.2.4 — Registry de pedidos e correlação

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/registry/ssem_request_registry.h`
- Criar: `scratch/vanetza_integration/ssem/registry/ssem_request_registry.cc`
- Criar: `scratch/vanetza_integration/ssem/adapter/ssem_srem_adapter.h`
- Criar: `scratch/vanetza_integration/ssem/adapter/ssem_srem_adapter.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_request_registry.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_request_registry.py`

**Interfaces:**
- Consumes: `SsemRequestCommand`, `SsemReceiveMetadata`; contrato SREM após G-12.2-SREM.
- Produces: `SsemRegistryVerdict SsemRequestRegistry::Upsert(...)`, `Tick(...)` e `SsemSremAdapter`.

- [ ] **RED — capturar chave, update, conflito e cancel**

Testar dois requestors com o mesmo requestId, mesma chave com sequência superior, retry, conflito, sequência antiga, cancellation e expiração.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_request_registry.py
```

Resultado esperado: RED porque o registry não existe.

- [ ] **GREEN — implementar registo mínimo**

Criar o mapa por `(region, intersectionId, requesterStationId, requestId)`; não reutilizar uma chave ativa e não alterar estado em conflito.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_request_registry.py
```

Resultado esperado: `SSEM_REQUEST_REGISTRY=PASS`.

- [ ] **Entregável:** correlação sem falsos matches; update/cancel/expiração observáveis.

---

### Tarefa 12.2.5 — Sequências, lifecycle, timers e repetição

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/lifecycle/ssem_timing_policy.h`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_controller.h`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_controller.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_sequence_numbers.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_sequence_numbers.py`
- Criar: `scratch/test/Green/SSEM/test_ssem_timing_policy.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_timing_policy.py`

**Interfaces:**
- Consumes: registry, `SsemTimingPolicy`, relógio de simulação injetado.
- Produces: `SsemController::Poll(...)`, `Tick(...)` e `SsemGenerationDecision`.

- [ ] **RED — distinguir as três sequências**

Testar que `requester.sequenceNumber` ecoa SREM, que a sequência da interseção incrementa por alteração e que a sequência da mensagem incrementa por alteração do conjunto. Testar retry, wrap 127→0, TTL e supressão de SSEM vazio.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sequence_numbers.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_timing_policy.py
```

Resultado esperado: RED por controlador/política ausentes.

- [ ] **GREEN — implementar composição e temporização**

Fechar G-12.2-TIMING e G-12.2-LIMITS com uma `FixturePolicy` explícita; não criar defaults de produção antes da decisão. A primeira resposta do perfil direto é agendada para menos de 100 ms.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sequence_numbers.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_timing_policy.py
```

Resultado esperado: `SSEM_SEQUENCE_NUMBERS=PASS` e `SSEM_TIMING_POLICY=PASS`.

- [ ] **Entregável:** sem sequência inventada, retry sem mudança e nenhuma lista vazia transmitida.

---

### Tarefa 12.2.6 — Controlador TLS sintético

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_decision_policy.h`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_synthetic_controller.h`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_synthetic_controller.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_synthetic_controller.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_synthetic_controller.py`
- Criar: `scratch/test/fixtures/SSEM/ssem_synthetic_scenario.json`

**Interfaces:**
- Consumes: `SsemTrafficSnapshot`, `SsemRequestRecord`, `SsemTimingPolicy`.
- Produces: `SsemPolicyDecision` determinística.

- [ ] **RED — cenário priority/update/competition/cancel**

Criar eventos para `publicTransport` e `ambulance`, intersection 42, request 7, lanes 2/10 e duração fixture 8000 ms. Exercitar `requested`, `processing`, `watchOtherTraffic`, `granted`, `rejected`, `maxPresence` e `reserviceLocked`; `unknown` é caso RX negativo.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_synthetic_controller.py
```

Resultado esperado: RED por controlador ausente.

- [ ] **GREEN — implementar política determinística**

Fechar G-12.2-STATES. A política não conhece ASN.1/BTP e não altera SPATEM.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_synthetic_controller.py
```

Resultado esperado: `SSEM_SYNTHETIC_CONTROLLER=PASS`.

- [ ] **Entregável:** decisões reproduzíveis; `processing` nunca é promovido a `granted` sem decisão explícita.

---

### Tarefa 12.2.7 — Controlador SUMO e mapa TLS/lane

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/source/ssem_sumo_profile.h`
- Criar: `scratch/vanetza_integration/ssem/source/ssem_sumo_profile.cc`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_sumo_controller.h`
- Criar: `scratch/vanetza_integration/ssem/controller/ssem_sumo_controller.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_sumo_controller.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_sumo_controller.py`
- Criar: `scratch/test/fixtures/SSEM/ssem_sumo_scenario.json`
- Criar: `scratch/test/fixtures/SSEM/ssem_spatem_map_fixture.json`

**Interfaces:**
- Consumes: snapshot TLS/SPATEM neutro, perfil SUMO, registry.
- Produces: `SsemPolicyDecision` e `SsemConsistencyReport`.

- [ ] **RED — mapa válido, stale e campos ausentes**

Testar `tls_1`→intersection 42, linkIndex 2→lanas 2/10, role inválido, TLS desconhecido, lane sem mapa, SPATEM stale e revisão divergente.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sumo_controller.py
```

Resultado esperado: RED por perfil/controlador ausentes.

- [ ] **GREEN — implementar adaptador read-only**

Fechar G-12.2-MAP. Sem mapa ou snapshot fresco, não emitir `granted`; não chamar APIs TraCI de controle.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sumo_controller.py
```

Resultado esperado: `SSEM_SUMO_CONTROLLER=PASS`.

- [ ] **Entregável:** mudança controlada da cena produz decisão coerente; nenhum ID TraCI entra no PDU.

---

### Tarefa 12.2.8 — Transporte BTP/GN e dispatch

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h`
- Criar: `scratch/vanetza_integration/ssem/transport/ssem_transport_gateway.h`
- Criar: `scratch/test/Green/SSEM/test_ssem_transport_policy.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_transport_policy.py`
- Criar: `scratch/test/Red/SSEM/test_ssem_rx_dispatch_wiring.py`

**Interfaces:**
- Consumes: `BtpTxRequest`, gateway BTP comum.
- Produces: `MakeSsemBtpRequest()` e handler RX 2008 isolado.

- [ ] **RED — verificar parâmetros e isolamento**

Testar porta 2008, AID 637, BTP-B, SHB, ausência de destination area no MVP e não substituição dos handlers 2001/2002/2004/2007/2009/2018.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_transport_policy.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_rx_dispatch_wiring.py
```

Resultado esperado: RED por perfil/handler ausentes.

- [ ] **GREEN — implementar política e registry**

Fechar G-12.2-GN com os parâmetros efetivamente observados no pedido TX.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_transport_policy.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_rx_dispatch_wiring.py
```

Resultado esperado: `SSEM_TRANSPORT_POLICY=PASS` e `SSEM_RX_DISPATCH=PASS`.

- [ ] **Entregável:** 2008/AID637/SHB comprovados; dispatch dos restantes protocolos preservado.

---

### Tarefa 12.2.9 — PKI, SSP e autorização de conteúdo

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/security/ssem_ssp_validator.h`
- Criar: `scratch/vanetza_integration/ssem/security/ssem_ssp_validator.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_ssp_validator.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_ssp_validator.py`
- Criar: `scratch/test/Red/Security/test_ssem_pki_fixture.py`
- Criar: `certificates/SSEM/manifest/profile.json`
- Modificar: `scratch/test/support/v3_pki_issuer/main.cpp`

**Interfaces:**
- Consumes: SSP autenticado, perfil PKI, política RSU↔interseção.
- Produces: `SsemSspVerdict Validate(const std::vector<std::uint8_t>&)` e credenciais `ssem-rsu`.

- [ ] **RED — vetores SSP e fixture PKI**

Testar `01`, `00`, `02`, `0100`, SSP ausente e SSP SREM versão 3. Verificar AID 637, cadeia, CRL e mapeamento da RSU.

```bash
cmake --build cmake-cache --target v2x_test_pki_issuer -j2
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_ssp_validator.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssem_pki_fixture.py
```

Resultado esperado: RED por validador/perfil PKI ausentes.

- [ ] **GREEN — implementar Tabela 22 e fixture**

O fixture usa certificados temporários não produtivos; nenhuma chave privada é versionada. Fechar G-12.2-PKI.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_ssp_validator.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssem_pki_fixture.py
```

Resultado esperado: `SSEM_SSP_VALIDATOR=PASS` e `SSEM_PKI_FIXTURE=PASS`.

- [ ] **Entregável:** AID 637 e SSP exato autorizam separadamente; sem permissões de conteúdo inventadas.

---

### Tarefa 12.2.10 — Signer/verifier V3 e fail-closed

**Ficheiros:**
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_sign_service.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_sign_service.cc`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_verify_service.h`
- Criar: `scratch/vanetza_integration/wrappers/vanetza/security/ssem_v3_verify_service.cc`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc`
- Modificar: `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc`
- Modificar: `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc`
- Modificar: `scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc`
- Criar: `scratch/test/Red/SSEM/test_ssem_v3_security_probe.cc`
- Criar: `scratch/test/Red/SSEM/test_ssem_v3_security_probe.py`
- Criar: `scratch/test/Red/SSEM/test_ssem_security_fault_injection.py`

**Interfaces:**
- Consumes: credenciais `ssem-rsu`, runtime/position provider, CRL.
- Produces: signer/verifier AID 637; falha explícita para AID não configurado.

- [ ] **RED — assinatura e falhas**

Testar AID 637 válido, AID 140 indevido no signer SSEM, assinatura inválida, cadeia inválida, certificado expirado/revogado, CRL ausente e SSP errado.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_security_fault_injection.py
```

Resultado esperado: RED por signer/verifier ausentes.

- [ ] **GREEN — integrar dispatcher e verifier**

Preservar CAM/DENM/SPATEM/CPM no dispatcher; AID 637 só usa SSEM. Actualizar todas as chamadas do verificador comum. Nenhuma falha cai para dummy.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_security_fault_injection.py
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: `SSEM_V3_SECURITY=PASS`; build PASS; falhas não geram entrega.

- [ ] **Entregável:** TX assinado e RX autenticado/autorizado, com evidência security separada.

---

### Tarefa 12.2.11 — Serviço TX e runtime RSU

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/service/ssem_service.h`
- Criar: `scratch/vanetza_integration/ssem/service/ssem_service.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_tx_service.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_tx_service.py`
- Modificar: `scratch/CMakeLists.txt`

**Interfaces:**
- Consumes: `SsemMessage`, `SsemTransportGateway`, `PacketContext`, signer AID 637.
- Produces: `bool SsemService::Send(const std::shared_ptr<PacketContext>&, const SsemMessage&, const SsemTransportGateway&, const std::string&)`.

- [ ] **RED — pipeline TX com gateway de teste**

Verificar `GENERATE → ENCODE → SIGN → BTP_TX → GEONET_TX → ACCESS_TX → SEND → TX_COMPLETE`, tipo SSEM e metadados 2008/637.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_tx_service.py
```

Resultado esperado: RED por serviço/objeto CMake ausentes.

- [ ] **GREEN — implementar serviço e ligar objeto**

Usar `TxBridgeContext`, `ManualRuntime`, posição RSU, DCC e o gateway comum, seguindo o padrão de `spatem_rsu_runtime.cc:92-199,235-270`.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_tx_service.py
cmake --build cmake-cache --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: `SSEM_TX_SERVICE=PASS`; build PASS.

- [ ] **Entregável:** TX completo com payload e metadados corretos.

---

### Tarefa 12.2.12 — RX semântico, freshness e replay

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.h`
- Criar: `scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.cc`
- Criar: `scratch/vanetza_integration/ssem/replay/ssem_replay_context.h`
- Criar: `scratch/vanetza_integration/ssem/replay/ssem_replay_protection.h`
- Criar: `scratch/vanetza_integration/ssem/replay/ssem_replay_protection.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_semantic_validation.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_semantic_validation.py`
- Criar: `scratch/test/Green/SSEM/test_ssem_replay_protection.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_replay_protection.py`
- Modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.h`
- Modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc`

**Interfaces:**
- Consumes: payload BTP, `PacketContext`, SSP verificado, `SsemMessage`.
- Produces: entrega neutra ou razão de rejeição; estado de replay.

- [ ] **RED — semântica e replay**

Testar header, stationID, requester, IDs, lanes, tempo, duração, listas vazias, enum >7, replay global e por interseção, duplicado, out-of-order, conflito, wrap 127→0, stale e futuro.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_replay_protection.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_rx_dispatch_wiring.py
```

Resultado esperado: RED por pipeline/replay ausentes.

- [ ] **GREEN — implementar RX**

Ordem: `VERIFY` do envelope, `DECODE`, SSP, semântica, freshness/replay e entrega. Nenhuma rejeição gera `DELIVER_OK`.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_replay_protection.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_rx_dispatch_wiring.py
```

Resultado esperado: `SSEM_SEMANTIC_VALIDATION=PASS`, `SSEM_REPLAY=PASS` e `SSEM_RX_DISPATCH=PASS`.

- [ ] **Entregável:** resposta válida entregue; inválida, duplicada, conflituosa ou stale descartada com causa distinta.

---

### Tarefa 12.2.13 — Correlação SREM e coerência SPATEM/MAPEM

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ssem/consistency/ssem_spatem_consistency.h`
- Criar: `scratch/vanetza_integration/ssem/consistency/ssem_spatem_consistency.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_srem_correlation.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_srem_correlation.py`
- Criar: `scratch/test/Green/SSEM/test_ssem_spatem_consistency.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_spatem_consistency.py`

**Interfaces:**
- Consumes: `SremMessage`, `SsemMessage`, `SpatemMessage`, mapa MAPEM/profile.
- Produces: `SsemCorrelationResult` e `SsemConsistencyReport`.

- [ ] **RED — correlação exata e cancel**

Testar intersection/requestor/requestId/requestSequence, role/lanes divergentes, resposta de outro pedido, `processing != granted`, cancel sem enum e SSEM vazio suprimido.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_srem_correlation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_spatem_consistency.py
```

Resultado esperado: RED por contratos/consistência ausentes.

- [ ] **GREEN — implementar views e diagnósticos**

Fechar G-12.2-SREM, G-12.2-CANCEL e G-12.2-MAP. Não implementar SREM TX/RX neste plano.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_srem_correlation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_spatem_consistency.py
```

Resultado esperado: `SSEM_SREM_CORRELATION=PASS` e `SSEM_SPATEM_CONSISTENCY=PASS`.

- [ ] **Entregável:** correlação sem falsos matches; interseção/tempo/map coerentes ou limitação explícita.

---

### Tarefa 12.2.14 — PacketContext, logging e analyzer

**Ficheiros:**
- Modificar: `scratch/vanetza_integration/context/packet/packet_types.h`
- Modificar: `scratch/vanetza_integration/context/packet/packet_types.cc`
- Criar: `scratch/test/Green/SSEM/test_ssem_packet_context_logging.py`
- Criar: `scratch/v2x_analyzer/metrics/ssem.py`
- Modificar: `scratch/v2x_analyzer/metrics/rx_pipeline.py`
- Modificar: `scratch/v2x_analyzer/metrics/tx_pipeline.py`
- Modificar: `scratch/v2x_analyzer/report.py`
- Criar: `scratch/v2x_analyzer/tests/test_ssem_metrics.py`

**Interfaces:**
- Consumes: eventos SSEM, `PacketContext`, parser existente.
- Produces: métricas separadas de pacotes, mensagens, interseções e respostas.

- [ ] **RED — classificação e métricas**

Testar `PayloadType::SSEM`, correlação TX/RX por `packetId`, histograma de estados, latência SREM→resposta, updates, repeats, omissões, security/decode/semantic/replay e tamanho.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_packet_context_logging.py
python3 -m pytest scratch/v2x_analyzer/tests/test_ssem_metrics.py
```

Resultado esperado: RED por tipo/métricas ausentes.

- [ ] **GREEN — implementar classificação e relatório**

Uma mensagem com N interseções e M respostas continua a ser um pacote físico e uma mensagem SSEM.

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_packet_context_logging.py
python3 -m pytest scratch/v2x_analyzer/tests
```

Resultado esperado: `SSEM_PACKET_CONTEXT=PASS`; suite analyzer PASS.

- [ ] **Entregável:** relatório distingue pacote, mensagem, interseção, resposta, versão e motivo de rejeição.

---

### Tarefa 12.2.15 — E2E sintético

**Ficheiros:**
- Criar: `scratch/test/Red/SSEM/test_ssem_synthetic_e2e.cc`
- Criar: `scratch/test/Red/SSEM/test_ssem_synthetic_e2e.py`
- Criar: `scratch/test/Green/SSEM/evidence/runtime.log`
- Criar: `scratch/test/Green/SSEM/evidence/security.log`

**Interfaces:**
- Consumes: SREM 12.1, registry, controlador sintético, serviço TX, runtime RX, PKI `ssem-rsu`.
- Produces: prova Vehicle → ns-3 → RSU → ns-3 → Vehicle com conteúdo e segurança correlacionados.

- [ ] **RED — escrever o harness E2E**

Seguir o mecanismo de `test_cpm_synthetic_e2e.py`: extrair receitas Ninja, compilar harness temporário e executar com PKI temporária.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
```

Resultado esperado: RED porque o harness/serviço ainda não está ligado.

- [ ] **GREEN — executar o percurso real**

Confirmar station 4711 → RSU 1, intersection 42, request 7, sequência SREM 5, lanes 2/10, `processing`→`granted`, AID 637, SSP `01`, BTP 2008, SHB, verificação criptográfica e entrega.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
```

Resultado esperado: `SSEM_SYNTHETIC_E2E=PASS`, `SSEM_SYNTHETIC_E2E_SEMANTICS=PASS` e `SSEM_SYNTHETIC_E2E_SECURITY=PASS`.

- [ ] **Entregável:** evidência runtime/security com `packetId`, fingerprint UPER e conteúdo TX/RX equivalentes.

---

### Tarefa 12.2.16 — E2E SUMO controlado

**Ficheiros:**
- Criar: `scratch/test/Red/SSEM/test_ssem_sumo_e2e.py`
- Criar: `scratch/test/Green/SSEM/evidence/runtime.log`

**Interfaces:**
- Consumes: cenário SUMO, `SUMO_TLS`, perfil TLS/lane, controlador SUMO, E2E sintético.
- Produces: prova de decisão correlacionada com a cena, sem controle de fase.

- [ ] **RED — cenário SUMO determinístico**

Criar `bus_1`, `tls_1`, linkIndex 2, intersection 42, lanes 2/10 e intenção em tempo controlado. Testar snapshot stale e lane desconhecida.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py
```

Resultado esperado: RED por integração ausente.

- [ ] **GREEN — executar o percurso SUMO**

Confirmar que a mudança de snapshot produz decisão esperada, que `granted` só ocorre com mapa/freshness válidos e que o programa/fase TLS não muda.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
```

Resultado esperado: `SSEM_SUMO_E2E=PASS`; E2E sintético continua PASS.

- [ ] **Entregável:** mudança controlada da cena produz resposta verificável, sem identidade TraCI no PDU.

---

### Tarefa 12.2.17 — Robustez, regressão e closeout

**Ficheiros:**
- Criar: `scratch/test/Red/SSEM/test_ssem_robustness_matrix.py`
- Criar: `scratch/test/Green/SSEM/evidence/build.log`
- Criar: `scratch/test/Green/SSEM/evidence/regression.log`
- Criar: `scratch/test/Green/SSEM/evidence/SHA256SUMS.txt`
- Modificar: `scratch/docs/SSEM/ETAPA_12_2_SSEM_PLANO.md` apenas para registar resultados executados

**Interfaces:**
- Consumes: todas as fases anteriores.
- Produces: matriz de aceitação, evidência e decisão de DONE.

- [ ] **RED — matriz negativa completa**

Executar casos de header, cardinalidade 1/32/33, IDs, lanes, tempo, duração, enum, SSP, certificado, assinatura, CRL, replay, stale, cancel, concorrência e mensagem multi-interseção atómica.

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_robustness_matrix.py
```

Resultado esperado: RED enquanto algum caso não estiver coberto.

- [ ] **GREEN — regressão total**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py
git diff --check
git status --short --branch
```

Resultado esperado: todos PASS; nenhuma regressão CAM/DENM/SPATEM/CPM/VAM/SREM; worktree preservado.

- [ ] **Entregável:** evidências source/build/runtime/security/regression com hashes e matriz de aceitação fechada.

---

## 8. Contratos de consome/produz entre fases

| De | Para | Contrato |
|---|---|---|
| 12.2.1 | 12.2.2/12.2.3 | Schema, versão, constantes e prefixo Vanetza |
| 12.2.2 | 12.2.3/12.2.4 | `SsemMessage`, estados, chaves e comandos |
| 12.2.3 | 12.2.11/12.2.12 | `Encode`/`Decode` UPER e erros tipados |
| 12.2.4 | 12.2.5/12.2.6 | Registry, correlação e updates |
| 12.2.5 | 12.2.6/12.2.11 | Sequências, timers e decisões de geração |
| 12.2.6 | 12.2.11/12.2.15 | Política sintética e estados |
| 12.2.7 | 12.2.13/12.2.16 | Mapa TLS/lane e diagnóstico SUMO |
| 12.2.8 | 12.2.11/12.2.12 | BTP 2008/AID637/SHB e dispatch |
| 12.2.9 | 12.2.10/12.2.12 | SSP `0x01` e credenciais |
| 12.2.10 | 12.2.11/12.2.15 | Sign/verify V3 fail-closed |
| 12.2.11 | 12.2.15 | Serviço TX e taxonomia de eventos |
| 12.2.12 | 12.2.15/12.2.16 | Entrega neutra e rejeições |
| 12.2.13 | 12.1 SREM | View SSEM e chave de correlação |
| 12.2.14 | 12.2.17 | Métricas e relatório SSEM |
| 12.2.15 | 12.2.16 | E2E sintético aprovado |
| 12.2.16 | 12.2.17 | Fonte SUMO validada |

---

## 9. Comandos de teste e resultados esperados

### 9.1 Descoberta e execução

```bash
python3 scratch/test/run_tests.py --list
python3 scratch/test/run_tests.py --suite green
python3 scratch/test/run_tests.py --suite red
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: descoberta exclui `evidence`, `historical` e `__pycache__`; todos os ficheiros SSEM são encontrados; suite global sem erros.

### 9.2 Testes focados

```bash
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_normative_profile.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_neutral_model_contract.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_uper_roundtrip.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_codec_boundaries.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_request_registry.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sequence_numbers.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_timing_policy.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_synthetic_controller.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_sumo_controller.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_transport_policy.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_ssp_validator.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_tx_service.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_semantic_validation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_replay_protection.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_srem_correlation.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_spatem_consistency.py
python3 scratch/test/run_tests.py --test Green/SSEM/test_ssem_packet_context_logging.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_uper_decoder_malformed.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_codec_wrong_header.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_rx_dispatch_wiring.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_v3_security_probe.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_security_fault_injection.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_robustness_matrix.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssem_pki_fixture.py
```

Resultado esperado: marcadores `...=PASS` definidos em cada tarefa; casos negativos retornam sucesso do teste apenas porque a rejeição esperada ocorreu.

### 9.3 Analyzer

```bash
python3 -m pytest scratch/v2x_analyzer/tests/test_ssem_metrics.py -v
python3 -m pytest scratch/v2x_analyzer/tests -v
```

Resultado esperado: métricas SSEM e regressões CPM/existentes PASS.

### 9.4 Build

```bash
cmake --build cmake-cache --target v2x_test_pki_issuer -j2
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
```

Resultado esperado: compilação e link completos; símbolos SSEM presentes; nenhum target de diagnóstico no executável de produção.

### 9.5 Runtime

```bash
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/SSEM/test_ssem_sumo_e2e.py
```

Resultado esperado: logs TX/RX com `packetId`, porta 2008, AID 637, SSP, resultado criptográfico, três sequências, requestId, estados e entrega semântica.

---

## 10. Matriz de aceitação

| ID | Critério | Evidência esperada | Estado observado em 2026-12-27 |
|---|---|---|---|
| SSEM-01 | Baseline e worktree preservados | Git status/diff e log de baseline | PASS — baseline atual registada; alterações preservadas |
| SSEM-02 | TS 103 301 V2.3.1 e hashes | Perfil normativo e diff ASN.1 | BLOCKED — baseline executável V2.1.1; não provar V2.3.1 |
| SSEM-03 | Prefixo Vanetza coerente | Probe 26.02/26.09 e regressão | PASS com 26.02; integração 26.09 falha em tipo do provider e `-Werror` GCC 15 |
| SSEM-04 | Modelo neutro | Teste sem headers ASN.1/SUMO | PASS — modelo e contratos implementados/testados |
| SSEM-05 | Estados 0–7 | Enum e codec | PASS — enum/validação e codec presentes |
| SSEM-06 | UPER round-trip | Golden vectors | PASS — codec UPER executado no baseline 26.02 |
| SSEM-07 | Limites/cardinalidade | 0/127/255/65535 e 1/32/33 | PASS — boundaries e robustez cobertos |
| SSEM-08 | Payload malformado | Truncagem/header/enum rejeitados | PASS — decode negativo e headers inválidos |
| SSEM-09 | Registry correlacionado | Chave completa e isolamento | PASS — request registry testado |
| SSEM-10 | Update/retry/conflito | Mesma chave e sequências distintas | PASS — update, duplicado e conflito testados |
| SSEM-11 | Três sequências | Eco SREM, interseção e mensagem | PASS — testes de sequence numbers |
| SSEM-12 | Wrap 127→0 | Aritmética serial | PASS — wrap coberto pelos testes de sequência |
| SSEM-13 | Repetição | Mesmo conteúdo e mesmas sequências | PASS — política timing/retry testada |
| SSEM-14 | Latência inicial | Resposta <100 ms no perfil direto | PASS — E2E sintético mediu 50000 µs entre admissão RX do SREM e a primeira decisão/resposta SSEM assinada |
| SSEM-15 | Cancelamento | Sem enum novo e sem SSEM vazio | PASS — registry/correlation e cancel tests |
| SSEM-16 | Controlador sintético | Transições determinísticas | PASS — synthetic E2E 1/1 |
| SSEM-17 | SUMO read-only | Mapa/freshness e fase inalterada | PASS — controller 47/47 e E2E 28/28; TLS não alterado |
| SSEM-18 | BTP 2008/AID637/SHB | Pedido TX e dispatch RX | PASS — transport policy e E2E |
| SSEM-19 | Isolamento de handlers | CAM/DENM/SPATEM/CPM/VAM/SREM preservados | PASS nos casos de protocolo; suite global tem setup CRL pendente |
| SSEM-20 | PKI SSEM | Fixture AID637/SSP e CRL | PASS para fixtures/runtime; PKI de produção continua com gate de aceitação |
| SSEM-21 | SSP exato | `01` aceite; negativos rejeitados | PASS — validator e testes negativos |
| SSEM-22 | Signer V3 | Assinatura real AID637 | PASS — assinatura real observada no E2E |
| SSEM-23 | Verifier V3 | Cadeia/assinatura/CRL | PASS com fixtures de teste; cobertura de produção limitada ao perfil observado |
| SSEM-24 | Fail-closed | AID/credencial/SSP inválidos sem entrega | PASS — fault injection/robustness |
| SSEM-25 | TX produção | Taxonomia completa e `TX_COMPLETE` | PASS — serviço TX e fault handling implementados/testados |
| SSEM-26 | RX semântico | Header/IDs/lanes/tempo válidos | PASS — pipeline e semantic validation |
| SSEM-27 | Freshness | stale/future reject | PASS — stale/future e freshness testados |
| SSEM-28 | Replay | Duplicado/out-of-order/conflito/wrap | PASS — replay protection testada |
| SSEM-29 | Multi-interseção atómica | Sem atualização parcial | PASS — registry/controller tests |
| SSEM-30 | Correlação SREM | Chave completa e estados distintos | PASS — E2E correlaciona SREM→SSEM processing/granted |
| SSEM-31 | Coerência SPATEM/MAPEM | Interseção/tempo e par lane→link→signalGroup demonstrados | PASS — mapper real; controller 47/47, consistency 22/22, E2E SUMO 28/28 |
| SSEM-32 | PacketContext | Um contexto por pacote | NOT_RUN |
| SSEM-33 | Analyzer | Pacote/mensagem/interseção/resposta separados | NOT_RUN |
| SSEM-34 | E2E sintético | SREM→RSU→SSEM→veículo assinado | PASS targeted 2026-12-26 |
| SSEM-35 | SUMO E2E | Cena controlada → resposta coerente | PASS targeted 2026-12-26 (28/28) |
| SSEM-36 | Robustez | Matriz Red/Green completa | PASS targeted 2026-12-26 (16 categorias + matriz direta) |
| SSEM-37 | Regressão global | CAM/DENM/SPATEM/CPM/VAM/SREM/SSEM | PARTIAL — 686 descobertos; 0 falhas de teste e 1 erro ambiental de `setUpClass` CRL; teste CRL passou isoladamente com fixtures |
| SSEM-38 | Build produção | `ns3.47-v2x_sumo-default` PASS | PASS — clean build 1177/1177; rebuild posterior do alvo passou 3/3 |
| SSEM-39 | Evidência | Source/build/runtime/security/regression | PASS — hashes atualizados; fixes signedness SREM compilados |
| SSEM-40 | DONE | Todos os gates obrigatórios fechados | NOT ACCEPTED — G-12.2-NORM/G-12.2-VANETZA abertos; suite global com setup ambiental pendente |

---

## 11. Evidência mínima por fase

### 11.1 Source

```text
paths e linhas do modelo, registry, controlador, codec, transporte, segurança e RX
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
intersectionId/requestId/requestSequence
ssm.sequenceNumber e SignalStatus.sequenceNumber
estado, lanes, role, duração e timestamp
porta/AID/transporte
encoded bytes e fingerprint
latência SREM→resposta
resultado de entrega e motivo de rejeição
```

### 11.4 Security

```text
certificado digest sem segredo
AID 637
SSP 0x01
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
SSEM-only
CAM + SSEM
DENM + SSEM
SPATEM + SSEM
CPM + SSEM
VAM + SSEM
SREM + SSEM
CAM + DENM + SPATEM + CPM + VAM + SREM + SSEM
```

Se algum cenário combinado não for suportado pelo harness, registar a limitação e testar os caminhos afetados; não afirmar E2E não executado.

Cada `PASS` regista comando, código de saída, artefacto e critério. Logs antigos não provam a build atual.

---

## 12. Riscos e mitigação

| Risco | Impacto | Mitigação |
|---|---|---|
| Confundir ASN.1 V2.1.1 com V2.3.1 | Campos/constraints incompatíveis | Gate 12.2.1, hash e diff CDD/DSRC |
| Misturar Vanetza 26.02/26.09 | ABI/codec/segurança instáveis | Prefixo isolado e regressão dupla |
| Tratar builder upstream como serviço | Codec sem lifecycle/transporte | Exigir registry, controlador, TX/RX e E2E |
| Confundir as três sequências | Correlação/replay incorretos | Testes dedicados e nomes explícitos |
| Inventar estado `cancelled` | PDU inválido | Remoção, revisão e supressão de vazio |
| Tratar `processing` como `granted` | Falsa prioridade | Testes de estados e decisão explícita |
| Emitir `SignalStatus` vazio | Violação de cardinalidade | Omitir interseção ou suprimir mensagem |
| Lista 32×32 exceder o perfil | Queda/fragmentação silenciosa | Gate de tamanho e seleção determinística |
| Reutilizar requestId ativo | Respostas ambíguas | Registry por chave completa |
| Incrementar sequência em retry | Conflito/falsa atualidade | Retry mantém conteúdo e sequências |
| Replay por packetId | Duplicado semântico aceite | Chave autenticada + sequência/fingerprint |
| Wrap de MsgCount | Update legítimo descartado | Aritmética serial e testes 127→0 |
| SSP SREM usado em SSEM | Rejeição ou autorização errada | Vetores SSP e perfil `ssem-rsu` |
| Validar só assinatura/AID | Conteúdo não autorizado | SSP exato + política RSU↔interseção |
| Signer/verifier sem AID 637 | SSEM nunca transmitido/entregue | Dispatcher e fail-closed |
| Certificado sem permissões | Autorização indevida | Fixture PKI e testes negativos |
| SUMO omnisciente | Prioridade/ETA fictícia | Mapa e intenção explícitos |
| Confundir lane/link/signal group | Resposta ao movimento errado | Mapa explícito e gate SPATEM/MAPEM |
| `granted` interpretado como sinal verde | Falso controle de tráfego | Documentação, logs e testes de coerência |
| SPATEM stale | Decisão incoerente | Freshness bloqueia grant automático |
| Relógio ITS divergente | Freshness incorreta | Tempo ITS explícito e limites configurados |
| Regressão de handlers/segurança | Protocolos anteriores quebram | Registry e matriz de regressão |
| Perda de trabalho PKI/CRL | Baseline corrompido | Preservar worktree; sem reset/stash/clean |

---

## 13. Definição de DONE

SSEM está `DONE` apenas quando o projeto demonstra, em runtime:

```text
SREM verificado e autorizado
    -> registry correlacionado
    -> política TLS sintética/SUMO determinística
    -> respostas por interseção
    -> três sequências corretas
    -> UPER V2.3.1
    -> assinatura V3 AID 637 + SSP 0x01
    -> BTP 2008 / GeoNetworking SHB / ns-3
    -> verificação criptográfica
    -> decode e validação semântica
    -> freshness/replay
    -> correlação SREM ou entrega informativa
    -> PacketContext e analyzer
    -> coerência SPATEM/MAPEM
    -> regressão completa
```

Critérios adicionais:

- estados `requested`, `processing`, `watchOtherTraffic`, `granted`, `rejected`, `maxPresence` e `reserviceLocked` exercitados;
- `unknown` e estados extensíveis rejeitados pelo perfil inicial;
- update, retry, cancellation e expiração demonstrados sem inventar enum;
- nenhuma mensagem inválida, não autorizada, duplicada, conflituosa ou stale gera `DELIVER_OK`;
- E2E sintético e E2E SUMO controlado PASS;
- `granted` não altera SPATEM nem semáforo SUMO;
- lane não é confundido com signal group;
- métricas distinguem pacote, mensagem, interseção e resposta;
- CAM/DENM/SPATEM/CPM/VAM/SREM e build de produção PASS;
- evidência source/build/runtime/security/regression completa e com hashes;
- worktree preservado e alterações documentadas.

`DONE` não significa interoperabilidade OTA, controle real de semáforos ou certificação ETSI.

---

## 14. Próximo passo após aprovação

Executar **12.2.0** e **12.2.1** antes de criar código dependente de ASN.1. Se o gate normativo não fechar uma combinação coerente entre TS 103 301 V2.3.1, CDD/DSRC e Vanetza, a implementação permanece bloqueada.

O codec e o modelo neutro podem progredir independentemente de SREM depois do gate normativo. O registry, a correlação e o E2E só podem ser concluídos depois de G-12.2-SREM. A Etapa 12.3 consome o relatório de coerência topológica produzido aqui.

---

## 15. Referências

### Normativas

- [ETSI TS 103 301 V2.3.1 (2026-04) — Facilities Layer; Infrastructure Services; Release 2](https://etsi.org/deliver/etsi_ts/103300_103399/103301/02.03.01_60/ts_103301v020301p.pdf)
- [ETSI TS 103 248 V2.5.1 — Basic Transport Protocol](https://etsi.org/deliver/etsi_TS/103200_103299/103248/02.05.01_60/ts_103248v020501p.pdf)
- [ETSI TS 102 965 V2.4.1 — ITS-AID](https://etsi.org/deliver/etsi_ts/102900_102999/102965/02.04.01_60/ts_102965v020401p.pdf)
- [ETSI TS 103 097 — ITS Security](https://etsi.org/deliver/etsi_ts/103000_103099/103097/)
- [ETSI ASN.1 TS 103 301 — repositório](https://forge.etsi.org/rep/ITS/asn1/is_ts103301)
- ISO TS 19091, DSRC SignalStatusMessage e PrioritizationResponseStatus, importados pelo módulo SSEM.

### Implementação e projeto

- `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md`
- `scratch/docs/SREM/ETAPA_12_1_SREM_PLANO.md`
- `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md`
- `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md`
- `scratch/docs/SPATEM/ETAPA_9_SPATEM_PLANO.txt`
- `vanetza-upstream/asn1/TS103301v211-SSEM.asn`
- `vanetza-upstream/vanetza/facilities/priority_functions.hpp`
- `vanetza-upstream/vanetza/asn1/tests/srem_ssem.cpp`
- `vanetza-upstream/docs/recipes/srem-ssem.md`
- `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc`
- `scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_publisher.py`
- [Vanetza upstream](https://github.com/riebl/vanetza), commit auditado `12eb84d6fac022d1b5d942bad08707a0c9a1291a`

---

**Estado do documento:** PROPOSED — implementação SSEM existente; baseline ASN.1 V2.1.1 aprovada como perfil local, sem declaração de conformidade V2.3.1. G-12.2-VANETZA e o closeout global continuam abertos.
**Próxima fase:** fechar a compatibilidade Vanetza escolhida ou manter 26.02 explicitamente, resolver setup ambiental da suite global e fechar evidência normativa antes de declarar SSEM-40 DONE.
