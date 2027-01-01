# ETAPA 12.1 - SREM Source Evidence

- Baseline operacional: `origin/main` `a53fa4e9e4874a0e836165be0c489fb2aa0f7e4b`
  (merge do PR #76), branch de trabalho
  `feat/srem-normative-gate-12-1-1-20261228`, decisão de 2026-12-29.
- O baseline histórico de anexo `1266d8a264b3beb58c1854a54deca6d51d05309d` não é
  o HEAD atual; o snapshot de 2026-11-29 permanece preservado no plano.
- A worktree contém alterações SREM/SSEM e trabalho externo pré-existente
  (incluindo `scratch/CMakeLists.txt`, `v2x_analyzer`, novos testes e
  integrações); todas as alterações fora do âmbito SREM são preservadas e não
  são incluídas no commit deste gate.
- Gate normativo `G-12.1-NORM`/`G-12.1-VANETZA` (tarefa 12.1.1) encerrado com
  desvio documentado em
  `scratch/docs/SREM/ETAPA_12_1_NORMATIVE_BASELINE_DECISION.md`.
  - Referência normativa declarada: ETSI TS 103 301 V2.3.1 (2026-04).
  - Baseline executável: TS 103 301 V2.1.1 em Vanetza 26.02
    (`vanetza::asn1::Srem`), hash local
    `652bc65ced1c42c62d5c93d3959557b5457271c0c36419fcd78327d3b0081abf`.
  - Hash oficial V2.3.1: `8381a329ed5259679bacc1919b8de16976d057828217d04a10a3b6946aa59596`;
    os cinco módulos V2.3.1 foram verificados por SHA-256 e a auditoria
    estrutural terminou `SREM_ASN1_V231_HASH=PASS` / `ASN1_AUDIT=PASS`.
  - Bindings V2.3.1 gerados, normalizados, compilados e executados em
    isolamento (`SREM_NORMATIVE_PROBE_EVIDENCE=PASS`,
    `SREM_PROBE_VALIDATION=PASS`); não ligados à biblioteca 26.02 nem ao build
    de produção.
  - Decisão de prefixo: manter 26.02; o upstream 26.09 passa 117/117 mas falha
    a integração ns-3 na API V3 e por `-Werror=free-nonheap-object` com GCC 15,
    e o seu módulo SREM continua a ser V2.1.1 (mesmo hash `652bc65c...`).
- Limitações explícitas: o codec de produção 26.02 não serializa
  `serviceProviderId` nem `ocit`; o modelo neutro tem `SremServiceProvider` e o
  validador SSP compara país/identificador quando presentes. A toolchain r5
  rejeita os valores de extensão 4 de `BatteryStatus` e `PriorityRequestType`
  (2 gaps reportados). Não há alegação de conformidade V2.3.1 para produção.
- Evidência normativa versionada em:
  `scratch/docs/SREM/normative/V211_V231_COMPATIBILITY_REPORT.md`,
  `scratch/docs/SREM/normative/evidence/`,
  `scratch/docs/SREM/normative/probes/` e
  `scratch/docs/SREM/normative/scripts/`.
- Perfil normativo: `scratch/vanetza_integration/srem/profile/srem_normative_profile.json`.
- Implementação neutra SREM, lifecycle, envelope determinístico, transporte,
  replay, RX pipeline, SSP validator e classificação PacketContext mantêm-se
  cobertos pela evidência histórica em `scratch/test/Green/SREM/evidence/`.
- `SREM-35` continua NOT ACCEPTED enquanto a validação PKI de resposta em
  produção estiver aberta; não há alegação de conformidade OTA ou controlo real.
