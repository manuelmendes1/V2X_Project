# Proposta de especificação — consolidação do V2X e fronteira MQTT

Estado: proposta aprovada em 27 de novembro de 2026. A Fase 0 foi consolidada no commit local `b9765d0445d5def701a65c05cabffae99097ab1b`; o corpo abaixo preserva a baseline de design aprovada. Data: 27 de novembro de 2026.

## 1. Objetivo

Transformar o estado atual `e3da0b6` + working tree numa plataforma V2X reproduzível, testável e cientificamente credível. A implementação é híbrida e faseada:

- Fase 1: consolidar o simulador ns-3/SUMO/Vanetza.
- Fase 2: acrescentar aplicação exterior e MQTT desacoplado.

## 2. Não objetivos

- Não inserir MQTT no caminho crítico de CAM/DENM/SPATEM/CPM/VAM.
- Não apresentar a ponte UDP como prova de ITS-G5 nativo.
- Não anunciar VAM como operacional sem signer, AID 638, TX e RX verificados.
- Não reutilizar logs de 26/11 como evidência do estado atual.
- Não aplicar o ramo C-02 ou publicar o working tree sem revisão.
- Não expandir o escopo para uma aplicação de produção antes de fechar a Fase 1.

## 3. Alternativas consideradas

### Alternativa A — Estabilizar apenas o simulador

**Descrição:** corrigir identidade, tempo, CRL, TX, testes, CI e runtime; adiar aplicação/MQTT.

**Vantagens:** menor superfície, foco científico, menor risco de acoplamento.

**Desvantagens:** não entrega a aplicação exterior pedida; integração futura continua sem contrato.

**Avaliação:** tecnicamente segura, mas incompleta face ao objetivo híbrido.

### Alternativa B — Híbrido por fases, recomendada

**Descrição:** executar a Alternativa A até um gate de maturidade; depois introduzir snapshot, fila limitada, MQTT TLS/ACL e aplicação exterior.

**Vantagens:** preserva determinismo e segurança; entrega valor incremental; permite validar MQTT sem contaminar o core.

**Desvantagens:** exige disciplina de faseamento e dois conjuntos de testes.

**Avaliação:** recomendada por minimizar risco e maximizar reversibilidade.

### Alternativa C — Aplicação MQTT/NAP primeiro

**Descrição:** ligar tópicos `vanetza/in/out` ao core e construir a aplicação sobre essa integração.

**Vantagens:** prototipagem exterior rápida.

**Desvantagens:** personificação, injeção, jitter, duplicação, backpressure, broker anónimo, payload frágil e quebra de reprodutibilidade.

**Avaliação:** rejeitada. O `vanetza-nap` é referência e peer opcional, não fundação do caminho crítico.

## 4. Decisões propostas

### ADR-001 — Transporte

Manter a ponte UDP científica explícita na Fase 1, com limites e conclusão TX correta. Preparar separadamente validação com access ns-3 802.11p ou peer `vanetza-nap` isolado. Não reivindicar interoperabilidade sem stack externo.

### ADR-002 — MQTT

Adotar export-only best-effort na primeira entrega da Fase 2. Snapshot imutável, fila limitada, QoS 1, `retain=false`, TLS mútuo e ACL. Persistência durável fica fora do core e é adicionada apenas se um requisito de auditoria a justificar. Ingestão externa é allowlisted e limitada ao plano de controlo.

### ADR-003 — Git

Usar `main=e3da0b6` como base pública e consolidar o trabalho local numa branch de integração revisável. Incluir fontes, CMake, testes e documentação. Tratar C-02 como proposta separada, rebasear e comparar. Nenhuma escrita Git/remota ocorre antes de aprovação.

## 5. Arquitetura da Fase 1

### 5.1 Entrada e sincronização

- SUMO/TraCI permanece como fonte de mobilidade.
- Um gate de ingestão valida origem, token/HMAC, tamanho e `MSG_TRUNC`.
- O tempo SUMO lógico, o tempo ns-3 e o tempo ITS são domínios separados.
- O primeiro snapshot SUMO é aplicado antes da criação do runtime.

### 5.2 Core de serviços

- `SimulationController` agenda CAM, DENM, SPATEM, CPM e VAM.
- Cada serviço possui builder, codec, transporte, RX, replay e entrega próprios.
- O core não conhece broker, aplicação exterior ou NAP.
- VAM fica desativado até existir perfil AID 638 completo.

### 5.3 Gates de identidade e tempo

