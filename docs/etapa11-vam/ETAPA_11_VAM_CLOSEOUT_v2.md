---
title: "ETAPA 11 VAM — closeout do plano v2"
status: "DONE_WITH_SCOPE_LIMITS"
type: "FUNCTIONAL DEVELOPMENT AND VALIDATION CLOSEOUT"
date: 2026-12-12
baseline: "101f98a (merge PR #51, main)"
plan: "ETAPA_11_VAM_PLANO_v2.md"
---

# ETAPA 11 VAM — closeout do plano v2

Este documento executa a fase 11.19 do `ETAPA_11_VAM_PLANO_v2.md` sobre o
checkout atual. A fonte de verdade é o Git e os testes/execuções abaixo.
Não se declara interoperabilidade OTA nem certificação ETSI.

## 1. Estado do checkout

| Elemento | Valor |
|---|---|
| Repositório | `/home/mmendes/final/ns-3.47` |
| Merge examinado | `101f98a` — Merge PR #51 (WCOMP recovery) em `main` |
| Branch de trabalho | `feat/etapa11-v2-closeout-20261212` |
| Gate Etapa 10 | `scratch/docs/CPM/Etapa/ETAPA_10_CLOSEOUT.md`: `CLOSED_WITH_SCOPE_LIMITS` |
| Gate 11.0 | Aceite com decisão documentada de âmbito da Etapa 10 |
| Build de produção | `ninja -C cmake-cache -n ns3.47-v2x_sumo-default` |

## 2. Resultado por gate

Legenda: **PASS** com evidência; **SCOPE** quando o plano permite limitação
documentada; **PARCIAL** quando falta evidência de escala/rotação.

