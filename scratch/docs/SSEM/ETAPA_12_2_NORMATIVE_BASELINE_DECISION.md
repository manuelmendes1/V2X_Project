# ETAPA 12.2 — decisão de baseline normativo SSEM

**Estado:** decisão aprovada pelo mantenedor em 2026-12-14
**Gate:** 12.2.1 — encerrado com desvio documentado
**Baseline:** módulo ASN.1 SSEM instalado com o Vanetza 26.02 (TS 103 301 V2.1.1)

## Contexto

O plano `ETAPA_12_2_SSEM_PLANO.md` exige TS 103 301 V2.3.1 e bloqueia
qualquer implementação até obter o módulo ASN.1 publicado e comparar hashes.
O ambiente local apenas dispõe do módulo instalado com Vanetza 26.02, cujo
hash upstream registado no plano é `802c6fe5...` (V2.1.1). Não foi obtido um
módulo V2.3.1 com proveniência verificável.

O mantenedor aprovou usar o módulo instalado como baseline de implementação,
com as limitações abaixo. Isto não é uma declaração de conformidade com
V2.3.1.

## Decisão

1. O codec SSEM usa `vanetza::asn1::Ssem` e o prefixo instalado (26.02).
2. O perfil de comunicação é `messageId=10`, `protocolVersion=2`, AID 637,
   BTP 2008, SHB/ITS-G5 — conforme o plano, mas com o ASN.1 V2.1.1 instalado.
3. O gateway de correlação SREM↔SSEM implementado na Etapa 12.1 é mantido;
   a correspondência semântica com V2.3.1 fica por validar quando o módulo
   publicado estiver disponível.
4. Nenhum valor normativo desconhecido foi adivinhado; nenhum fallback
   legado foi introduzido.

## Evidência

- `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.cc`
- `scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h`
- `scratch/test/Green/SSEM/test_ssem_uper_codec.py` (round-trip e truncamento)
