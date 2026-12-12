---
title: "ETAPA 11 VAM — medições adicionais e limitações de evidência"
status: "SUPPLEMENT"
type: "VALIDATION EVIDENCE"
date: 2026-12-12
baseline: "96ad2ea (merge PR #52 e #53)"
---

# ETAPA 11 VAM — medições adicionais e limitações de evidência

Complemento ao `ETAPA_11_VAM_CLOSEOUT_v2.md`. Os números abaixo vêm do
E2E executado com o binário `9145bffc...` sobre `101f98a`, com evidência em
`audit-artifacts/20261129/08-remediation/runtime-20261212-etapa11-v2-closeout/`.

## 1. Tempo de montagem (VAM-15)

`VAM_GENERATE_OK` e `VAM_BTP_TX_OK` partilham o mesmo instante lógico de
simulação nos pares observados (3,700000 s; 4,000000 s; 7,700000 s). O
limite demonstrado é, portanto, **uma step lógico de 100 ms**. Não existe
medição de tempo decorrido (wall-clock) entre a decisão de geração e a
entrega ao BTP; um instrumento de CPU time seria necessário para alegar o
orçamento de 50 ms do plano.

Estado: `SCOPE` mantido, com limite quantificado em tempo lógico.

## 2. Congestionamento e overhead (VAM-34)

| Métrica | Valor observado |
|---|---:|
| Duração do cenário | 8 s |
| Submissões/completions | 6 |
| Intervalos de geração | 200 / 1600 / 3200 ms (média 1700 ms) |
| Tamanho UPER VAM | 34–42 bytes (média 38,2) |
| Frame GeoNetworking no TX | 310–311 bytes |
| Taxa agregada | ~0,75 VAM/s para 2 VRUs equipadas |
| Pacotes físicos RX | 2 |
| Razões de geração | `initial_activation`, `position_changed`, `ground_speed_changed` |
| Atraso ponta-a-ponta | 101–102 ms |

Não foi executada uma varredura com número crescente de VRUs; a taxa e o
overhead acima descrevem apenas o cenário de duas estações. Estado:
`PARCIAL` mantido; escalabilidade não demonstrada.

## 3. Anexação de certificado (VAM-23)

O E2E contém 6 assinaturas V3, todas com `contains_certificate=1` e zero
mensagens com `SignerIdentifier` do tipo digest. O Vanetza expõe
`DefaultSignHeaderPolicy` no signer, mas o cenário não gera a condição de
renovação nem uma mensagem intermédia que exija digest. Não é possível medir
a política de 1 s (individual) / 500 ms (cluster) apenas com estes logs.

Estado: `PARCIAL` mantido. Para fechar é necessário um fixture com VAMs
suficientemente próximos e observação explícita de `digest_only`.

## 4. Rotação de pseudónimo (VAM-24)

As identidades do E2E são atribuições sintéticas explícitas
(`0x70000001`, `0x70000002`) via autoridade de identidade; nenhuma é derivada
de `personId` do SUMO, nó ns-3 ou MAC. A separação de tipos é provada por
`test_vam_identity_separation.cc`. O cenário usa um ticket por VRU durante
toda a execução, pelo que a rotação com tickets sucessivos não é exercitada.

Estado: `PARCIAL` mantido; necessário fixture multi-ticket aprovado.

## 5. Contexto de geração em runtime

`SimulationController::RunVamGeneration` cria `VamGenerationContext{}`.
Observações de pares, probabilidade de interceção e `dccTGenVamMs` são
exercitadas em testes unitários, mas o cenário não tem fonte externa que
as forneça. Não foram inventados valores por omissão: isso transformaria
uma decisão de política num default silencioso, contra o princípio do plano.

Estado: limitação de integração registada, não uma falha de runtime.

## 6. Decisão

Estas medições reforçam o `DONE_WITH_SCOPE_LIMITS` do closeout v2. Nenhuma
altera o resultado funcional nem introduz uma alegação de interoperabilidade
ou certificação ETSI.
