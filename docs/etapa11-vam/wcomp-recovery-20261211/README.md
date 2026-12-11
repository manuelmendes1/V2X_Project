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
5. A semântica booleana WCOMP, incluindo UNION/OR e INTERSECTION/AND,
   permanece sujeita a correções e regressões; `MapPosition` ainda não
   foi aceite.
6. A propagação de erro está validada nos três callsites auditados; outros
   caminhos de geração ainda exigem revisão antes da aceitação global.
7. A aceitação global WCOMP e os critérios UPER VAM round-trip /
   negative decode ainda não estão fechados.

Este arquivo é um checkpoint de preservação, não uma declaração de
conformidade ASN.1 nem de aceitação técnica da fase 11.6.

## Plano e próximos critérios

O plano de recuperação completo está em `PLANO_WCOMP_v20261211-02.md`.

- AND/OR, aliases, nesting e constraints de valores (WCOMP-3/WCOMP-4).
- Regressão dos 26 owners ETSI e da união `MapPosition`.
- Revisão dos restantes callsites de propagação de erro.
- Regressões runtime, incluindo ASAN.
- Fechar geração, compilação C, UPER round-trip e negative decode.
