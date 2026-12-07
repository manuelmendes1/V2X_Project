# C-02 — Reconciliação da segurança ETSI TS 103 097 V3

**Data da reconciliação:** 2026-12-07  
**Baseline validada:** `main` em `54938d5c624e1d6f0dccfc65014124a3ef40b00f`  
**Branch desta reconciliação:** `integration/c02-security-reconciliation`  
**Decisão:** integração funcional por equivalência na implementação atual; não importar em bloco os commits históricos de C-02.

## 1. Objetivo e conclusão

A antiga branch `fix/c-02-unified-etsi-v3-security` foi criada para consolidar a segurança ETSI V3: assinatura e verificação reais, seleção estrita por AID/perfil, ausência de fallbacks dummy ou self-signed, validação de identidade e integração de PKI para os serviços.

A comparação feita antes desta reconciliação mostrou que a branch antiga terminava em `86f05f937d9a6a1fb5b40d2cf6847dc202987546`, tinha 10 commits que não pertenciam à ancestralidade de `main`, enquanto `main` já tinha avançado 64 commits desde o merge-base `094989d821838a0a3cfd76c45994887e564ec1d7`. O PR histórico #41 estava fechado e não merged.

A versão atual de `main` contém uma implementação posterior e mais abrangente dos objetivos funcionais de C-02. A decisão é, portanto, **não fazer merge integral nem cherry-pick em bloco da branch antiga**. Isso evitará substituir código mais recente de segurança, CRL, identidade e VAM por versões históricas.

A reconciliação funcional fica validada pela baseline e pela suite atual descritas abaixo. Este registo não afirma que o histórico Git da branch antiga foi integrado.

## 2. Mapeamento dos objetivos C-02 para a implementação atual

| Objetivo histórico | Implementação/validação atual | Estado |
|---|---|---|
| Assinatura e verificação ETSI V3 para CAM (AID 36) | Perfil vehicle V3, dispatch estrito e validação runtime de identidade | Validado |
| Verificação V3 para DENM (AID 37), sem bypass | Verificação real e rejeição quando a PKI não está configurada | Validado |
| Signer/verifier dedicados para SPATEM (AID 137) | Perfil RSU-SPATEM, assinatura real, dispatcher comum e CRL própria | Validado |
| CPM (AID 639) com perfil e domínio RSU próprios | Perfil CPM, dispatch e matriz de identidade/CRL | Validado nos testes de segurança; não equivale a prova de cenário rádio multi-nó |
| Rejeitar envelopes V2 e perfis/AIDs desconhecidos ou não configurados | Version gate V2/V3 e dispatcher fail-closed | Validado |
| Não usar dummy signer, self-signed fallback ou PKI implícita | Contratos do signer e testes de rejeição sem PKI | Validado |
| Vincular a identidade do certificado à estação de origem | Matriz runtime de identidade: identidade em falta, não registada, mismatch e AA revogada | Validado |
| Validar tickets de assinatura por aplicação | Contratos de autorização por AID e signer vehicle | Validado |
| Integrar revogação/CRL nos perfis | Gestão, parsing OER, persistência, validade, raiz esperada, isolamento de domínio e rejeição fail-closed | Validado para os domínios cobertos pela suite |
| VAM AID 638 | AID 638 já tem rota V3 explícita no domínio de confiança vehicle, SSP normativo e teste real de assinatura/verificação | Parcial relativamente ao serviço VAM completo; ver limites |

### Limite específico de VAM

A implementação atual encaminha VAM (AID 638) através do domínio de confiança vehicle. O issuer de teste emite o AID 638 com SSP normativo e a suite comprova assinatura/verificação V3 real. Isto **não** demonstra ainda um domínio PKI VRU/VAM dedicado nem o ciclo completo do VAM Basic Service através do runtime ns-3, BTP/GN, Access, TX completion, RX, plausibility, replay e LDM. Esses elementos permanecem no âmbito de `ETAPA_11_VAM_PLANO(2).md`.

## 3. Evidência de validação na baseline

Todos os resultados abaixo foram obtidos localmente na branch `integration/c02-security-reconciliation`, cuja HEAD era exatamente `54938d5c624e1d6f0dccfc65014124a3ef40b00f`. A árvore estava limpa antes da criação deste registo documental.

### Build

Comando:

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
```

Resultado: **PASS**, limpeza e reconstrução de 1149 artefactos, incluindo o link do executável de produção `build/scratch/ns3.47-v2x_sumo-default`.

O build do helper de testes foi necessário após o `--clean-first`:

```bash
ninja -C cmake-cache -j2 v2x_test_pki_issuer
test -x build/scratch/v2x_test_pki_issuer
```

Resultado: **PASS**. A compilação emitiu avisos de depreciação OpenSSL 3.0 para APIs `EC_KEY_*`; não foram erros e não impediram o link.

### Suite RED/SECURITY

Comando:

```bash
python3.14 -m unittest discover -s scratch/test/Red/Security -p 'test_*.py' -v
```

Resultado: **89 testes executados, 0 falhas, 0 erros**.

A execução incluiu, entre outros:
- dispatch/version gate e rejeição fail-closed para AID 36, 37, 137, 638, 639 e AID desconhecido;
- assinatura/verificação SPATEM com PKI real de teste, incluindo AID incorreto, AA revogada e mensagem adulterada;
- matriz de identidade e CRL para CAM, DENM, SPATEM e CPM;
- lifecycle/configuração de CRL, parsing e round-trip OER, persistência e rejeição de entradas inválidas;
- issuer PKI, incluindo emissão de perfil VAM AID 638 com SSP normativo;
- assinatura/verificação VAM V3 com PKI real de teste e rejeição de perfil CAM-only.

### Suite Green

Comando:

```bash
python3.14 scratch/test/run_tests.py
```

Resultado: **81 testes executados, 0 falhas, 0 erros**. Este runner cobre os testes Green que descobre; não deve ser interpretado como substituto da suite RED/SECURITY.

## 4. Limites da evidência

Os resultados acima demonstram build do alvo de produção, testes unitários/contratuais, harnesses C++ com assinatura/verificação criptográfica real e testes runtime de dispatch, identidade e CRL. Não demonstram, por si só:

1. um cenário ns-3 multi-nó completo com transmissão/receção rádio para todos os AIDs;
2. um domínio PKI VRU/VAM dedicado;
3. o VAM Basic Service completo, incluindo triggers, geração, BTP/GN, Access TX, RX, plausibility, replay e entrega ao LDM;
4. validação de produção baseada apenas nos harnesses de teste ou na emissão de fixtures.

Estas limitações não reabrem os objetivos C-02 cobertos pela suite; delimitam o que permanece por demonstrar nas etapas subsequentes, em especial no plano VAM.

## 5. Estado de integração e próximos passos

- A implementação C-02 evoluída é considerada funcionalmente reconciliada com a baseline atual de `main`, dentro dos limites de evidência acima.
- A branch histórica `fix/c-02-unified-etsi-v3-security` deve permanecer como referência histórica até à aceitação deste registo; não deve ser merged nem cherry-picked em bloco.
- Esta branch contém apenas este registo de reconciliação, criado sobre `54938d5`; não altera código de produção.
- Após revisão/integração deste documento, a atividade avança para a revalidação da fase 11.0 de `ETAPA_11_VAM_PLANO(2).md` sobre o novo HEAD de `main`. Evidência histórica do plano VAM deve ser revalidada quando depender da baseline anterior.
