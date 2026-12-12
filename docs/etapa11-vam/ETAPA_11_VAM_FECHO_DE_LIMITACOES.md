---
title: "ETAPA 11 VAM — fecho de limitações: decisão, cadência, rotação e contexto"
status: "SUPPLEMENT"
type: "VALIDATION EVIDENCE AND DECISIONS"
date: 2026-12-12
baseline: "96ad2ea"
---

# Fecho de limitações do closeout v2

Este documento trata os quatro pontos assinalados no
`ETAPA_11_VAM_CLOSEOUT_v2.md` e no suplemento de medições.

## 1. Baseline normativa (VAM-03/05)

Decisão registada em `ETAPA_11_DECISAO_NORMATIVA_VAM.md`: manter V2.3.1
(Annex A, OID `3.1`) e CDD V2.1.1/OID `3.1` como perfil normativo; usar
V2.4.1 apenas como baseline de geração/codec com hashes congelados. Não
existe ensaio de interoperabilidade entre edições. Estado: **decisão fechada
com âmbito**.

## 2. Congestionamento (VAM-34)

Varredura de cadência de verificação com o mesmo par de VRUs e PKI
temporária (`--vamTCheckVamGenMs` 25/50/100 ms). Valores acima de 100 ms
são rejeitados pela validação da configuração porque
`tCheckVamGenMs <= tGenVamMinMs`.

| tCheck (ms) | Gerações | TX BTP | RX | Entregas | Tamanho UPER | Intervalo médio | Analyzer |
|---:|---:|---:|---:|---:|---:|---:|---|
| 25 | 4 | 4 | 2 | 2 | 34–42 B | 300 ms | PASS |
| 50 | 4 | 4 | 2 | 2 | 34–42 B | 100 ms | PASS |
| 100 | 4 | 4 | 2 | 2 | 34–42 B | 200 ms | PASS |

Não foi observado flood: a política de triggers e o limite mínimo de
geração continuaram a dominar o número de VAMs. A varredura mede cadência,
não número crescente de VRUs; a escalabilidade com mais estações continua
fora da evidência. Evidência: `runtime-20261212-etapa11-v2-closeout/
frequency-sweep-summary.txt`, `frequency-sweep-{25,50,100}/analyzer.json`,
`evidence-manifest.txt`.

## 3. Rotação e anexação (VAM-23/24)

O código já separa as operações:

- `VehicleSecurityContext::RotateToNextDenmCredential()` seleciona o próximo
  ticket do pool (`vehicle_credential_pool.h:81`);
- `ActiveCredentialProvider` expõe apenas a credencial ativa, sem operações
  de rotação (`active_credential_provider.h:15-27`);
- `VanetzaGeoNetAdapter::ReloadDenmCredential()` chama
  `DenmV3SignService::ReloadActiveCredential()`, que volta a resolver o
  material e a autorização por AID;
- o signer usa `kVamItsAid=638` e `m_vamAuthorized` separadamente de
  CAM/DENM (`denm_v3_sign_service.cc`).

O E2E disponível tem um ticket por VRU e seis mensagens, todas com
`contains_certificate=1` e nenhuma com digest. A infraestrutura de rotação
existe, mas o cenário ainda não alterna tickets nem produz o caso digest.
Estado: **PARCIAL mantido por falta de fixture multi-ticket**; não se
alega política de anexação medida.

## 4. Contexto de geração em runtime (VAM-15/17)

`SimulationController::RunVamGeneration` passou a alimentar
`dccTGenVamMs` e `trajectoryInterceptionProbabilityPercent` a partir de
entradas explícitas do cenário (`--vamDccTGenVamMs`,
`--vamTrajectoryInterceptionProbabilityPercent`). Valores não fornecidos
permanecem `std::nullopt`: não foi inventado default. O E2E com
`--vamDccTGenVamMs=150 --vamTrajectoryInterceptionProbabilityPercent=20`
termina com 4 TX, 2 RX, 2 entregas e analyzer PASS.

`safeProximityObservations` e `redundancy` continuam sem fonte LDM/DCC real
no cenário; são exercitados em testes. Estado: **SCOPE** — inputs explícitos
em runtime, observações de pares ainda sem produtor externo.

## 5. Conclusão

A decisão normativa e a medição de cadência estão fechadas com evidência.
Rotação multi-ticket e alimentação real do contexto de geração exigem novo
fixture/fonte externa e continuam explicitamente fora da alegação de
conclusão. Não se declara interoperabilidade OTA nem certificação ETSI.