| Gate | Critério | Estado | Evidência / limite |
|---|---|---|---|
| VAM-01 | Gate Etapa 10 | PASS | `ETAPA_10_CLOSEOUT.md`, decisão `CLOSED_WITH_SCOPE_LIMITS` |
| VAM-02 | Baseline pós-CPM | PASS | `ETAPA_11_0_VAM_BASELINE_FREEZE.md`, `ETAPA_11_0_CHECKOUT_REVALIDATION_20261202.md` |
| VAM-03 | Perfil normativo | PASS | `ETAPA_11_1_AUDITORIA_CLOSEOUT.md`; V2.4.1 confirmada e draft não adotado |
| VAM-04 | API Vanetza | PASS | `ETAPA_11_1_AUDITORIA_CLOSEOUT.md`; headers e símbolos locais |
| VAM-05 | ASN.1 / CDD | PASS | hashes em `certificates/VAM/manifest/vam-profile.sha256` e pacote WCOMP |
| VAM-06 | AID 638 / BTP 2018 | PASS | `test_vam_transport_policy.py`, logs `ITS_AID=638`, `BTP_PORT=2018` |
| VAM-07 | GN SHB / SECURED | PASS | `test_geo_net_link_bearer.py`, logs `GN_TRANSPORT=SHB` |
| VAM-08 | UC-B2 / Profile 1 | PASS | `ETAPA_11_2_PERFIL_PAPEL_VRU_CLOSEOUT.md`, cenário `vam_persons.rou.xml` |
| VAM-09 | Papel VRU | PASS | `test_vru_role_state_machine.py`, `test_vru_role_policy.py` (80 casos) |
| VAM-10 | Estados VBS | PASS | individual, líder e membro em `test_vam_generation_scheduler.py` |
| VAM-11 | Modelo neutro | PASS | `ETAPA_11_3_NEUTRAL_CONTRACT_CLOSEOUT.md` |
| VAM-12 | Identidade separada | PASS | `test_vam_identity_separation.cc`, autoridade de identidade explícita |
| VAM-13 | PoTi / coordenadas | PASS | `test_vam_poti_*`, projeção UTM validada no E2E |
| VAM-14 | Tempo / freshness | PASS | `test_vam_logical_clock.py`, idades 101/102 ms no E2E |
| VAM-15 | Gestão de geração / T_AssembleVAM | SCOPE | timers e LF container validados; DCC/probabilidade agora fornecidos por CLI explícita; orçamento de 50 ms não medido em wall-clock |
| VAM-16 | Triggers | PASS | `test_vam_generation_manager.cc`, razões `initial_activation`, `position_changed`, `ground_speed_changed` |
| VAM-17 | Redundância / DCC | SCOPE | supressão e clamp demonstrados em testes; `vamDccTGenVamMs` e probabilidade de interceção agora alimentados por CLI explícita; observações de pares ainda sem fonte LDM |
| VAM-18 | Codec UPER | PASS | fixtures WCOMP e round-trip `ItsPduHeaderVam` 8/8 |
| VAM-19 | Negative decode | PASS | `DEFAULT PRESENT` rejeitado, payload truncado rejeitado, UPER malformado |
| VAM-20 | Pasta `certificates/VAM/` | PASS | estrutura documentada neste checkout; nenhuma chave versionada |
| VAM-21 | Segurança TX | PASS | 6 assinaturas V3 AID 638 / SSP `01`, `contains_certificate=1` |
| VAM-22 | Segurança RX | PASS | 16 `VERIFY_OK`, 2 entregas, 0 falhas de verificação |
| VAM-23 | Política de anexação | PARCIAL | política `DefaultSignHeaderPolicy` do Vanetza; o E2E só exibe anexação, não digest |
| VAM-24 | Privacidade / rotação | PARCIAL | separação de identidades provada; rotação com múltiplos tickets não exercitada |
| VAM-25 | TX production path | PASS | `VAM_BTP_TX_OK` no binário de produção |
| VAM-26 | RX / plausibilidade / LDM | PASS | pipeline 9 etapas, `VAM_DELIVER_OK`, analyzer `deliver_ok=2` |
| VAM-27 | Replay / freshness | PASS | replay OK, 0 stale, idades de referência observadas |
| VAM-28 | PacketContext / logs | PASS | correlação `PKT`, `SEQ`, `STATION`, `MOD=VAM`, `EV=*` |
| VAM-29 | Analyzer | PASS | 17/17 testes; métricas VAM com clusters e certificados |
| VAM-30 | E2E sintético | PASS | 2 READY, 6 TX, 2 RX, 2 entregas |
| VAM-31 | SUMO pedestrian | PASS | `vam_persons.sumocfg`, bridge SUMO→ns-3 |
| VAM-32 | Cluster | PASS | `create_cluster` aplicado, cluster 7, 3 TX/1 RX de cluster |
| VAM-33 | Robustez Red/Green | PASS | suítes `red` 402, `green` 81, `all` 483 sem falhas |
| VAM-34 | Congestionamento | SCOPE | varredura de cadência 25/50/100 ms e de VRUs 2→4 (6→12 TX, 2→12 RX, payload 34–42 B), analyzer verde em todos os casos; escala superior por demonstrar |
| VAM-35..38 | CAM/DENM/SPATEM/CPM | PASS | mesmas suítes completas e analyzer sem regressões |
| VAM-39 | Build de produção | PASS | target up-to-date, hash `9145bffc...` |
| VAM-40 | Evidência runtime | PASS | logs, contagens, hashes e manifests arquivados |
| VAM-41 | Documentação | PASS | plano, closeout, manifesto PKI e pacote WCOMP versionados |
| VAM-42 | Closeout | SCOPE | fechado com três limitações explícitas (VAM-15/23/24/34) |

## 3. Limitações que impedem `DONE` literal

1. **T_AssembleVAM (VAM-15)** — o logger mostra geração e TX no mesmo
   instante lógico de simulação, mas não mede o tempo real de montagem.
