# ETAPA 11 — VAM: ASN.1 / UPER — WCOMP recovery

## Objetivo

Preservar o estado experimental da recuperação `WITH COMPONENTS` no
compilador asn1c, incluindo fontes, patch, fixtures, logs e baselines.

## Proveniência

O commit local do repositório fonte e o SHA-256 do patch estão registados
em `ASN1C-CHECKPOINT.txt`. O repositório fonte ASN.1 não foi enviado para
o seu remoto. Este diretório é o arquivo no repositório V2X.

A geração normativa usa ETSI ITS / CDD v2.4.1. Os inputs ASN.1 e os
respetivos hashes estão em `normative/`.

## Evidência incluída

- `patch/`: patch exportado do commit local de checkpoint.
- `baseline/`: baseline usado no diagnóstico de propagação de erros.
- `backups/`: snapshot A1b anterior à alteração de presence mask.
- `normative/`: VAM-PDU-Descriptions e ETSI-ITS-CDD oficiais.
- `probes/`: fixtures ASN.1 e logs associados, preservando a estrutura
  original dos diretórios.
- `provenance/`: logs de build, geração e runtime e manifestos de hashes.
- `build/`: log do rebuild F1.

Os fontes C/H gerados durante as experiências foram deliberadamente
excluídos; são artefactos derivados e podem ser regenerados.

## Estado técnico registado

1. F1 preserva FullSpecification e PartialSpecification no fixture mínimo.
2. O teste RED de presence mask foi convertido em GREEN: a classificação
   explícita de `DEFAULT` antes de `OPTIONAL` e a propagação de `-1`
   nos callsites fazem o caso `DEFAULT PRESENT` falhar a geração com
   exit 70 e sem ficheiros C/H emitidos.
3. A fixture válida com `OPTIONAL PRESENT`, `ABSENT` e `OPTIONAL` continua
   a gerar e o harness runtime valida os seis casos de presença
   (`probes/presence-mask-green-20261211/`).
4. A distinção Full/Partial está validada: a especificação completa emite
   `ABSENT` implícito para componentes OPTIONAL omitidos, enquanto a
   parcial preserva o marcador `...` e os deixa irrestritos
   (`probes/wcomp-full-partial-runtime-20261211/`, 3/3 runtime).
5. A união booleana de presença (`ACT_CA_UNI`) passou a ser emitida como
   uma expressão C com agrupamento explícito. A fixture `MapPosition`
   gera a expressão esperada e o harness runtime valida 4/4 casos
   (`probes/wcomp-map-position-union-20261211/`).
6. A propagação de erro está validada nos três callsites auditados; outros
   operadores WCOMP não suportados continuam a falhar a geração.
7. Constraints de valor dentro de uniões, aliases de SEQUENCE e
   INTERSECTION estão GREEN (`probes/wcomp-value-alias-intersection-20261211/`,
   6/6 + 4/4 + 4/4).
8. A geração oficial V2.4.1 falha explicitamente (exit 70, sem C/H) no
   `EventZone`: um `WITH COMPONENT (WITH COMPONENTS {...})` sobre o
   elemento de um `SEQUENCE OF`. Isto é fail-closed, mas a constraint
   continua por resolver; os 26 owners não estão todos cobertos
   (`probes/official-v241-regression-20261211/`).
9. A aceitação global WCOMP e os critérios UPER VAM round-trip /
   negative decode ainda não estão fechados.

Este arquivo é um checkpoint de preservação, não uma declaração de
conformidade ASN.1 nem de aceitação técnica da fase 11.6.

## Plano e próximos critérios

O plano de recuperação completo está em `PLANO_WCOMP_v20261211-02.md`.

- Resolver `WITH COMPONENT` sobre elementos de `SEQUENCE OF`/`SET OF`
  (caso `EventZone`) e voltar a gerar os 26 owners ETSI.
- Membros aninhados e constraints de valor em estruturas extensíveis.
- Só depois: UPER round-trip e negative decode de VAM.
- Revisão dos restantes callsites de propagação de erro.
- Regressões runtime, incluindo ASAN.
- Fechar geração, compilação C, UPER round-trip e negative decode.
