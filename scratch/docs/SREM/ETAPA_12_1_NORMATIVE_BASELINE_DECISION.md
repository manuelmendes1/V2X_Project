---
title: "ETAPA 12.1 — decisão de baseline normativo SREM (G-12.1-NORM / G-12.1-VANETZA)"
status: "DECIDED_WITH_SCOPE_LIMIT"
type: "NORMATIVE DECISION RECORD"
date: 2026-12-29
baseline_commit: "a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b"
baseline_branch: "feat/srem-normative-gate-12-1-1-20261228"
---

# ETAPA 12.1 — decisão de baseline normativo SREM

**Estado:** gate `12.1.1` (`G-12.1-NORM` e `G-12.1-VANETZA`) encerrado com
desvio documentado.
**Referência normativa declarada:** ETSI TS 103 301 V2.3.1 (2026-04).
**Baseline executável:** módulo ASN.1 V2.1.1 instalado com Vanetza 26.02
(`vanetza::asn1::Srem`), hash
`652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf`.
**Prova V2.3.1:** bindings gerados e probes executados em isolamento, apenas
como evidência; não ligados à biblioteca nem ao build de produção.

## Contexto

O plano `ETAPA_12_1_SREM_PLANO.md` exige TS 103 301 V2.3.1 e mantinha
`G-12.1-NORM`/`G-12.1-VANETZA` abertos enquanto não existisse comparação
estrutural, hash normativo, geração de bindings e probe UPER. Os artefactos
oficiais V2.3.1 foram obtidos e os hashes verificados. A auditoria própria
(`scratch/docs/SREM/normative/V211_V231_COMPATIBILITY_REPORT.md`) mostra que a
mudança é estrutural:

- `SREM-PDU-Descriptions` mantém nome, OID e a definição `SREM`; mudam os
  imports para `ETSI-ITS-DSRC` (`major-version-2 (2) minor-version-1 (1)`) e
  `ETSI-ITS-CDD` (`major-version-4 (4) minor-version-1 (1)`).
- `ETSI-ITS-DSRC` cresce de 172 para 180 definições: 2 alteradas
  (`RequestorDescription`, que acrescenta `ocit` e `serviceProviderId` depois
  do marcador de extensão; `BasicVehicleRole`, que acrescenta `tram(23)`
  depois de `...`), 9 adicionadas e 1 removida (`DSRCmsgID`).
- `ETSI-ITS-CDD` cresce de 135 para 339 definições: 58 comuns alteradas
  (incluindo `ItsPduHeader` reestruturado), 205 adicionadas e 1 removida
  (`ProtectedZoneID`, substituída por `ProtectedZoneId`). Introduz
  `CountryCode ::= BIT STRING(SIZE(10))`, `IssuerIdentifier ::= INTEGER(0 ..
  16383)` e `Provider ::= SEQUENCE { countryCode CountryCode,
  providerIdentifier IssuerIdentifier }`.
- `ETSI-ITS-DSRC-REGION` (27/27) e `ETSI-ITS-DSRC-AddGrpC` (25/25) não têm
  definições alteradas; apenas nomes/OIDs e imports mudam.
- O `README.md` oficial dizia CDD 4.4 e tinha um typo no nome do plano; o
  OID/import real é CDD 4.1. A discrepância foi corrigida/registada.

A toolchain asn1c r5 (`asn1c-NOGIT-2026-12-22`, binário SHA-256
`5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96`) gerou
547 C/548 H raw e 547 C/550 H normalizados; 547 objetos gerados e 213 de
skeleton compilaram sem erros nem warnings de compilação com GCC 15.2.0. Os
dois binários de probe executaram os vetores positivos (7/7 UPER com
`ocit`/`serviceProviderId`) e os negativos (13 escalares inválidos, cardinalidades
regionais 1..4 e lista 1..32, controlo `CountryCode` de 10 bits). A evidência
completa está em `scratch/docs/SREM/normative/evidence/`.

Dois gaps de runtime da toolchain r5 ficaram visíveis: os valores de extensão
`BatteryStatus=4` e `PriorityRequestType=4` são rejeitados pela constraint e
pelo encode UPER (`ENUM_EXTENSION_RUNTIME_GAPS=2`). Não são escondidos e não
afetam o build de produção porque os bindings V2.3.1 não são usados em
produção.

## Decisão