- O resultado V3 inclui `certificateId`/hash e identidade ITS-S autorizada.
- O pipeline compara essa identidade com `stationId`/MID resolvido.
- CAM e DENM usam `itsStartTime + elapsed`, com overflow e conversão testados.
- O freshness é verificado antes do decode/entrega.

### 5.4 PKI e CRL

- Domínios Vehicle, SPATEM, CPM e, se implementado, VAM.
- Root→AA→AT/RSU com AIDs explícitos.
- CRL assinada, limitada, validada e com `nextUpdate`.
- Reload atómico antes da expiração; ausência de CRL válida é fail-closed.
- Paths canónicos, sem symlinks, ficheiros regulares e tamanho limitado.

### 5.5 Transporte e conclusão TX

- BTP-B e GeoNet continuam como envelopes.
- Access UDP continua como modelo científico na Fase 1.
- O ciclo TX distingue `accepted`, `queued`, `completed` e `failed`.
- Só conclusão pretendida atualiza baseline, repetições e anti-duplicado.
- DCC e replay têm capacidade, TTL e drops observáveis.

### 5.6 Observabilidade

- Schema de eventos versionado.
- Analyzer multi-serviço com conectividade, duplicados, erros, identidade, verificação e deadlines.
- Logs não incluem chaves, tokens ou payloads sensíveis desnecessários.

## 6. Arquitetura da Fase 2

### 6.1 Snapshot de eventos

Cópia imutável criada após decisão TX/RX. Campos mínimos:

- `schemaVersion`;
- `sequence`;
- `simTime`;
- `stationId`;
- `messageType`;
- `itsAid`;
- resultado de verificação;
- proveniência do cenário.

O snapshot não contém chaves privadas, tickets de assinatura ou material que permita personificar uma estação.

### 6.2 ExportAdapter

- Publicação local não bloqueante.
- Fila limitada global e por tópico.
- Política de drop/stale por tipo de evento.
- Contadores de overflow, stale e duplicados.
- Nenhuma espera síncrona por PUBACK no event loop ns-3.

### 6.3 Broker e exporter

- Broker em rede/namespace isolado.
- TLS mútuo, autenticação e ACL por tópico/identidade.
- QoS 1 e `retain=false`.
- Sequência/idempotência para duplicados; não se promete exactly-once.
- Payload limitado e reconexão testada.

### 6.4 Aplicação exterior

- Serviço separado que subscreve, valida, persiste e expõe API.
- HMI/dashboard consome dados atuais e históricos distinguidos.
- Persistência e retenção pertencem à aplicação, não ao core.

### 6.5 Ingressão

- Apenas comandos de cenário/observabilidade.
- Schema, tamanho, taxa e allowlist.
- Sem acesso direto a encoders, signers ou credenciais.
- Mensagens V2X externas, se necessárias, usam processo NAP separado.

## 7. Fluxos de dados

### TX

`SUMO validado → controller → serviço → codec → gates identidade/tempo/CRL → BTP/GeoNet → DCC → access → conclusão TX → analyzer`.

### RX

`access → GeoNet/BTP → verificação V3 → gate identidade/tempo/CRL → decode → replay → entrega → analyzer`.

### Exportação MQTT

`TX concluído/RX verificado → snapshot → fila limitada → exporter → broker TLS/ACL → aplicação exterior`.

### Ingressão

`aplicação → broker TLS/ACL → IngressAdapter → validação/allowlist → plano de controlo`.

Não existe fluxo MQTT→encoder ou MQTT→deadline de serviço.

## 8. Política de erros e falhas

| Falha | Resposta obrigatória |
|---|---|
| Certificado de outra estação | Rejeitar antes do decode/entrega; registrar mismatch |
| Tempo ITS fora da janela | Rejeitar; registrar freshness failure |
| CRL expirada ou inválida | Falhar fechado; não usar lookup antigo |
| DCC/socket rejeita TX | Marcar `failed`; não consumir retry/baseline |
| Fila DCC cheia | Drop por prioridade/lifetime; contador explícito |
| Replay saturado | Evicção/TTL; contador explícito |
| Datagrama SUMO inválido | Rejeitar; contador de origem/tamanho/token |
| Broker MQTT desligado | Core continua; fila acumula até limite; drops contados |
| Fila MQTT cheia | Drop/stale; nunca bloquear o event loop |
| Aplicação exterior indisponível | Core e analyzer continuam |
| Peer NAP falha | Core continua; interoperabilidade marcada como não testada |

