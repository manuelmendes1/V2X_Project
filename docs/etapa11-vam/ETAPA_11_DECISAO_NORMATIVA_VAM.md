---
title: "ETAPA 11 — decisão normativa VAM: perfil publicado e baseline de geração"
status: "DECIDED_WITH_SCOPE_LIMIT"
type: "NORMATIVE DECISION RECORD"
date: 2026-12-12
baseline: "96ad2ea"
---

# Decisão normativa VAM

## Decisão

A referência normativa do serviço continua a ser **ETSI TS 103 300-3 V2.3.1**
com o módulo VAM do Anexo A (OID `3.1`) e **CDD V2.1.1/OID `3.1`**, conforme
`scratch/docs/VAM/Etapa/ETAPA_11_1_AUDITORIA_CLOSEOUT.md` (11.1-B1). Essa é a
decisão de perfil, AID, SSP e semântica de geração/receção.

A cadeia de geração ASN.1/UPER validada na recuperação WCOMP usa os inputs
oficiais **V2.4.1** com hashes em
`docs/etapa11-vam/wcomp-recovery-20261211/normative/`. Esses inputs são
evidência de que o compilador gera e aplica constraints `WITH COMPONENTS`,
não uma alteração automática da edição normativa declarada.

O prefixo Vanetza de produção usa CDD V2.4.1/OID `4.3`, uma adaptação local
já identificada em 11.1. A compatibilidade semântica entre o perfil V2.3.1 e
esse prefixo é mantida pelo validador explícito do projeto
(`vam_header_validator.cc`) e pelos testes de constraints, não pela suposição
de que os OIDs são idênticos.

## Consequências

1. Não alterar a matriz de decisões 11.1 sem nova auditoria ETSI.
2. Não apresentar V2.4.1 como conformidade normativa; apresentá-la como
   baseline de geração/codec com hashes e fixture de runtime.
3. Qualquer mudança futura para V2.4.1 exige: comparação OID/imports,
   regeneração do prefixo, reexecução das suítes e novo registo de decisão.
4. A limitação de interoperabilidade entre edições permanece explícita no
   closeout v2; não é uma falha funcional do baseline local.

## Evidência

- `scratch/docs/VAM/Etapa/ETAPA_11_1_AUDITORIA_CLOSEOUT.md:337-348,565-599`
- `docs/etapa11-vam/wcomp-recovery-20261211/ASN1C-CHECKPOINT.txt`
- `certificates/VAM/manifest/vam-profile.sha256`
