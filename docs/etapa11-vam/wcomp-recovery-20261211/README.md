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
2. O teste RED de presence mask demonstrou que a geração aceitou o caso
   inválido `DEFAULT PRESENT`; a correção ainda está pendente.
3. A classificação de `DEFAULT` e `OPTIONAL` precisa de ser distinguida
   sem alterar indiscriminadamente a representação C dos membros.
4. A semântica booleana WCOMP, incluindo UNION/OR e INTERSECTION/AND,
   permanece sujeita a correções e regressões.
5. A propagação dos erros de geração precisa de validação nos callsites.
6. A aceitação global WCOMP e os critérios UPER VAM round-trip /
   negative decode ainda não estão fechados.

Este arquivo é um checkpoint de preservação, não uma declaração de
conformidade ASN.1 nem de aceitação técnica da fase 11.6.

## Próximos critérios

- Corrigir e testar a classificação `DEFAULT` / `OPTIONAL`.
- Validar AND/OR, aliases, nesting e constraints de valores.
- Garantir falha explícita para construções não suportadas.
- Executar regressões runtime, incluindo ASAN.
- Fechar geração, compilação C, UPER round-trip e negative decode.
