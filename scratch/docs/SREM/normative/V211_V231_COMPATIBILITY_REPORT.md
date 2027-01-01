# Relatório de Compatibilidade Normativa ASN.1 — SREM TS 103 301 V2.1.1 ↔ V2.3.1

**Data:** 2026-12-29
**Branch:** `feat/srem-normative-gate-12-1-1-20261228`
**HEAD base:** `a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b` (PR #76)
**Âmbito:** gate `G-12.1-NORM` / `G-12.1-VANETZA`, apenas SREM (TS 103 301). Outros protocolos não são cobertos por este relatório.
**Decisão associada:** `scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md`

---

## 1. Resultado executivo

O gate `G-12.1-NORM` fica **encerrado com desvio documentado**. Os artefactos
oficiais V2.3.1 do SREM e respetivas dependências ETSI-ITS-DSRC/ETSI-ITS-CDD
foram obtidos, verificados por SHA-256 e comparados estruturalmente com a
árvore V2.1.1. Os bindings V2.3.1 foram gerados, normalizados, compilados e
executados **isoladamente** como prova de compatibilidade e constraints.

A biblioteca de produção **não** é atualizada: continua a usar o prefixo
Vanetza 26.02 e o módulo V2.1.1 `vanetza::asn1::Srem`. Não há ligação de
headers V2.3.1 à biblioteca 26.02, nem alegação de conformidade integral
V2.3.1 para o codec de produção. O gate `G-12.1-VANETZA` fica decidido por
manter o prefixo 26.02.

Marcadores observados na evidência versionada:

```text
SREM_ASN1_V231_HASH=PASS
ASN1_AUDIT_FAILURES=0
ASN1_AUDIT=PASS
SREM_REQUESTOR_DESCRIPTION_UPER=PASS
SREM_NEGATIVE_CONFORMANCE=PASS
SREM_PROBE_VALIDATION=PASS
SREM_NORMATIVE_PROBE_EVIDENCE=PASS
```

---

## 2. Artefactos normativos verificados (SHA-256)

Os cinco módulos oficiais V2.3.1 usados na cadeia SREM coincidem byte-a-byte
com `scratch/docs/SREM/normative/v231/` e com o manifesto oficial
`ASN1_V2.3.1/SHA256SUMS.txt` (10/10 verificados no pacote oficial):

| Módulo V2.3.1 | Ficheiro vendorizado | SHA-256 |
|---|---|---|
| `SREM-PDU-Descriptions` | `v231/SREM-PDU-Descriptions.asn` | `8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596` |
| `ETSI-ITS-DSRC` | `v231/DSRC.asn` | `c6c1de963ec43302da11aa491d8936d924e70a11f0d4732e23bcefde2e33339d` |
| `ETSI-ITS-DSRC-REGION` | `v231/DSRC-region.asn` | `55b2592f630a0104a2d03db7faebd387c50a4345471969585faafa621b67c55a` |
| `ETSI-ITS-DSRC-AddGrpC` | `v231/DSRC-addgrp-C.asn` | `a5a97244c826797fc7dab4cf506a04fd1ec6a6369c31a9315b4d6ee5a4146da5` |
| `ETSI-ITS-CDD` | `v231/ETSI-ITS-CDD.asn` | `5b256fd75281a1403d8c6293409d59096f946faefa784ff99461c98f2c7d72b6` |

A baseline V2.1.1 usa `v211/TS103301v211-SREM.asn` com hash
`652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf`,
igual ao módulo `TS103301v211-SREM.asn` do upstream Vanetza 26.09
(`12eb84d6fac022d1b5d942bad08707a0c9a1291a`, `project(Vanetza VERSION 26.09)`),
que portanto também não fornece V2.3.1. Os restantes hashes V2.1.1 estão em
`evidence/asn1_audit.txt` (7/7 PASS).

### 2.1 Discrepância documental do pacote oficial

O `README.md` do pacote oficial afirmava CDD “major version 4.4” e continha
o typo `ETADA_12_1_SREM_PLANO.md`, além de um caminho local de recovery e
estado desatualizado. O OID real do módulo `ETSI-ITS-CDD.asn` e o import de
`SREM-PDU-Descriptions.asn` são `major-version-4 (4) minor-version-1 (1)`
(CDD 4.1), não 4.4. O README do pacote foi corrigido no workspace e a
discrepância fica registada na auditoria:
`OFFICIAL_README_CDD_VERSION_DISCREPANCY=RESOLVED_TO_4.1_NOT_4.4`.

---

## 3. Auditoria estrutural V2.1.1 ↔ V2.3.1

A auditoria própria (`scripts/audit_asn1.py`) remove comentários e espaços,
extrai identificadores de módulo/OID/imports/definições e compara os pares.
Resultado completo em `evidence/asn1_audit.txt`.

| Módulo (V2.1.1 → V2.3.1) | OID V2.1.1 → V2.3.1 | Definições | Comuns | Alteradas | Adicionadas | Removidas |
|---|---|---|---|---|---|---|
| `SREM-PDU-Descriptions` → `SREM-PDU-Descriptions` | `... ts103301(103301) srem(3) version2(2)` → igual | 1 → 1 | 1 | 0 | 0 | 0 |
| `DSRC` → `ETSI-ITS-DSRC` | `iso(1) ... 19091 ... version2(2)` → `itu-t(0) ... ts103301(103301) dsrc(6) major-version-2(2) minor-version-1(1)` | 172 → 180 | 171 | 2 | 9 | 1 |
| `ITS-Container` → `ETSI-ITS-CDD` | `... 102894 cdd(2) version(2)` → `... 102894 cdd(2) major-version-4(4) minor-version-1(1)` | 135 → 339 | 134 | 58 | 205 | 1 |
| `REGION` → `ETSI-ITS-DSRC-REGION` | `iso(1) ... 19091 ... version2(2)` → `itu-t(0) ... dsrc(6) region(1) major-version-2(2) minor-version-1(1)` | 27 → 27 | 27 | 0 | 0 | 0 |
| `AddGrpC` → `ETSI-ITS-DSRC-AddGrpC` | `iso(1) ... 19091 ... version2(2)` → `itu-t(0) ... dsrc(6) addgrpc(0) major-version-2(2) minor-version-1(1)` | 25 → 25 | 25 | 0 | 0 | 0 |

### 3.1 SREM e imports

- O módulo `SREM-PDU-Descriptions` mantém nome, OID e a única definição
  `SREM ::= SEQUENCE { header ItsPduHeader, srm SignalRequestMessage }`.
- Os imports mudam de `DSRC`/`ITS-Container` para `ETSI-ITS-DSRC`/`ETSI-ITS-CDD`
  com os OIDs indicados acima. O import CDD é `ItsPduHeader`; o import DSRC é
  `SignalRequestMessage`. O símbolo V2.1.1 `DSRCmsgID` foi removido do módulo
  DSRC.

### 3.2 DSRC: alterações que tocam o perfil SREM

- `RequestorDescription`: os 9 campos raiz mantêm-se e, **depois do marcador
  de extensão `...`**, acrescenta:
  - `ocit OcitRequestorDescriptionContainer OPTIONAL` (já existia como
    extensão V2.2.1; passa a declarado opcional em V2.3.1);
  - `serviceProviderId Provider OPTIONAL` (novo em V2.3.1).
- `BasicVehicleRole`: acrescenta `tram(23)` depois de `...`; os valores
  0–22 mantêm-se.
- Definições adicionadas no DSRC (`9`): `LineNumber`,
  `OcitRequestorDescriptionContainer`, `PriorityLevel`, `ReportingPoint`,
  `RouteNumber`, `TourNumber`, `TrainLength`, `TransitDirection`, `VersionId`.
- `DSRCmsgID` é a única definição removida do DSRC.
- `SignalRequestList` mantém `SEQUENCE (SIZE(1..32)) OF SignalRequestPackage`;
  `RequestorDescription.regional` mantém `SEQUENCE (SIZE(1..4)) OF
  RegionalExtension {{Reg-RequestorDescription}} OPTIONAL`.

### 3.3 CDD: alteração estrutural alargada

O CDD V2.3.1 cresce de 135 para 339 definições: 205 adicionadas, 58 comuns
alteradas e 1 removida (`ProtectedZoneID`, substituída pela nova
`ProtectedZoneId`). Entre as alterações materiais para o SREM e para o
cabeçalho ITS:

- `ItsPduHeader`: `protocolVersion` passa de `INTEGER (0..255)` para
  `OrdinalNumber1B`; `messageID` → `messageId`; `stationID` → `stationId`.
- Novos tipos usados pela extensão de autorização V2.3.1:
  - `CountryCode ::= BIT STRING(SIZE(10))`;
  - `IssuerIdentifier ::= INTEGER(0 .. 16383)`;
  - `Provider ::= SEQUENCE { countryCode CountryCode, providerIdentifier
    IssuerIdentifier }`;
  - `StationId ::= INTEGER(0..4294967295)` (coexiste com `StationID`).
- Outras alterações registadas no diff detalhado: enums de causa/estado,
  `StationType`, `ProtectedZoneRadius` sem o valor nomeado `oneMeter`,
  renomes de campos (`ActionID.originatingStationId`, `CenDsrcTollingZoneID`)
  e atualização de intervalos/enums. O diff completo das 58 definições
  alteradas está em `evidence/asn1_audit.txt`, secção 3.

### 3.4 REGION e AddGrpC

`ETSI-ITS-DSRC-REGION` (27/27) e `ETSI-ITS-DSRC-AddGrpC` (25/25) não têm
definições alteradas, adicionadas ou removidas; apenas os nomes/OIDs dos
módulos e os imports para os módulos renomeados mudam. Em particular,
`BatteryStatus` e `PriorityRequestType` já eram `ENUMERATED` extensíveis na
baseline V2.1.1.

---

## 4. Toolchain, geração e compilação V2.3.1 isolada

- **asn1c:** `asn1c-NOGIT-2026-12-22` (r5), binário com SHA-256
  `5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96`.
- **Skeletons:** 294 ficheiros, 214 C; 213 objetos C ligados (excluído
  `converter-example.c`). Manifesto em `evidence/toolchain.sha256` (295
  linhas com o binário asn1c).
- **Geração raw:** comando relativo a partir de `/tmp/opencode` com os cinco
  inputs oficiais, `-fcompound-names -fincludes-quoted -no-gen-example
  -gen-UPER -R -S toolchain/skeletons`; resultado: 547 C + 548 H. O log
  contém 351 warnings conhecidos `Parameterized type REG-EXT-ID-AND-TYPE
  expected ... line 54/55 in inputs/DSRC.asn` (162 + 189), sem erro de
  geração.
- **Normalização:** `scripts/normalize_headers.py` produziu 547 C + 550 H;
  26 headers substituídos por forward declarations, 27 tipos regionais,
  `RegionalExtension-fwd.h`, `NodeOffsetPointXY-types.h` e inclusão
  preservada em `SignalControlZone.h`. Os 547 ficheiros C ficaram
  byte-idênticos entre raw e normalized.
- **Compilação:** GCC 15.2.0 compilou 547 objetos gerados + 213 objetos de
  skeleton + 2 objetos de probe, com `COMPILE_WARNINGS=0` e
  `COMPILE_ERRORS=0`; os dois binários foram ligados com `-lm`
  (`evidence/link.txt`).
- **Higiene:** `HOME_PATH_SCAN=PASS`; não existem caminhos absolutos de home
  nem nomes de utilizador nos logs, headers gerados ou manifesto de objetos
  versionado. A árvore gerada permanece apenas em
  `/tmp/opencode/srem-v231-gate-20261228` e é reproduzível pelo script
  versionado; não é ligada ao build de produção.

Contagens e hashes de objetos: `evidence/object_manifest.sha256` (762 linhas:
547 gerados + 213 skeletons + 2 probes), `evidence/binaries.sha256`,
`evidence/inputs.sha256`, `evidence/probe_sources.sha256`.

---

## 5. Probes de runtime V2.3.1

### 5.1 Probe positivo — `RequestorDescription` UPER

`probes/requestor_description_uper_probe.c` valida 7 vetores UPER:
`minimal`, `root_optionals`, `ocit_extension`, `provider_extension`,
`both_extensions`, `regional_addGrpC` e `combined`. Todos os 7 vetores
coincidem com `probes/expected_requestor_description_vectors.txt`, o
round-trip descodifica e revalida constraints na origem e no destino, e o
resultado é `REQUESTOR_DESCRIPTION_FAILURES=0` /
`REQUESTOR_DESCRIPTION_UPER=PASS`. Isto prova codificação/descodificação
V2.3.1 das extensões `ocit` e `serviceProviderId`, além dos campos raiz e
regionais.

### 5.2 Probe negativo — constraints, cardinalidades e extensibilidade

`probes/negative_conformance_probe.c` acumula falhas explicitamente e cobre:

- **Escalares inválidos (13 rejeições esperadas):** `TemporaryID` com tamanho
  3/5; `CountryCode` com 9/11 bits e `bits_unused=8`; `StationID` e
  `StationId` acima de `2^32-1`; `IssuerIdentifier` acima de 16383 e abaixo
  de 0; `FuelType` acima de 15 e abaixo de 0; `Provider` com issuer inválido;
  `RequestorDescription` com `stationID` inválido. Todos foram rejeitados por
  `asn_check_constraints` e pela codificação UPER.
- **Controlo positivo:** `CountryCode` de 10 bits é aceite, codificado,
  descodificado e revalidado (`COUNTRY_CODE_10_BITS_ROUNDTRIP=PASS`).
- **Cardinalidade:** `RequestorDescription.regional` SIZE(1..4) rejeita 0 e 5,
  aceita e faz round-trip com 1 e 4; `SignalRequestList` SIZE(1..32) rejeita
  0 e 33, aceita e faz round-trip com 1 e 32
  (`RUNTIME_CARDINALITY_GAP_CANDIDATE` ausente; `RUNTIME_CARDINALITY_GAPS=0`).
- **Gap de enumeração extensível (2, reportados sem esconder):**
  `BatteryStatus_EXTENSION_4` e `PriorityRequestType_EXTENSION_4` são
  rejeitados pela constraint e pelo encode UPER da geração r5
  (`ENUM_EXTENSION_RUNTIME_GAP=...:CONSTRAINT=REJECT:UPER=REJECT`,
  `ENUM_EXTENSION_RUNTIME_GAPS=2`). Ambos os tipos são `ENUMERATED` com `...`
  em V2.1.1 e V2.3.1; o gap é da tabela de extensão de enum nativo gerada
  pela toolchain r5, não uma diferença de schema. O probe de validação
  reporta-o separadamente e não o transforma em PASS silencioso.
- **Resultado agregado:** `NEGATIVE_CONFORMANCE_FAILURES=0`,
  `NEGATIVE_CONFORMANCE=PASS`, `SREM_PROBE_VALIDATION=PASS` (ver
  `evidence/negative_probe_runtime.txt` e `evidence/probe_validation.txt`).

---

## 6. Decisão, consequências e limitações

1. **Baseline executável:** produção mantém Vanetza 26.02 / TS 103 301
   V2.1.1 (`asn1LocalHash=652bc65c…`) e `vanetza::asn1::Srem`. O prefixo 26.09
   não é adotado: o build/ctest upstream 26.09 passa 117/117, mas a integração
   ns-3 falha na API V3 (`CertificateProvider` vs
   `v3::CertificateProvider` em `DefaultSignHeaderPolicy`) e por
   `-Werror=free-nonheap-object` com GCC 15; além disso o 26.09 ainda usa o
   módulo SREM V2.1.1, não V2.3.1.
2. **V2.3.1 é prova isolada:** bindings e probes V2.3.1 provam hashes,
   imports, estrutura, constraints e UPER; não ficam ligados à biblioteca
   26.02 nem ao executável de produção.
3. **Sem alegação de conformidade V2.3.1:** o codec de produção não
   transporta `serviceProviderId` nem `ocit`; o modelo neutro tem
   `SremServiceProvider`/`requestor.serviceProvider` e o validador SSP compara
   país/identificador quando presentes, mas o codec 26.02 não serializa esses
   campos ASN.1. Esta limitação fica explícita no perfil, na decisão e no
   plano. `ocit` não faz parte do modelo neutro de produção.
4. **Gaps de runtime:** o gap de extensão de enum r5 (2 casos) fica
   documentado; qualquer futura adoção de bindings V2.3.1 em produção exige
   resolver/verificar esse gap, integrar a semântica de provider/ocit e
   repetir estes probes e a regressão.
5. **Fora do âmbito:** interoperabilidade OTA, certificação ETSI, PKI de
   resposta em produção e controlo real de semáforos não são fechados por
   este gate.

---

## 7. Evidência e reprodutibilidade

Versionado neste repositório:

- `scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md` — decisão
  escrita de schema/prefixo;
- `scratch/docs/SREM/normative/v211/` e `v231/` — módulos oficiais
  vendorizados;
- `scratch/docs/SREM/normative/scripts/audit_asn1.py` — auditoria de hashes,
  OIDs, imports e diff;
- `scratch/docs/SREM/normative/scripts/normalize_headers.py` — normalização
  reproduzível de headers r5;
- `scratch/docs/SREM/normative/scripts/collect_probe_evidence.py` — recolha
  reproduzível (gera, normaliza, compila, liga, executa e valida; verifica o
  hash do asn1c);
- `scratch/docs/SREM/normative/scripts/validate_probes.py` — validação
  automática dos outputs;
- `scratch/docs/SREM/normative/probes/` — probes e vetores esperados;
- `scratch/docs/SREM/normative/evidence/` — `asn1_audit.txt`,
  `generation.txt`, `normalization.txt`, `compile.txt`, `link.txt`,
  `positive_probe_runtime.txt`, `negative_probe_runtime.txt`,
  `probe_validation.txt`, `environment.txt` e manifestos SHA-256.

Reprodução (toolchain r5 fornecida externamente; o script valida o SHA-256
do binário e usa apenas caminhos relativos dentro do diretório de trabalho):

```bash
python3 scratch/docs/SREM/normative/scripts/collect_probe_evidence.py \
  --asn1c <toolchain-r5>/asn1c \
  --skeletons <toolchain-r5>/skeletons \
  --work-dir /tmp/opencode/srem-v231-gate-20261228 \
  --evidence-dir scratch/docs/SREM/normative/evidence \
  --jobs 16
```

Resultado esperado: `SREM_NORMATIVE_PROBE_EVIDENCE=PASS`, com
`ASN1C_SHA256=5255c65ce40345b7524641ee66a8860ad308441a94d7713a84f83ee4623fcd96`,
`RAW_C_FILES=547`, `NORMALIZED_H_FILES=550`, `COMPILE_ERRORS=0` e
`SREM_PROBE_VALIDATION=PASS`.