2. **Anexação de certificado (VAM-23)** — o Vanetza fornece
   `DefaultSignHeaderPolicy`; o E2E demonstra anexação, mas não produz
   mensagens com `SignerIdentifier` do tipo digest para medir a política.
3. **Rotação de pseudónimo (VAM-24)** — identidades sintéticas e estáveis
   por curto run; separação de identidades provada, rotação não exercitada.
4. **Congestionamento (VAM-34)** — a varredura cobre 2 e 4 VRUs com
   `--vamEvaluationVruCount`; a taxa dobra (6→12 VAM em 8 s) e todas as
   receções são entregues, mas a escala acima de 4 VRUs não foi medida.
5. **Versão normativa (VAM-03/05)** — o relatório 11.1 fixou V2.3.1 e a
   recuperação WCOMP usa inputs oficiais V2.4.1 com hashes guardados; não
   existe ensaio de interoperabilidade entre as duas edições. O perfil
   implementado permanece o documentado em 11.1; V2.4.1 é evidência de
   geração/codec, não uma nova decisão normativa automática.
6. **Perfil de geração em runtime (VAM-15/17)** — o chamador de produção
   cria `VamGenerationContext{}` sem observações de pares, probabilidade de
   interceção ou `dccTGenVamMs`; estes fluxos são exercitados nos testes e
   não no cenário E2E.
7. **Containers opcionais (VAM-18)** — o codec cobre o subconjunto
   pedestrian/cluster validado; `VamMotionPrediction` permanece um marcador
   rejeitado, sem emissão de predição de movimento.

Estas limitações são de evidência/escopo, não falhas de runtime. Nenhuma
permite entrega de VAM inválido nem marca gate como PASS sem prova.

## 4. Evidência produzida sobre `101f98a`

```text
build: ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default v2x_test_pki_issuer
       ninja -n => no work to do
       ns3.47-v2x_sumo-default SHA-256 9145bffcc40937d035405a3ba00de04e79703b04e96ed2e4a439fda1b8f775b9
analyzer: 17/17 PASS
suítes: red 402/402, green 81/81, all 483/483 (0 falhas, 0 erros);
       após a ligação do contexto explícito de geração: red 405/405,
       green 81/81, all 486/486 (0 falhas, 0 erros)
E2E: 2 READY, 1 create_cluster aplicado, 6 VAM_BTP_TX_OK (3 com cluster),
     2 VAM_RECEPTION_OK (1 com cluster), 2 VAM_DELIVER_OK, 6 assinaturas V3,
     16 VERIFY_OK, 0 FAIL/DROP/STALE, analyzer exit 0 e exit_criteria_all_pass=true
artefactos: audit-artifacts/20261129/08-remediation/runtime-20261212-etapa11-v2-closeout/
            (ns3.log, analyzer.json, analyzer.txt, e2e-metrics.txt,
            evidence-manifest.txt, logs das três suítes)
            e runtime-20261212-etapa11-v2-limits/ (E2E com contexto
            explícito, suítes 405/81/486, binário 99c69b71...
            e evidence-manifest.txt verificado)
```

As chaves temporárias ficaram fora do repositório; os artefactos guardam
apenas paths, contagens e hashes. O estado das limitações e a decisão
normativa estão em `ETAPA_11_VAM_FECHO_DE_LIMITACOES.md` e
`ETAPA_11_DECISAO_NORMATIVA_VAM.md`.
apenas paths, contagens e hashes. Medições detalhadas e o estado das
limitações estão em `ETAPA_11_VAM_MEDICOES_E_LIMITACOES.md`.

## 5. Decisão

O plano v2 é declarado **DONE_WITH_SCOPE_LIMITS** para o baseline local:
todos os comportamentos funcionais centrais foram executados e observados,
com as quatro limitações acima registadas. A decisão segue o padrão já
usado na Etapa 10 (`CLOSED_WITH_SCOPE_LIMITS`). Não se declara
interoperabilidade externa nem certificação ETSI.