## 9. Modelo de segurança

- Confiança ancorada em Root por domínio.
- AID e perfil explícitos; V2 e AID desconhecido rejeitados.
- Identidade do certificado vinculada à estação autorizada.
- Tempo, localização e CRL verificados continuamente.
- Strict decap no GeoNet.
- Nenhum fallback dummy em perfil estrito.
- MQTT com mTLS/ACL; broker anónimo proibido.
- Segredos fora de logs, commits e artefactos de auditoria.
- Retenção e purga de chaves de teste definidas.

## 10. Estratégia de verificação

### 10.1 Testes estáticos e unitários

- CMake, paths, ports/AIDs, schema e contratos.
- Relógio ITS, identidade, replay, filas e parser.

### 10.2 Testes de contrato

- UPER CAM/DENM/SPATEM/CPM/VAM.
- Envelope V3, BTP e GeoNet.
- AsyncAPI/JSON Schema MQTT.

### 10.3 Integração PKI/CRL

- Positivo, ticket errado, expirado, revogado, AID errado, path inválido e `nextUpdate`.

### 10.4 E2E

- Cada serviço e coexistência.
- TX/RX/DELIVER/DROP, identidade, certificado e hashes.
- Dois runs limpos equivalentes.

### 10.5 Carga e interoperabilidade

- DCC, densidade, atraso, overflow e colisão.
- Peer/stack externo e captura.

### 10.6 Isolamento MQTT

- Broker ligado, desligado e saturado.
- Contadores críticos e deadlines idênticos.
- Fila cheia não bloqueia o core.

## 11. Critérios de aceitação da Fase 1

1. Clone limpo contém fontes, CMake, testes e launcher.
2. Build limpo e All/Green/Red/analyzer passam.
3. Ticket A no endpoint B falha nos quatro serviços.
4. Época ITS deslocada e overflow são corretos.
5. CRL expirada sem refresh falha fechado.
6. Falha DCC/socket não altera lifecycle.
7. CAM não tem trailing bytes.
8. Replay/DCC/SUMO têm limites e rejeição explícita.
9. Dois runs com o mesmo manifesto têm contadores lógicos equivalentes.
10. Nenhuma alegação de interoperabilidade sem peer/captura.

## 12. Critérios de aceitação da Fase 2

1. Broker desligado/saturado não altera o core.
2. Fila MQTT limitada e drops visíveis.
3. mTLS/ACL e schema versionado passam.
4. Payload inválido, tópico desconhecido e identidade forjada são rejeitados.
5. Aplicação exterior persiste e trata duplicados.
6. Nenhuma edge MQTT→serviço crítico.
7. NAP, se usado, é isolado, versionado e não afeta deadlines.

## 13. Rollout e rollback

### Rollout

- Fases pequenas e reversíveis.
- Cada alteração tem teste negativo e verificação.
- Branch de integração por fase.
- CI e artefactos obrigatórios antes de merge.
- MQTT entra apenas após o gate da Fase 1.

### Rollback

- Reverter commit de integração, sem tocar em `main` diretamente.
- Desativar exporter MQTT por configuração; core continua.
- Desativar NAP/peer por configuração; core continua.
- Restaurar CRL anterior apenas se ainda válida e assinada.
- Manifesto e hashes permitem identificar exatamente o estado revertido.

## 14. Riscos residuais aceites

- A ponte UDP não prova ITS-G5 nativo.
- MQTT best-effort pode perder eventos quando o broker está indisponível.
- O perfil CPM/DENM pode permanecer estreito se documentado e testado.
- VAM pode permanecer desativado até haver requisito e perfil completos.
- A calibração de limites de fila e payload depende de medição.

## 15. Aprovação solicitada

O utilizador deve aprovar ou ajustar:

1. ADR-001: ponte UDP científica na Fase 1.
2. ADR-002: MQTT export-only na Fase 2.
3. ADR-003: `main` + branch de integração canónica.
4. Ordem do roadmap e primeiro pacote de trabalho da Fase 0.
5. Autorização para elaborar o plano detalhado de implementação com TDD e revisões independentes.

A aprovação foi registada e a Fase 0 produziu o commit local `b9765d0445d5def701a65c05cabffae99097ab1b` na branch `integration/v2x-consolidation-phase0`. Nenhum push ou alteração remota foi efetuado. As fases seguintes continuam sujeitas aos gates do roadmap e à confirmação de cada integração local.