1. A referência normativa do serviço SREM continua a ser **ETSI TS 103 301
   V2.3.1 (2026-04)**; o perfil de comunicação mantém `messageId=9`,
   `protocolVersion=2`, ITS-AID `140`, porta BTP `2007`, SHB e SSP versão 3.
2. A baseline executável é **Vanetza 26.02 / TS 103 301 V2.1.1**
   (`vanetza::asn1::Srem`). O gate `G-12.1-NORM` fecha com desvio documentado:
   o codec de produção **não** declara conformidade V2.3.1.
3. **`G-12.1-VANETZA`: manter o prefixo 26.02.** Não atualizar para 26.09:
   o upstream 26.09 passa 117/117 testes, mas a integração ns-3 falha na API
   V3 (`CertificateProvider` vs `v3::CertificateProvider` em
   `DefaultSignHeaderPolicy`) e por `-Werror=free-nonheap-object` com GCC 15;
   além disso `TS103301v211-SREM.asn` do 26.09 continua a ser V2.1.1 (hash
   `652bc65c…`), pelo que um upgrade não resolveria o schema V2.3.1.
4. Os bindings V2.3.1 gerados em `/tmp/opencode/srem-v231-gate-20261228` são
   **prova isolada**. Não podem ser incluídos no prefixo 26.02 nem ligados à
   biblioteca ou ao executável de produção. Qualquer uso futuro exige novo
   prefixo isolado, nova decisão e regressão completa.
5. `serviceProviderId`/`ocit`: o modelo neutro já tem
   `SremServiceProvider`/`requestor.serviceProvider` e o validador SSP compara
   país e identificador quando presentes, mas o codec de produção 26.02 não
   escreve nem lê `serviceProviderId` nem `ocit`. O probe V2.3.1 prova que
   estes campos são codificáveis/descodificáveis em UPER nos bindings
   isolados; a limitação de produção fica explícita e não é apresentada como
   conformidade V2.3.1.
6. Os gaps de enumeração extensível r5 (`BatteryStatus_EXTENSION_4`,
   `PriorityRequestType_EXTENSION_4`) ficam registados como limitação da
   toolchain de prova. Nenhum valor normativo foi adivinhado e nenhum fallback
   legado foi introduzido.
7. `SREM-35` continua **NOT ACCEPTED**: a validação PKI de resposta em
   produção permanece aberta, mesmo com o gate normativo encerrado com
   desvio. Interoperabilidade OTA, certificação ETSI e controlo real de
   semáforos continuam fora do âmbito.

## Evidência

- `scratch/docs/SREM/normative/V211_V231_COMPATIBILITY_REPORT.md`
- `scratch/docs/SREM/normative/evidence/asn1_audit.txt`
  (`SREM_ASN1_V231_HASH=PASS`, `ASN1_AUDIT=PASS`)
- `scratch/docs/SREM/normative/evidence/generation.txt`,
  `normalization.txt`, `compile.txt`, `link.txt`
- `scratch/docs/SREM/normative/evidence/positive_probe_runtime.txt`,
  `negative_probe_runtime.txt`, `probe_validation.txt`
  (`SREM_REQUESTOR_DESCRIPTION_UPER=PASS`,
  `SREM_NEGATIVE_CONFORMANCE=PASS`, `SREM_PROBE_VALIDATION=PASS`)
- `scratch/docs/SREM/normative/evidence/environment.txt`
  (`SREM_NORMATIVE_PROBE_EVIDENCE=PASS`)
- `scratch/docs/SREM/normative/probes/` e
  `scratch/docs/SREM/normative/scripts/`
- `scratch/vanetza_integration/srem/profile/srem_normative_profile.json`
- `scratch/test/Green/SREM/test_srem_normative_profile.py`
  (`SREM_NORMATIVE_PROFILE=PASS`, `SREM_ASN1_V231_HASH=PASS`)

## Consequências

1. O plano SREM mantém-se `PROPOSED`; o gate normativo 12.1.1 está fechado
   com desvio documentado e a PKI de resposta de produção continua aberta.
2. O perfil de produção descreve explicitamente a baseline V2.1.1/26.02 e a
   ausência de serialização de `serviceProviderId`/`ocit`.
3. Qualquer alteração futura para V2.3.1 exige: prefixo Vanetza compatível
   (ou bindings isolados aprovados), integração de provider/ocit no modelo e
   codec, resolução/verificação dos gaps de enum, repetição dos probes e da
   regressão completa, e novo registo de decisão.
4. Este registo não altera os gates SSEM nem os restantes protocolos da
   Etapa 12.
