---
title: "Etapa 12.0 — Fundação Compartilhada — Plano de Implementação e Validação"
status: "PROPOSED"
type: "SHARED FOUNDATION IMPLEMENTATION AND VALIDATION PLAN"
date: 2026-12-27
project: "ns-3.47 + Vanetza + SUMO V2X Integration"
stage: "ETAPA 12.0"
scope: "Baseline, compatibilidade Vanetza, ProtocolDescriptor, segurança, LDM, analyzer, harness e serviços transversais"
spec_master: "[[ETAPA_12_ROADMAP_V2X_RELEASE2]]"
baseline_commit_observed: "b6a78d49351d0db6df5aa82a63dc5747626ad2fe"
baseline_commit_spec_snapshot: "8e061910929c8888a692d84101d426bafb8e9cc4"
baseline_branch: "feat/ssem-e2e-closeout-12-2-15-17-20261225"
baseline_worktree: "DIRTY — alterações SREM/SSEM, evidência e planos; 20 paths alterados/não rastreados observados em 2026-12-27"
installed_vanetza_prefix: "/home/mmendes/opt/vanetza-cpm-gcc11"
installed_vanetza_version_declared: "26.02 — confirmado pelo prefixo e build de integração; gate de atualização 26.09 não passou"
upstream_vanetza_commit: "12eb84d6fac022d1b5d942bad08707a0c9a1291a"
upstream_vanetza_version: "26.09"
previous_stage: "ETAPA 11 — VAM / DONE_WITH_SCOPE_LIMITS / TX-RX validado"
next_stage: "ETAPA 12.1 — SREM, somente após aceitação da fundação"
related_plan:
  - "[[ETAPA_10_CPM_PLANO]]"
  - "[[ETAPA_11_VAM_PLANO]]"
  - "[[ETAPA_9_SPATEM_PLANO]]"
related_state:
  - "[[CURRENT_STATE]]"
  - "[[DOCUMENT_STATUS]]"
---

# Etapa 12.0 — Fundação Compartilhada — Plano de Implementação e Validação

> **Autorização:** o pedido do utilizador neste thread autoriza implementar os planos aprovados, incluindo esta fundação. Trabalhar no checkout e branch atuais e preservar todas as alterações existentes. Para as alterações locais pendentes, não criar branch, stage, commit ou push sem pedido separado; os PRs #72–#74 já integrados são histórico publicado e não autorizam novas publicações automáticas. Esta autorização substitui a frase histórica de que o plano, por si só, não autorizava execução.

**Goal:** Estabelecer uma fundação V2X partilhada, mínima e verificável que preserve o trabalho PKI/CRL, selecione uma base Vanetza compatível e prove transporte, segurança fail-closed, frescura, observabilidade e serviços transversais sem duplicar infraestrutura por protocolo.

**Architecture:** Um `ProtocolDescriptor` neutro cataloga metadados e políticas; um registry dispacha apenas os handlers explicitamente ligados. A segurança permanece num único broker instalado no caminho Vanetza, com validação criptográfica da cadeia, SSP e CRL antes da entrega; LDM, analyzer e harness consomem os mesmos identificadores e `PacketContext`.

**Tech Stack:** ns-3.47, C++17/23 conforme os alvos existentes, Vanetza 26.02/26.09, ASN.1 UPER/OER, BTP/GeoNetworking, Crypto++/OpenSSL, Python 3 `unittest`/`pytest`, SUMO/TraCI e Git.

**Spec:** `/home/mmendes/final/ns-3.47/scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md:28-247,287-330,361-402`.

## Global Constraints

- O snapshot original de 2026-11-29 permanece histórico. O inventário atual usa como baseline `origin/main` `b6a78d49351d0db6df5aa82a63dc5747626ad2fe` (árvore equivalente ao HEAD local `164f350`), branch `feat/ssem-e2e-closeout-12-2-15-17-20261225`, worktree dirty com alterações SREM/SSEM, evidência e planos; confirmar `git status` novamente antes de cada fatia.
- A autorização do utilizador cobre alterações de código e documentação neste checkout. Não fazer stash, reset, clean, descarte ou overwrite de alterações existentes. Para alterações locais pendentes, a autorização não cobre criar branch, stage, commit ou push; os PRs #72–#74 já integrados são histórico e não autorizam novo stage/commit/push automático.
- Novos ficheiros podem estar ignorados por `.gitignore:*`. Não alterar `.gitignore`, não usar `git add -f` e não fazer stage/commit/push de alterações locais pendentes; a autorização atual é para preservar, reconciliar e validar localmente.
- A instalação local declarada é Vanetza 26.02 em `/home/mmendes/opt/vanetza-cpm-gcc11`; o upstream auditado é 26.09 no commit `12eb84d6fac022d1b5d942bad08707a0c9a1291a`. Não misturar headers, bibliotecas, CMake ou símbolos de versões diferentes.
- O build de produção mantém um único executável, `v2x_sumo`, definido em `scratch/CMakeLists.txt:475-480`. Testes usam o runner e `compile_commands.json`; não acrescentar executáveis de diagnóstico ao build de produção.
- Segurança V3 é obrigatória. AID desconhecido, perfil não configurado, trust/issuer ausente, CRL inválida, cadeia inválida, SSP incompatível ou assinatura inválida rejeitam a mensagem. Não usar `DummySignService`, `DummyVerifyService` ou backend criptográfico nulo em produção.
- `PacketContext` continua a representar um pacote físico. `stationId`, GN_ADDR, Link MAC, `packetId`, IDs de domínio e identidades TraCI não são intercambiáveis.
- A taxonomia canónica TX/RX é preservada: `GENERATE -> ENCODE -> SIGN -> BTP_TX -> GEONET_TX -> ACCESS_TX -> SEND -> TX_COMPLETE` e `RAW_RX -> ACCESS_RX -> GEONET_RX -> BTP_RX -> VERIFY -> DECODE -> REPLAY -> RECEPTION -> DELIVER`.
- Somente normas publicadas entram no perfil implementado. Qualquer valor normativo não confirmado permanece num gate explícito que bloqueia a implementação dependente.
- Cada tarefa termina com evidência RED e GREEN, comando, código de saída, artefacto e critério observável. Build limpo, classe existente ou round-trip isolado não constituem aceitação funcional.
- A escrita desta Etapa 12.0 não implementa código, não altera configuração, não faz commits e não publica alterações.
- Todos os comandos relativos são executados a partir de `/home/mmendes/final/ns-3.47`, salvo quando o comando usa um caminho absoluto explícito.

---

## 1. Objetivo e âmbito

A Etapa 12.0 cria a infraestrutura comum que os planos 12.1–12.10 irão consumir. O primeiro resultado funcional não é um novo codec isolado, mas uma migração incremental de um protocolo já estável através do descriptor/registry, sem alterar o comportamento externo.

### 1.1 Incluído

```text
preservação e reprodução do baseline PKI/CRL sujo
gate Vanetza 26.02 versus 26.09 em prefixos isolados
ProtocolDescriptor neutro e registry de dispatch/transporte
migração de SPATEM como prova primária; CPM como fallback explícito
security broker fail-closed com cadeia criptográfica, SSP e CRL
contrato LDM add/update/expire e políticas de frescura
analyzer e harness partilhados com fixtures positivas/negativas
contratos transversais SAEM e MRM, sem implementação normativa prematura
regressão CAM/DENM/SPATEM/CPM/VAM e closeout evidence-based
```

### 1.2 Fora do âmbito

```text
implementação funcional de SREM, SSEM, MAPEM, IVIM, RTCMEM, POIM, IMZM, MIM, MVM ou PIM
migração de CAM ou DENM na primeira fatia
substituição imediata da instalação Vanetza 26.02
interoperabilidade OTA ou certificação ETSI
algoritmos criptográficos próprios
DCC, PoTi ou PKI/CRL completos como projetos paralelos
cliente HTTP MRM ou anúncio SAEM em rede antes do fecho dos gates normativos
```

### 1.3 Relação com a especificação mestre

A especificação mestre aprovada é `ETAPA_12_ROADMAP_V2X_RELEASE2.md`. O Taskflow registou a aprovação explícita do utilizador na T-008, concluída em 2026-11-29 às 10:59:09 UTC. A linha 358 do roadmap ainda mostra o estado anterior `PENDING`; esse campo é um snapshot documental e não reabre a aprovação registada no Taskflow. Durante a escrita, outro processo atualizou o roadmap para distinguir o HEAD atual `1266d8a` do snapshot de auditoria `8e06191`; as referências deste plano foram revalidadas contra essa versão. Este plano não altera o roadmap.

---

## 2. Referência normativa e gates de entrada

### 2.1 Referências normativas do perfil

| Área | Referência publicada | Uso na Etapa 12.0 |
|---|---|---|
| Facilidades e mensagens R2 | ETSI TS 103 301 V2.3.1 | Metadados e semântica dos protocolos futuros; confirmar edição no gate de cada plano |
| BTP | ETSI TS 103 248 V2.5.1 | Portas, header e destino BTP |
| ITS-AID | ETSI TS 102 965 V2.4.1 | AIDs e registro de aplicações |
| Segurança ITS | ETSI TS 103 097, edição compatível a fechar no gate 12.0.4 | Envelope V3, certificados, assinaturas, permissões e SSP |
| CPM | ETSI TS 103 324 V2.1.1 | Perfil de fallback da migração |
| SAEM | ETSI TS 104 091 V2.2.1 | Catálogo, descoberta e permissões de serviços |
| MRM | ETSI TS 103 759 V2.2.1 | Relato de mau comportamento, conteúdo assinado/encriptado e transporte TLS |

A edição exata de TS 103 097 usada pelos certificados e pelo backend 26.02/26.09 não é inferida. O gate 12.0.4 deve registrar edição, ASN.1/CDD, algoritmos aceites e compatibilidade antes de alterar o broker.

### 2.2 Gates bloqueantes

| Gate | Questão | Evidência atual | Estado | Bloqueia |
|---|---|---|---|---|
| G-12.0.1 | Baseline autorizado e PKI/CRL preservado | A autorização da conversa cobre alterações locais na branch atual; para o trabalho local pendente não há autorização de stage/commit/push. Worktree preservada. | PASS - escopo local | Alterar branch ou publicar alterações |
| G-12.0.2 | Versão real do prefixo instalado e inventário de headers/libs | Prefixo `/home/mmendes/opt/vanetza-cpm-gcc11`, Vanetza 26.02; builds locais confirmam a ligação | PASS - identificação | Decisão de compatibilidade |
| G-12.0.3 | Build e regressão equivalentes em 26.02 e 26.09 | 26.09 upstream 117/117; integração ns-3 não compila por tipo de provider no header V3 e `-Werror=free-nonheap-object` com GCC 15; regressão cruzada cinco protocolos não executada | BLOCKED - incompatível | Upgrade, backport ou uso de APIs novas |
| G-12.0.4 | Edição TS 103 097, SSP e backend criptográfico | AID/PSID confirmado; SSP e assinaturas da cadeia não validados | BLOCKED | Broker e migração segura |
| G-12.0.5 | Protocolo da migração | SPATEM proposto por menor acoplamento; medição ainda não executada | BLOCKED | Troca do handler |
| G-12.0.6 | Chave, TTL e ordenação LDM por protocolo | Políticas de frescura existem; LDM partilhada não existe | BLOCKED | Entrega persistente |
| G-12.0.7 | Catálogo analyzer/harness e fixtures | Mapas hardcoded; sem catálogo comum | BLOCKED | Regressão automatizada da fundação |
| G-12.0.8 | Campos e transporte normativos SAEM/MRM | Referências publicadas identificadas; contratos concretos não fechados | BLOCKED | Implementação de rede SAEM/MRM |
| G-12.0.9 | Aceitação final fonte/build/runtime/segurança/regressão | Não executado | BLOCKED | Início dos planos 12.1–12.10 |

Um gate só muda para `PASS` com evidência da versão corrente. Logs históricos CPM/VAM não substituem uma execução da fundação.

---

## 3. Estado atual e evidência de código

### 3.1 Baseline observado

| Elemento | Evidência | Interpretação |
|---|---|---|
| HEAD | `b6a78d49351d0db6df5aa82a63dc5747626ad2fe` | Baseline em `origin/main`; árvore equivalente ao HEAD local `164f350` |
| Branch | `feat/ssem-e2e-closeout-12-2-15-17-20261225` | Branch de trabalho atual |
| Worktree | 20 paths modificados/não rastreados no snapshot observado | SREM/SSEM, evidência e planos; preservar e inventariar antes de cada alteração |
| Paths PKI/CRL históricos | Nenhum dos cinco paths listados em 12.0.1 está modificado agora | A geração CRL temporária de validação ficou em `/tmp`; não altera o checkout |
| `git diff --check` | Sem erros na leitura desta tarefa | Validação textual, não funcional |
| Upstream | `12eb84d6fac022d1b5d942bad08707a0c9a1291a`, Vanetza 26.09 | Fonte de referência |
| Prefixo local | `/home/mmendes/opt/vanetza-cpm-gcc11` | Versão binária a confirmar em G-12.0.2 |

Ficheiros PKI/CRL modificados:

```text
scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc
scratch/test/Red/CPM/test_cpm_synthetic_e2e.py
scratch/test/Red/Context/test_vehicle_credential_discovery.py
scratch/test/Red/Security/test_v3_pki_fixture.py
scratch/test/support/pki_fixture.py
```

Durante a escrita, e sem ação desta T-011, apareceram ainda:

```text
scratch/test/Red/Security/test_v3_identity_binding_e2e.cc
scratch/test/Red/Security/test_v3_identity_binding_e2e.py
```

Os timestamps observados foram 11:12:16 UTC e 11:20:14 UTC. Os ficheiros foram apenas lidos para identificação, não alterados, e devem ser tratados como trabalho concorrente preservado.

### 3.2 Arquitetura local confirmada

| Componente | Evidência path:line | Estado |
|---|---|---|
| Runtime e identidade | `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:162-275` | `VehicleIdentity` autoritativa; adapter GeoNetworking único |
| Handlers CAM/DENM | `vanetza_runtime.cc:275-477` | Registos diretos por porta |
| Handler CPM | `vanetza_runtime.cc:488-567` | Pipeline, replay e reception queue específicos |
| Handler SPATEM | `vanetza_runtime.cc:577-651` | Pipeline SPATEM dedicado |
| Handler VAM | `vanetza_runtime.cc:660-755` | Apenas fronteira RX; não provar VBS completo |
| `PacketContext` | `context/packet/packet_context.h:45-169` | Contexto físico e verificação neutros |
| `PayloadType` | `context/packet/packet_types.h:11-42` | CAM, DENM, SPATEM, CPM e VAM |
| Dispatcher BTP | `wrappers/vanetza/btp/vanetza_btp_adapter.cc:100-123,505-526` | Mapa por porta reutilizável |
| CPM transporte | `cpm/transport/cpm_transport_policy.h:10-38` | Porta 2009, AID 639, SHB, lifetime 1000 ms |
| SPATEM transporte | `spatem/transport/spatem_transport_policy.h:10-38` | Porta 2004, AID 137, SHB |
| VAM transporte | `vam/transport/vam_transport_policy.h:10-39` | Porta 2018, AID 638, SHB |
| Perfis V3 | `wrappers/vanetza/security/v2x_v3_security_profile.h:8-30` | Somente AIDs 36, 37, 137 e 639 |
| Fail-closed de AID | `wrappers/vanetza/security/v2x_v3_verify_service.cc:129-194` | Desconhecido/não configurado é rejeitado |
| Injeção trust/issuer/CRL CPM | `wrappers/vanetza/security/cpm_v3_verify_service.cc:68-149` | Trust root e issuer lookup já são injetados |
| Injeção trust/issuer/CRL SPATEM | `wrappers/vanetza/security/spatem_v3_verify_service.cc:68-149` | Trust root e issuer lookup já são injetados |
| CRL contínua | `wrappers/vanetza/security/v2x_v3_crl_manager.cc:55-87,168-197` | Snapshot, refresh e falha fechada |
| Frescura | `context/its_time/its_freshness_policy.h:5-8` | Políticas CAM/DENM/SPATEM/CPM |
| Analyzer RX | `v2x_analyzer/metrics/rx_pipeline.py:12-109` | Mapa por evento, parcialmente hardcoded |
| Analyzer TX | `v2x_analyzer/metrics/tx_pipeline.py:12-86` | Mapa por evento, parcialmente hardcoded |

### 3.3 Lacunas confirmadas

1. `DefaultCertificateValidator::is_chain_anchored` do upstream 26.09 aceita a cadeia quando `trust_store` ou `issuer_lookup` não estão injetados: `vanetza/security/v3/certificate_validator.cpp:168-173`. O projeto já injeta ambos nos perfis CPM/SPATEM/DENM, mas o broker deve tornar essa pré-condição explícita e testável.
2. `DefaultCertificateValidator` valida tempo, região, permissões e consistência, mas não verifica criptograficamente a assinatura de cada certificado da cadeia: `certificate_validator.cpp:69-104,250-256`.
3. `valid_for_application` apenas confirma a presença do PSID/AID; não compara o SSP: `vanetza/security/v3/certificate.cpp:212-225`. `get_app_permissions` existe em `certificate.cpp:595-615`, mas não é usado pelo validador padrão.
4. O backend `default` pode ser dummy se o build não incluir um backend real: `vanetza/security/backend.hpp:100-104`. A mera não-nulidade não é prova criptográfica.
5. Não há módulo LDM, SAEM ou MRM no checkout pesquisado. Esses nomes aparecem apenas como trabalho proposto; não devem ser apresentados como existentes.
6. O analyzer possui mapas por protocolo e um campo `verify_fail` duplicado em `rx_pipeline.py:28-29`. A generalização deve eliminar a duplicação e provar paridade com o descriptor.
7. O CMake de facilities 26.09 contém `cam_functions.cpp`, `map_functions.cpp`, `path_history.cpp`, `path_point.cpp`, `priority_functions.cpp` e `spat_functions.cpp`: `vanetza/facilities/CMakeLists.txt:1-14`. Isso não prova que a instalação 26.02 os expõe.

### 3.4 Evidência build/runtime desta tarefa

A auditoria e o relatório de 2026-12-26/27 executaram a suite global, um rerun do caso de CRL com fixtures temporárias e um build limpo do alvo de produção. Isso valida regressão e build do checkout, mas não fecha os contratos específicos de `ProtocolDescriptor`, broker de segurança, LDM, analyzer ou compatibilidade dual Vanetza. O estado da fundação continua parcial; os gates abaixo precisam de evidência própria.

---

## 4. Arquitetura alvo

### 4.1 Fluxo comum

```text
SUMO / synthetic source / service provider
    -> protocol domain service
    -> neutral protocol model
    -> protocol codec adapter
    -> ProtocolDescriptor + ProtocolRegistry
    -> shared security broker
    -> shared BTP / GeoNetworking / ns-3 access
    -> shared RX boundary
    -> protocol security / decode / semantic validation
    -> replay and freshness policy
    -> LDM or application consumer
    -> PacketContext, logging and v2x_analyzer
```

O descriptor é um catálogo mínimo, não um framework genérico. Ele não contém structs ASN.1, tipos Vanetza ou tipos SUMO. Os módulos referenciados por `codec`, `generator`, `validator`, `replayPolicy` e `consumer` continuam a ser donos da semântica específica.

### 4.2 `ProtocolDescriptor` proposto

O bloco seguinte é **PROPOSTO**, não código existente.

```cpp
namespace ns3 {

enum class ProtocolId : std::uint16_t {
    Unknown = 0,
    Cam = 1,
    Denm = 2,
    Spatem = 4,
    Cpm = 14,
    Vam = 16
};

enum class BtpHeaderType : std::uint8_t { A, B };

struct ProtocolDescriptor {
    ProtocolId id;
    std::string_view familyId;
    std::string_view name;
    std::string_view profileId;
    std::optional<std::uint8_t> messageId;
    std::optional<std::uint8_t> protocolVersion;
    std::optional<std::uint16_t> btpPort;
    std::optional<BtpHeaderType> btpType;
    std::uint32_t itsAid;
    std::string_view transportProfile;
    std::string_view securityProfile;
    std::string_view sspPolicy;
    std::string_view codec;
    std::string_view generator;
    std::string_view validator;
    std::string_view replayPolicy;
    std::string_view consumer;
    std::string_view analyzerProfile;
    bool securityRequired;
};

struct TransportRequest {
    std::string_view transportProfile;
    std::optional<std::uint16_t> btpPort;
    std::optional<BtpHeaderType> btpType;
    std::string_view endpoint;
    std::uint8_t trafficClass;
};

using ProtocolRxHandler =
    std::function<bool(PacketContext&, std::span<const std::uint8_t>, std::string&)>;
using ProtocolTxHandler =
    std::function<std::optional<TransportRequest>(std::uint8_t, std::string&)>;

class ProtocolRegistry {
public:
    bool RegisterDescriptor(const ProtocolDescriptor& descriptor,
                            std::string& error);
    bool BindRx(ProtocolId id, ProtocolRxHandler handler,
                std::string& error);
    bool BindTx(ProtocolId id, ProtocolTxHandler handler,
                std::string& error);
    const ProtocolDescriptor* FindByMessage(std::uint8_t messageId) const noexcept;
    const ProtocolDescriptor* FindByProfile(std::string_view profileId) const noexcept;
    bool DispatchRx(std::optional<std::uint16_t> port, std::uint8_t messageId,
                    PacketContext& context,
                    std::span<const std::uint8_t> payload,
                    std::string& reason) const;
    std::optional<TransportRequest> MakeTxRequest(
        ProtocolId id, std::uint8_t trafficClass,
        std::string& reason) const;
};

} // namespace ns3
```

Regras de registo:

- `id`, `name` e `profileId` são únicos; a chave lógica é `(familyId, profileId, messageId)` quando existe `messageId`.
- `familyId`, `profileId` e `transportProfile` são obrigatórios; `itsAid` não pode ser zero num perfil seguro.
- `messageId` e `protocolVersion` são obrigatórios para mensagens ITS; podem faltar em serviços como MRM/HTTPS, que usam `FindByProfile`.
- `FindByMessage` só é usado quando o `messageId` é globalmente único; famílias com perfis que repetem `messageId`, como POIM genérico/PA, usam `FindByProfile` e o perfil de transporte.
- `btpPort` e `btpType` são obrigatórios apenas no perfil BTP; `btpType` só aceita `A` ou `B`. Os cinco protocolos atuais usam B.
- Portas BTP e AIDs podem repetir-se dentro da mesma família, desde que `profileId`/`messageId` sejam distintos e a política de segurança seja a mesma; fora da família, duplicados são rejeitados.
- `securityRequired=true` exige campos de perfil/SSP não vazios no registo; a resolução efectiva do perfil é exigida em `BindRx`/`BindTx`. O descriptor VAM pode ser catalogado, mas permanece sem binding até o perfil VAM estar configurado.
- Um descriptor sem `BindRx` não recebe fallback para outro handler.
- Um descriptor sem `BindTx` não emite; não há caminho inseguro implícito.
- `TransportRequest` é neutro: o gateway BTP preenche porta/header e o gateway IP preenche endpoint/TLS/DTLS; nenhum handler de protocolo conhece a camada de transporte concreta.
- Os identificadores de serviços são strings estáticas verificadas por testes de catálogo; não são ponteiros opacos.

### 4.3 Catálogo inicial

| Protocolo | `messageId` | `protocolVersion` | Porta BTP | Header | AID | Perfil de segurança |
|---|---:|---:|---:|---|---:|---|
| CAM | 1 | 1 | 2001 | B | 36 | `vehicle-cam-denm` |
| DENM | 2 | 1 | 2002 | B | 37 | `vehicle-cam-denm` |
| SPATEM | 4 | 2 | 2004 | B | 137 | `spatem-rsu` |
| CPM | 14 | 2 | 2009 | B | 639 | `cpm-rsu` |
| VAM | 16 | 3 | 2018 | B | 638 | `vam-vru`, bloqueado até Etapa 11.1/11.8 |

Nos cinco descriptors atuais, `familyId` é o nome do protocolo, `profileId` é `default` e `transportProfile` é `btp-gn`. Famílias multi-mensagem, como AVM, são introduzidas pelos planos 12.8/12.9 sem alterar estes bindings.

O valor CPM 14 vem de `vanetza/asn1/its/r2/MessageId.h:36`; SPATEM 4 e VAM 16 vêm das linhas 26 e 38. O registro VAM não autoriza entrega VAM: o runtime atual apenas delimita a fronteira RX.

### 4.4 Security broker fail-closed

O `V2xV3VerifyService` existente continua a ser o único `VerifyService` instalado no adapter GeoNetworking. O broker novo é um colaborador interno, não um segundo caminho de verificação.

```text
V2xV3VerifyService
    -> gate de versão V3
    -> gate de AID/perfil configurado
    -> V2xSecurityBroker
         -> política SSP exata
         -> CRL válida
         -> cadeia AT -> AA -> Root com assinaturas verificadas
         -> trust anchor, tempo, região e permissões
         -> StraightVerifyService para a assinatura da mensagem
    -> VerifyConfirm + PacketContext
```

Interfaces propostas:

```cpp
enum class SecurityDecision { Accept, Reject };

struct SecurityProfilePolicy {
    std::uint32_t itsAid;
    std::vector<std::uint8_t> requiredSsp;
    std::vector<std::uint8_t> sspBitmask;
    bool requireSsp;
    bool requireCertificateChain;
    bool requireCrl;
    bool requireRegion;
    std::uint32_t maximumChainDepth;
};

struct SecurityVerdict {
    SecurityDecision decision;
    std::uint32_t reportCode;
    std::uint32_t verifiedItsAid;
    std::string verifiedCertificateIdHex;
    std::string reason;
};

class V2xSecurityBroker {
public:
    SecurityVerdict Verify(
        const vanetza::security::VerifyRequest& request,
        const SecurityProfilePolicy& policy,
        PacketContext& context);
};
```

A validação criptográfica da cadeia deve, no mínimo:

1. Obter chave pública e assinatura do emissor com `get_public_key` e `get_signature`.
2. Serializar OER de `toBeSigned` com `asn_DEF_Vanetza_Security_ToBeSignedCertificate`.
3. Calcular o digest com o algoritmo declarado e verificar com `Backend::verify_digest`.
4. Repetir para cada ligação assunto→issuer até ao root configurado, com profundidade máxima 8.
5. Comparar o root final com o trust anchor configurado; não confiar em self-signed arbitrário.
6. Validar tempo, região, permissões de emissão/aplicação, revogação e SSP. Quando `requireSsp=true`, a comparação é `(actual & sspBitmask) == (requiredSsp & sspBitmask)` e máscara vazia é rejeitada; quando `requireSsp=false`, a política declara explicitamente que não há restrição SSP.
7. Rejeitar se trust store, issuer lookup, backend real, CRL ou qualquer entrada obrigatória estiver ausente.

Matriz de rejeição:

| Condição | Resultado | Entrega/LDM |
|---|---|---|
| Envelope V2 ou versão incompatível | `Incompatible_Protocol` | Proibida |
| AID desconhecido | `Configuration_Problem` | Proibida |
| Perfil sem PKI/CRL | `Configuration_Problem` | Proibida |
| Trust/issuer não injetado | `Untrusted`/`Configuration_Problem` | Proibida |
| Assinatura de certificado inválida | `Inconsistent_Chain`/`Invalid_Certificate` | Proibida |
| Certificado expirado | `Expired` | Proibida |
| Certificado revogado | `Revoked_Certificate` | Proibida |
| Fora da região | `OutsideRegion` | Proibida |
| PSID/AID não autorizado | `InsufficientPermission` | Proibida |
| SSP ausente ou incompatível | `InsufficientPermission` | Proibida |
| Assinatura da mensagem inválida | `False_Signature` | Proibida |
| Backend dummy ou autoteste criptográfico falha | `Configuration_Problem` | Proibida |

### 4.5 LDM e frescura

A LDM é **PROPOSTA**. O núcleo não conhece structs ASN.1; o valor semântico é transportado como `std::any` e só o consumidor tipado o lê.

```cpp
struct LdmKey {
    ProtocolId protocol;
    std::uint32_t stationId;
    std::string domainKey;
};

struct LdmEntry {
    LdmKey key;
    std::uint64_t observedAtItsMs;
    std::uint64_t generationTimeItsMs;
    std::uint64_t expiresAtItsMs;
    std::any semanticPayload;
};

enum class LdmUpdateResult {
    Inserted,
    Updated,
    StaleRejected,
    ExpiredRemoved
};

class LdmStore {
public:
    bool Upsert(const LdmEntry& entry, std::uint64_t nowItsMs,
                LdmUpdateResult& result, std::string& reason);
    bool Get(const LdmKey& key, LdmEntry& entry,
             std::uint64_t nowItsMs, std::string& reason) const;
    std::size_t Expire(std::uint64_t nowItsMs);
};
```

Regras:

- A chave contém protocolo, estação e chave de domínio; nunca contém GN_ADDR, Link MAC ou `packetId`.
- `domainKey` é definido pelo protocolo: intersectionId para SPATEM, objectId com escopo para CPM, entre outros definidos nos planos individuais.
- Uma entrada é válida enquanto `nowItsMs < expiresAtItsMs`; no instante de expiração é removida.
- Observação mais antiga que a já guardada é `StaleRejected`, mesmo que o pacote seja novo.
- `ItsFreshnessPolicy` e `ItsTimeConverter` existentes são reutilizados; não criar outra relógio ou janela de frescura.
- A atualização LDM ocorre depois de segurança, decode, validação semântica, identidade e replay, mas antes de `DELIVER_OK`.
- Falha de atualização, payload vazio ou TTL inválido impede entrega.

### 4.6 Analyzer e harness

O analyzer passa a usar um catálogo Python de perfis alinhado com o descriptor C++. O teste de paridade compila o catálogo C++, lê uma linha `PROTOCOL_CATALOG=<json>` e compara os valores com `scratch/v2x_analyzer/protocols.py`.

O harness partilhado deve cobrir:

```text
UPER válido
UPER truncado
UPER com campos fora de domínio
mensagem assinada válida
mensagem com assinatura adulterada
cadeia válida
cadeia com assinatura de certificado inválida
AID/SSP incompatível
replay
stale/future skew
LDM add/update/expire
log misto CAM/DENM/SPATEM/CPM/VAM
```

Os testes usam `scratch/test/Green/Foundation/` e `scratch/test/Red/Foundation/`. Os ficheiros `.cc` são compilados através de wrappers Python e das entradas existentes em `compile_commands.json`; não entram no build de produção.

### 4.7 SAEM e MRM transversais

SAEM e MRM não são planos duplicados por mensagem. A fundação cria catálogo e políticas neutras, mas não implementa transporte de rede antes de G-12.0.8.

```cpp
struct SaemServiceRecord {
    std::string_view serviceKey;
    ProtocolId protocol;
    std::uint16_t btpPort;
    std::uint32_t itsAid;
};

class SaemServiceCatalog {
public:
    bool Register(const SaemServiceRecord& record, std::string& error);
    const SaemServiceRecord* Find(std::string_view serviceKey) const noexcept;
};

class SaemPermissionPolicy {
public:
    bool Allows(const SaemServiceRecord& record,
                std::string_view requesterIdentity) const;
};

enum class MrmTransport : std::uint8_t { HttpTls12 = 12, HttpTls13 = 13 };

struct MrmTransportPolicy {
    MrmTransport transport;
    std::string endpoint;
    bool requireSignedContent;
    bool requireEncryptedContent;

    static bool Valid(const MrmTransportPolicy& policy);
};

struct MrmReport {
    std::string reportId;
    std::uint64_t observedAtItsMs;
    std::vector<std::uint8_t> signedContent;
    std::vector<std::uint8_t> encryptedContent;

    bool Complete() const;
};
```

Regras:

- SAEM consome `ProtocolDescriptor`; serviço sem protocolo/porta/AID conhecidos é rejeitado.
- Permissões SAEM são negação por omissão; catálogo não equivale a autorização criptográfica.
- MRM aceita apenas TLS 1.2 ou 1.3, conteúdo assinado e encriptado, e endpoint explicitamente configurado.
- A porta BTP 2023, quando usada em outro contexto, não é tratada como transporte normativo MRM.
- IDs de serviço, campos ASN.1, endpoints e perfis criptográficos concretos permanecem bloqueados até a leitura da edição publicada e do CDD compatível.

---

## 5. Sequência oficial de fases

```text
12.0.1  Baseline e preservação PKI/CRL             G-12.0.1
  |
12.0.2  Compatibilidade Vanetza 26.02/26.09        G-12.0.2/G-12.0.3
  |
12.0.3  ProtocolDescriptor e ProtocolRegistry
  |
12.0.4  Security broker e validação de cadeia/SSP  G-12.0.4
  |
12.0.5  Migração SPATEM; fallback CPM              G-12.0.5
  |
12.0.6  LDM e frescura                              G-12.0.6
  |
12.0.7  Analyzer e harness                         G-12.0.7
  |
12.0.8  Contratos SAEM/MRM transversais            G-12.0.8
  |
12.0.9  Regressão e closeout                       G-12.0.9
```

A ordem só pode mudar com dependência técnica demonstrada e registada. Nenhuma fase de código começa com gate bloqueante.

---

## 6. Tarefas de implementação

### Tarefa 12.0.1 — Baseline e preservação PKI/CRL

**Objetivo:** produzir um snapshot reproduzível e não destrutivo do worktree sujo.

**Ficheiros:**
- Criar: `scratch/docs/RELEASE2/evidence/12_0/baseline-manifest.json`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/pki-crl.patch`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/pki-crl.sha256`
- Criar teste: `scratch/test/Green/Foundation/test_baseline_preservation.py`
- Modificar: nenhum ficheiro de produção ou PKI/CRL.

**Interfaces:**
- Consome: Git atual, cinco caminhos PKI/CRL listados na secção 3.1 e hashes da apêndice A.
- Produz: `BaselinePreservationRecord` com HEAD, branch, paths, hashes e estado de autorização; consumido por todas as tarefas.

- [ ] **Passo 1 — Escrever o teste RED**

O wrapper define `ROOT`, `BASELINE_MANIFEST`, `EXPECTED_PKI_PATHS` e `sha256` com os caminhos exactos da secção 3.1.

```python
manifest = json.loads((ROOT / BASELINE_MANIFEST).read_text())
head = subprocess.check_output(
    ["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True
).strip()
assert manifest["head"] == head
assert set(EXPECTED_PKI_PATHS).issubset(manifest["modified_paths"])
current_untracked = subprocess.check_output(
    ["git", "-C", str(ROOT), "ls-files", "--others", "--exclude-standard"],
    text=True,
).splitlines()
assert set(manifest["untracked_paths"]) == set(current_untracked)
for path, expected in manifest["sha256"].items():
    assert sha256((ROOT / path).read_bytes()) == expected
```

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_baseline_preservation.py
```

Resultado esperado: `FAIL` porque `baseline-manifest.json` ainda não existe.

- [ ] **Passo 3 — Capturar o snapshot sem alterar o worktree**

```bash
mkdir -p scratch/docs/RELEASE2/evidence/12_0
git -C /home/mmendes/final/ns-3.47 rev-parse HEAD
git -C /home/mmendes/final/ns-3.47 status --short --branch
git -C /home/mmendes/final/ns-3.47 ls-files --others --exclude-standard
git -C /home/mmendes/final/ns-3.47 diff --check
git -C /home/mmendes/final/ns-3.47 diff --binary -- \
  scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc \
  scratch/test/Red/CPM/test_cpm_synthetic_e2e.py \
  scratch/test/Red/Context/test_vehicle_credential_discovery.py \
  scratch/test/Red/Security/test_v3_pki_fixture.py \
  scratch/test/support/pki_fixture.py \
  > scratch/docs/RELEASE2/evidence/12_0/pki-crl.patch
sha256sum \
  scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc \
  scratch/test/Red/CPM/test_cpm_synthetic_e2e.py \
  scratch/test/Red/Context/test_vehicle_credential_discovery.py \
  scratch/test/Red/Security/test_v3_pki_fixture.py \
  scratch/test/support/pki_fixture.py \
  > scratch/docs/RELEASE2/evidence/12_0/pki-crl.sha256
```

Gravar as saídas nos três artefactos exactos e incluir no `baseline-manifest.json` os hashes de todos os ficheiros modificados e não rastreados. O patch contém apenas o diff rastreado; os não rastreados são preservados por inventário/hash sem serem movidos. Revisar o diff antes de o arquivar; se contiver segredos, parar e pedir decisão ao utilizador.

- [ ] **Passo 4 — Executar e confirmar GREEN**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_baseline_preservation.py
```

Resultado esperado: `PASS`, exit 0, hashes iguais e os cinco paths preservados.

- [ ] **Passo 5 — Fechar o gate de autorização**

Registar a autorização já dada para análise e implementação local na branch atual, mantendo o limite de não criar branch, stage, commit ou push para o trabalho local pendente. Preservar todas as alterações preexistentes e manter evidência ignorada local até haver decisão de rastreabilidade. Não fazer stash, reset ou clean.

**Entregável testável:** manifest + patch + hashes verificáveis; nenhuma alteração PKI/CRL.

---

### Tarefa 12.0.2 — Gate Vanetza 26.02 versus 26.09

**Objetivo:** decidir upgrade, backport seletivo ou manutenção do 26.02 com evidência dupla.

**Ficheiros:**
- Criar: `scratch/test/Green/Foundation/vanetza_api_probe.cc`
- Criar: `scratch/test/Green/Foundation/test_vanetza_api_probe.py`
- Criar: `scratch/test/Green/Foundation/test_vanetza_gate_report.py`
- Criar: `scratch/docs/RELEASE2/ETAPA_12_0_VANETZA_GATE.md`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/vanetza-gate-report.json`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/vanetza-26.02-build.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/vanetza-26.09-build.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/vanetza-26.02-runtime.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/vanetza-26.09-runtime.txt`
- Prefixo isolado proposto: `/home/mmendes/opt/vanetza-26.09-foundation`
- Worktree de regressão proposto: `/home/mmendes/final/ns-3.47-foundation-26.09`

**Interfaces:**
- Consome: baseline autorizado, `scratch/CMakeLists.txt:9-36,83-100`, upstream 26.09 e testes atuais.
- Produz: `VanetzaCompatibilityDecision` com versão, prefixo, headers/libs, build, runtime e decisão; consumido pelo descriptor e pelo broker.

- [ ] **Passo 1 — Escrever o teste RED do relatório**

O wrapper define `VANETZA_GATE_REPORT` como `scratch/docs/RELEASE2/evidence/12_0/vanetza-gate-report.json`.

```python
report = json.loads(VANETZA_GATE_REPORT.read_text())
assert set(report["runs"]) == {"26.02", "26.09"}
for run in report["runs"].values():
    assert run["build"] == "PASS"
    assert run["runtime"] == "PASS"
    assert run["mixed_headers_and_libs"] is False
assert report["decision"] in {"upgrade-26.09", "backport-selective", "keep-26.02"}
```

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_vanetza_gate_report.py
```

Resultado esperado: `FAIL` porque o relatório duplo não existe.

- [ ] **Passo 3 — Criar o probe de API mínima**

O probe compila apenas APIs necessárias à fundação: dispatcher BTP, `StraightVerifyService`, trust store, issuer lookup e `MessageId` R2. Não exigir facilities opcionais como pré-condição do core.

```cpp
#include <vanetza/btp/port_dispatcher.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/asn1/its/r2/MessageId.h>

int main() {
    static_assert(Vanetza_ITS2_MessageId_cpm == 14);
    static_assert(Vanetza_ITS2_MessageId_spatem == 4);
    std::cout << "VANETZA_API_PROBE=PASS\n";
    return 0;
}
```

O wrapper Python usa o prefixo indicado por `V2X_VANETZA_ROOT` e falha se headers e bibliotecas vierem de diretórios diferentes.

- [ ] **Passo 4 — Construir 26.09 em prefixo isolado**

```bash
cmake -S /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream \
  -B /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/build-foundation-26.09 \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/home/mmendes/opt/vanetza-26.09-foundation \
  -DBUILD_TESTS=ON \
  -DVANETZA_EXPORT_PACKAGE=OFF
cmake --build /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/build-foundation-26.09 -j2
ctest --test-dir /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/build-foundation-26.09 --output-on-failure
cmake --install /home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream/build-foundation-26.09
```

Se faltar uma dependência, registrar `BLOCKED`; não instalar dependências de sistema silenciosamente.

- [ ] **Passo 5 — Executar regressão dupla sem mistura**

Após G-12.0.1, criar um worktree limpo no commit de baseline autorizado. O comando seguinte usa o HEAD já autorizado, não um hash inventado.

```bash
BASELINE_COMMIT=$(git -C /home/mmendes/final/ns-3.47 rev-parse HEAD)
git -C /home/mmendes/final/ns-3.47 worktree add \
  /home/mmendes/final/ns-3.47-foundation-26.09 "$BASELINE_COMMIT"
cmake -S /home/mmendes/final/ns-3.47-foundation-26.09 \
  -B /home/mmendes/final/ns-3.47-foundation-26.09/cmake-cache \
  -DV2X_VANETZA_ROOT=/home/mmendes/opt/vanetza-26.09-foundation
cmake --build /home/mmendes/final/ns-3.47-foundation-26.09/cmake-cache \
  --clean-first --target ns3.47-v2x_sumo-default -j2
```

Executar, em cada worktree e com o seu próprio cache:

```bash
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests
python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_synthetic_e2e.py
python3 scratch/test/run_tests.py --test Red/Security/test_spatem_v3_sign_verify_runtime.py
python3 scratch/test/run_tests.py --test Red/Security/test_v2x_v3_verify_dispatch_runtime.py
```

Resultado esperado: exit 0 e logs TX/RX/segurança equivalentes. VAM é regressão de fronteira, não aceitação VBS.

- [ ] **Passo 6 — Aplicar a decisão e confirmar GREEN**

Escolher `upgrade-26.09` apenas se build, API, segurança e regressões passarem nos dois prefixos sem mistura. Caso contrário, escolher `keep-26.02` ou `backport-selective` e registrar a diferença. O código da fundação deve compilar na versão escolhida.

```bash
V2X_VANETZA_ROOT=/home/mmendes/opt/vanetza-cpm-gcc11 \
  python3 scratch/test/run_tests.py --test Green/Foundation/test_vanetza_api_probe.py
V2X_VANETZA_ROOT=/home/mmendes/opt/vanetza-26.09-foundation \
  python3 scratch/test/run_tests.py --test Green/Foundation/test_vanetza_api_probe.py
python3 scratch/test/run_tests.py --test Green/Foundation/test_vanetza_gate_report.py
```

Resultado esperado: `PASS` nos dois prefixos e no relatório, com decisão registada.

**Entregável testável:** relatório de compatibilidade reproduzível e prefixo selecionado.

---

### Tarefa 12.0.3 — `ProtocolDescriptor` e registry

**Objetivo:** criar o catálogo neutro e provar dispatch sem alterar handlers existentes.

**Ficheiros:**
- Criar: `scratch/vanetza_integration/core/protocol/protocol_descriptor.h`
- Criar: `scratch/vanetza_integration/core/protocol/protocol_descriptor.cc`
- Criar: `scratch/vanetza_integration/core/protocol/protocol_registry.h`
- Criar: `scratch/vanetza_integration/core/protocol/protocol_registry.cc`
- Criar: `scratch/vanetza_integration/core/protocol/protocol_descriptors.h`
- Criar: `scratch/vanetza_integration/core/protocol/protocol_descriptors.cc`
- Modificar: `scratch/CMakeLists.txt:175-217` para incluir os novos `.cc` na lista de fontes de `v2x_sumo`.
- Criar teste: `scratch/test/Green/Foundation/test_protocol_descriptor_contract.cc`
- Criar teste: `scratch/test/Green/Foundation/test_protocol_descriptor_contract.py`

**Interfaces:**
- Consome: constantes CPM/SPATEM/VAM e decisão Vanetza.
- Produz: `ProtocolDescriptor`, `TransportRequest`, `ProtocolRegistry`, `MakeCamDescriptor`, `MakeDenmDescriptor`, `MakeSpatemDescriptor`, `MakeCpmDescriptor`, `MakeVamDescriptor`; consumidos pela migração, segurança, LDM e analyzer.

- [ ] **Passo 1 — Escrever o teste RED**

```cpp
ProtocolRegistry registry;
std::string error;
assert(registry.RegisterDescriptor(MakeSpatemDescriptor(), error));
assert(registry.RegisterDescriptor(MakeCpmDescriptor(), error));
assert(registry.FindByMessage(4)->itsAid == 137);
assert(registry.FindByMessage(4)->btpPort.value() == 2004);
assert(registry.FindByMessage(14)->btpPort.value() == 2009);
assert(!registry.RegisterDescriptor(MakeSpatemDescriptor(), error));
assert(registry.FindByMessage(255) == nullptr);
```

O teste também verifica os cinco descritores da secção 4.3, imprime uma linha `PROTOCOL_CATALOG=<json>` com os campos neutros e comprova que nenhum header ASN.1/Vanetza é necessário para compilar o contrato neutro. Inclui ainda dois descriptors sintéticos `familyId=avm`, `profileId=mim/mvm`, `messageId=18/19`, AID 71 e `transportProfile=ip-dtls`, provando que AID partilhado é aceite e que BTP não é obrigatório. O wrapper Python guarda essa linha para o teste de paridade da Tarefa 12.0.7.

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_protocol_descriptor_contract.py
```

Resultado esperado: `FAIL` de compilação porque os headers propostos não existem.

- [ ] **Passo 3 — Implementar o catálogo mínimo**

Criar os headers da secção 4.2 e funções `Make*Descriptor` com os valores da secção 4.3. O registry guarda cópias dos metadados; handlers só são ligados por `BindRx`/`BindTx`.

```cpp
bool ProtocolRegistry::RegisterDescriptor(
    const ProtocolDescriptor& descriptor, std::string& error) {
    if (descriptor.id == ProtocolId::Unknown || descriptor.familyId.empty() ||
        descriptor.name.empty() || descriptor.profileId.empty() ||
        descriptor.transportProfile.empty() || descriptor.itsAid == 0 ||
        (descriptor.securityRequired &&
         (descriptor.securityProfile.empty() || descriptor.sspPolicy.empty()))) {
        error = "invalid_protocol_descriptor";
        return false;
    }
    if (descriptor.transportProfile == "btp-gn" &&
        (!descriptor.messageId || !descriptor.protocolVersion ||
         !descriptor.btpPort || !descriptor.btpType)) {
        error = "invalid_btp_protocol_descriptor";
        return false;
    }
    for (const auto& existing : entries_) {
        if (existing.id == descriptor.id || existing.name == descriptor.name ||
            existing.profileId == descriptor.profileId) {
            error = "duplicate_protocol_descriptor";
            return false;
        }
        const bool sameFamily = existing.familyId == descriptor.familyId;
        const bool sameMessage = descriptor.messageId &&
            existing.messageId == descriptor.messageId;
        const bool samePort = descriptor.btpPort &&
            existing.btpPort == descriptor.btpPort;
        const bool sameAid = existing.itsAid == descriptor.itsAid;
        if ((sameMessage || samePort || sameAid) &&
            (!sameFamily || existing.securityProfile != descriptor.securityProfile)) {
            error = "duplicate_protocol_descriptor";
            return false;
        }
    }
    entries_.push_back(descriptor);
    return true;
}
```

Esta é a forma mínima proposta; a implementação final deve manter lookup determinístico e sem fallback.

- [ ] **Passo 4 — Integrar o build e confirmar GREEN**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --test Green/Foundation/test_protocol_descriptor_contract.py
```

Resultado esperado: build `PASS`, `PROTOCOL_DESCRIPTOR_CONTRACT=PASS`, exit 0.

- [ ] **Passo 5 — Confirmar ausência de regressão**

```bash
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: suite existente `PASS`; nesta fase nenhum handler de runtime foi substituído.

**Entregável testável:** catálogo C++ compilável, registo único e lookup fail-closed.

---

### Tarefa 12.0.4 — Security broker, cadeia criptográfica e SSP

**Objetivo:** eliminar qualquer aceitação baseada apenas em PSID/consistência e provar rejeição criptográfica negativa.

**Ficheiros:**
- Criar: `scratch/vanetza_integration/security/broker/v2x_security_policy.h`
- Criar: `scratch/vanetza_integration/security/broker/v2x_security_policy.cc`
- Criar: `scratch/vanetza_integration/security/broker/v2x_security_broker.h`
- Criar: `scratch/vanetza_integration/security/broker/v2x_security_broker.cc`
- Criar: `scratch/vanetza_integration/security/broker/certificate_chain_validator.h`
- Criar: `scratch/vanetza_integration/security/broker/certificate_chain_validator.cc`
- Criar: `scratch/vanetza_integration/security/broker/ssp_validator.h`
- Criar: `scratch/vanetza_integration/security/broker/ssp_validator.cc`
- Modificar: `wrappers/vanetza/security/v2x_v3_verify_service.cc:129-194`
- Modificar: `wrappers/vanetza/security/denm_v3_verify_service.cc:106-323`
- Modificar: `wrappers/vanetza/security/spatem_v3_verify_service.cc:34-186`
- Modificar: `wrappers/vanetza/security/cpm_v3_verify_service.cc:34-186`
- Modificar: `scratch/CMakeLists.txt:175-217`
- Criar teste: `scratch/test/Green/Security/test_security_broker_contract.cc`
- Criar teste: `scratch/test/Green/Security/test_security_broker_contract.py`
- Criar teste: `scratch/test/Red/Security/test_certificate_chain_forgery.cc`
- Criar teste: `scratch/test/Red/Security/test_certificate_chain_forgery.py`
- Criar teste: `scratch/test/Red/Security/test_ssp_mismatch.cc`
- Criar teste: `scratch/test/Red/Security/test_ssp_mismatch.py`

**Interfaces:**
- Consome: `V2xV3VerifyService`, `StraightVerifyService`, `V2xV3CrlManager`, fixtures PKI existentes e `PacketContext`.
- Produz: `SecurityProfilePolicy`, `SecurityVerdict`, `V2xSecurityBroker`, `CertificateChainValidator` e `SspValidator`; consumidos por todos os perfis V3.

- [ ] **Passo 1 — Fechar o gate normativo**

Registar em `ETAPA_12_0_VANETZA_GATE.md` a edição TS 103 097, o módulo ASN.1, os algoritmos, o formato exato de SSP por AID e a origem dos certificados de teste. Sem essa evidência, não criar valores SSP fictícios.

- [ ] **Passo 2 — Escrever os testes RED**

```cpp
assert(!chain_validator.Validate(chain_without_trust_store, policy, verdict));
assert(!chain_validator.Validate(chain_without_issuer_lookup, policy, verdict));
assert(!chain_validator.Validate(chain_with_forged_aa_signature, policy, verdict));
assert(!ssp_validator.Validate(cert_with_psid_only, policy, verdict));
assert(!ssp_validator.Validate(cert_with_wrong_bitmap, policy, verdict));
assert(broker.Verify(valid_request, valid_policy, context).decision ==
       SecurityDecision::Accept);
```

O caso forjado altera a assinatura do certificado AA sem alterar a sua chave pública; a assinatura da mensagem AT pode permanecer válida para isolar a falha da cadeia.

- [ ] **Passo 3 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Security/test_security_broker_contract.py
python3 scratch/test/run_tests.py --test Red/Security/test_certificate_chain_forgery.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssp_mismatch.py
```

Resultado esperado: `FAIL` porque o broker/validadores não existem.

- [ ] **Passo 4 — Implementar a verificação criptográfica da cadeia**

```cpp
auto tbs = vanetza::asn1::encode_oer(
    asn_DEF_Vanetza_Security_ToBeSignedCertificate, &subject.toBeSigned);
auto digest = CalculateCertificateTbsDigest(subject, tbs, backend);
if (!backend.verify_digest(issuer_key, digest, subject_signature)) {
    return SecurityDecision::Reject;
}
```

O bloco é **PROPOSTO**. `CalculateCertificateTbsDigest` é um helper privado de `CertificateChainValidator`: seleciona o algoritmo após G-12.0.4, rejeita algoritmo não especificado e cobre SHA-256/SHA-384 apenas quando a norma/CDD os admitir. A implementação deve usar os helpers da versão selecionada, cobrir exceções e nunca converter falha em aceitação.

- [ ] **Passo 5 — Implementar SSP e fail-closed**

Comparar `get_app_permissions` com `requiredSsp`/`sspBitmask`; SSP ausente é rejeitado quando a política o exige. Tornar trust store, issuer lookup, CRL e backend real pré-condições explícitas. `V2xV3VerifyService` delega no broker e mantém um único caminho instalado.

- [ ] **Passo 6 — Confirmar GREEN e regressão**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --test Green/Security/test_security_broker_contract.py
python3 scratch/test/run_tests.py --test Red/Security/test_certificate_chain_forgery.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssp_mismatch.py
python3 scratch/test/run_tests.py --test Red/Security/test_v2x_v3_verify_dispatch_runtime.py
python3 scratch/test/run_tests.py --test Red/Security/test_spatem_v3_sign_verify_runtime.py
python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_security_fault_injection.py
```

Resultado esperado: todos `PASS`; nenhuma mensagem rejeitada gera `DELIVER_OK` ou atualização LDM.

**Entregável testável:** cadeia e SSP inválidos rejeitados, cadeia válida aceite, regressão PKI/CRL preservada.

---

### Tarefa 12.0.5 — Migração SPATEM como prova; CPM como fallback

**Objetivo:** provar o descriptor/registry num protocolo estável sem mudar comportamento externo.

**Ficheiros:**
- Primário SPATEM — modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:577-651`
- Primário SPATEM — modificar: `scratch/vanetza_integration/spatem/transport/spatem_transport_gateway.h`
- Modificar: `scratch/vanetza_integration/spatem/transport/spatem_transport_policy.h:10-38` apenas se necessário para expor o descritor
- Criar teste: `scratch/test/Red/Foundation/test_spatem_registry_migration.py`
- Criar teste: `scratch/test/Red/Foundation/test_shared_registry_e2e.cc`
- Criar teste: `scratch/test/Red/Foundation/test_shared_registry_e2e.py`

- Fallback CPM — modificar: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:488-567`
- Fallback CPM — modificar: `scratch/vanetza_integration/cpm/transport/cpm_transport_gateway.h`
- Modificar: `scratch/vanetza_integration/cpm/transport/cpm_transport_policy.h:10-38` apenas se necessário para expor o descritor
- Criar teste: `scratch/test/Red/Foundation/test_cpm_registry_migration.py`
- Criar teste: `scratch/test/Red/Foundation/test_cpm_registry_e2e.cc`
- Criar teste: `scratch/test/Red/Foundation/test_cpm_registry_e2e.py`

**Interfaces:**
- Consome: `ProtocolRegistry`, broker de segurança, handlers e pipelines existentes.
- Produz: binding RX/TX do protocolo escolhido e evidência de equivalência; consumido por LDM, analyzer e planos futuros.

- [ ] **Passo 1 — Medir e escolher no gate**

Registrar, para CPM e SPATEM: número de símbolos específicos no handler, número de dependências de estado, cobertura de testes, disponibilidade de fixture PKI e resultado do E2E atual. SPATEM é a escolha proposta porque o handler atual depende principalmente de `SpatemMessage` e `spatemReplay`, enquanto CPM também acopla timestamp local, `cpmReplay` e `cpmReception`. A escolha só é aceite se o baseline de segurança e E2E do candidato passar.

- [ ] **Passo 2 — Escrever o teste RED de migração**

```python
runtime = (ROOT / "scratch/vanetza_integration/vanetza_runtime/"
           "vanetza_runtime.cc").read_text()
assert "SetBtpRxHandler(\n        2004" not in runtime
assert "BindRx(ProtocolId::Spatem" in runtime
```

O teste de fallback substitui 2004/Spatem por 2009/Cpm. O teste E2E deve verificar porta, AID, messageId, protocolVersion, verificação criptográfica, replay, `PacketContext` e entrega.

- [ ] **Passo 3 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Red/Foundation/test_spatem_registry_migration.py
python3 scratch/test/run_tests.py --test Red/Foundation/test_shared_registry_e2e.py
```

Resultado esperado: `FAIL` porque o handler ainda está registado diretamente.

- [ ] **Passo 4 — Migrar apenas o handler escolhido**

Criar o binding SPATEM que preserva o corpo atual do lambda: preencher `PacketContext`, escrever `SPATEM_RX_DISPATCH`, chamar `SpatemRxPipeline::Process` e registrar o resultado. Substituir o registo direto por `BindRx(ProtocolId::Spatem, ...)`. Não migrar CAM, DENM, CPM ou VAM nesta fatia.

- [ ] **Passo 5 — Confirmar GREEN e equivalência**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --test Red/Foundation/test_spatem_registry_migration.py
python3 scratch/test/run_tests.py --test Red/Foundation/test_shared_registry_e2e.py
python3 scratch/test/run_tests.py --test Red/Security/test_spatem_v3_sign_verify_runtime.py
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: `PASS`; TX/RX SPATEM mantém porta 2004, AID 137, messageId 4, protocolVersion 2 e mesmos eventos. Se SPATEM falhar no gate, executar o ramo CPM com porta 2009, AID 639, messageId 14, protocolVersion 2 e contagens de objetos preservadas:

```bash
python3 scratch/test/run_tests.py --test Red/Foundation/test_cpm_registry_migration.py
python3 scratch/test/run_tests.py --test Red/Foundation/test_cpm_registry_e2e.py
python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_synthetic_e2e.py
python3 scratch/test/run_tests.py --suite all
```

**Entregável testável:** um protocolo real dispatchado pelo registry, com E2E e regressão equivalentes.

---

### Tarefa 12.0.6 — LDM e frescura partilhadas

**Objetivo:** entregar estado válido e remover estado stale sem confundir identidades.

**Ficheiros:**
- Criar: `scratch/vanetza_integration/ldm/ldm_entry.h`
- Criar: `scratch/vanetza_integration/ldm/ldm_store.h`
- Criar: `scratch/vanetza_integration/ldm/ldm_store.cc`
- Criar teste: `scratch/test/Green/LDM/test_ldm_lifecycle.cc`
- Criar teste: `scratch/test/Green/LDM/test_ldm_lifecycle.py`
- Criar teste: `scratch/test/Red/LDM/test_ldm_freshness_rejection.cc`
- Criar teste: `scratch/test/Red/LDM/test_ldm_freshness_rejection.py`
- Modificar: `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc:403-441` para o protocolo primário
- Modificar fallback: `scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc` e `cpm/reception/cpm_reception_queue.h` se CPM for escolhido
- Modificar: `scratch/CMakeLists.txt:175-217`

**Interfaces:**
- Consome: `ItsFreshnessPolicy`, `ItsTimeConverter`, `ProtocolId`, `PacketContext` e mensagem semântica validada.
- Produz: `LdmKey`, `LdmEntry`, `LdmUpdateResult`, `LdmStore`; consumido por aplicações e analyzer.

- [ ] **Passo 1 — Escrever o teste RED**

```cpp
LdmStore store;
LdmUpdateResult result;
std::string reason;
LdmEntry entry{{ProtocolId::Spatem, 42, "intersection-7"},
               1000, 1000, 2000, std::string("spatem-state")};
assert(store.Upsert(entry, 1000, result, reason));
assert(result == LdmUpdateResult::Inserted);
LdmEntry older = entry;
older.generationTimeItsMs = 999;
assert(!store.Upsert(older, 1001, result, reason));
assert(result == LdmUpdateResult::StaleRejected);
assert(store.Expire(2000) == 1);
```

Testar também: mesma estação/domínio em protocolos diferentes não colide; GN_ADDR/MAC/packetId não entram na chave; TTL zero é rejeitado; `Get` no instante de expiração remove.

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/LDM/test_ldm_lifecycle.py
python3 scratch/test/run_tests.py --test Red/LDM/test_ldm_freshness_rejection.py
```

Resultado esperado: `FAIL` porque a LDM não existe.

- [ ] **Passo 3 — Implementar add/update/expire**

Usar a interface da secção 4.5. `Upsert` valida chave, TTL e ordenação; `Get` aplica expiração; `Expire` remove todas as entradas vencidas. O payload `std::any` só é lido pelo consumidor que conhece o tipo esperado.

- [ ] **Passo 4 — Integrar antes de `DELIVER_OK`**

No pipeline SPATEM, após identidade/replay e antes de `DELIVER`, criar uma entrada por intersectionId com `expiresAtItsMs` derivado da política aprovada. Se `Upsert` falhar, marcar drop e não emitir `SPATEM_DELIVER_OK`. No fallback CPM, atualizar objetos percebidos sem contar objetos como pacotes.

- [ ] **Passo 5 — Confirmar GREEN**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --test Green/LDM/test_ldm_lifecycle.py
python3 scratch/test/run_tests.py --test Red/LDM/test_ldm_freshness_rejection.py
python3 scratch/test/run_tests.py --test Red/Foundation/test_shared_registry_e2e.py
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: `PASS`; entrada nova atualizada, antiga rejeitada, expirada removida e nenhum stale entregue.

**Entregável testável:** ciclo LDM add/update/expire e frescura observável em runtime.

---

### Tarefa 12.0.7 — Analyzer e harness partilhados

**Objetivo:** generalizar métricas e fixtures sem perder relatórios CPM/SPATEM.

**Ficheiros:**
- Criar: `scratch/v2x_analyzer/protocols.py`
- Modificar: `scratch/v2x_analyzer/metrics/tx_pipeline.py:12-86`
- Modificar: `scratch/v2x_analyzer/metrics/rx_pipeline.py:12-109`
- Modificar: `scratch/v2x_analyzer/report.py` apenas onde o catálogo de protocolos é consumido
- Criar teste: `scratch/v2x_analyzer/tests/test_foundation_protocols.py`
- Criar teste: `scratch/test/Green/Foundation/test_protocol_catalog_parity.py`
- Criar teste: `scratch/test/Green/Foundation/test_fixture_matrix.py`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/valid.uper`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/truncated.uper`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/tampered.uper`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/out_of_domain.uper`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/valid.log`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/truncated.log`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/tampered.log`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/out_of_domain.log`
- Criar fixtures: `scratch/test/Green/Foundation/fixtures/mixed_protocols.log`
- Criar manifesto: `scratch/test/Green/Foundation/fixtures/fixture-manifest.json`

**Interfaces:**
- Consome: `ProtocolDescriptor`, eventos canónicos, parser existente e logs do E2E.
- Produz: `PROTOCOL_PROFILES`, métricas por protocolo e matriz de fixtures; consumido pelo closeout.

- [ ] **Passo 1 — Escrever o teste RED do catálogo**

```python
profiles = PROTOCOL_PROFILES
assert profiles["SPATEM"].btp_port == 2004
assert profiles["SPATEM"].its_aid == 137
assert profiles["CPM"].message_id == 14
assert len({field.name for field in fields(RxPipelineMetrics)}) == \
       len(fields(RxPipelineMetrics))
```

O último assertivo falha no baseline por causa de `verify_fail` duplicado.

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 -m pytest scratch/v2x_analyzer/tests/test_foundation_protocols.py -v
python3 scratch/test/run_tests.py --test Green/Foundation/test_protocol_catalog_parity.py
python3 scratch/test/run_tests.py --test Green/Foundation/test_fixture_matrix.py
```

Resultado esperado: `FAIL` porque o catálogo e as fixtures ainda não existem.

- [ ] **Passo 3 — Implementar o catálogo e corrigir o mapa**

Criar `ProtocolProfile` em Python com os mesmos campos neutros. Fazer `tx_pipeline.py` e `rx_pipeline.py` consumirem o catálogo para aliases, mantendo os nomes de eventos existentes. Remover o campo duplicado `verify_fail` sem alterar a semântica da contagem.

- [ ] **Passo 4 — Criar a matriz de fixtures**

O `fixture-manifest.json` declara, para cada fixture binária e de log, protocolo, estágio, resultado esperado, motivo de rejeição e hash. O harness deve distinguir `VERIFY_FAIL`, `DECODE_FAIL`, `REPLAY_DROP`, `FRESHNESS_DROP` e `DELIVER_OK`; não somar todas as falhas numa categoria.

- [ ] **Passo 5 — Confirmar GREEN e regressão**

```bash
python3 -m pytest scratch/v2x_analyzer/tests -v
python3 scratch/test/run_tests.py --test Green/Foundation/test_protocol_catalog_parity.py
python3 scratch/test/run_tests.py --test Green/Foundation/test_fixture_matrix.py
python3 scratch/test/run_tests.py --test Red/Foundation/test_shared_registry_e2e.py
```

Resultado esperado: `PASS`; relatórios CPM/SPATEM existentes preservados e catálogo C++/Python idêntico.

**Entregável testável:** analyzer sem drift de metadados e harness com rejeições diferenciadas.

---

### Tarefa 12.0.8 — Contratos transversais SAEM e MRM

**Objetivo:** disponibilizar catálogo e políticas comuns sem antecipar campos normativos não confirmados.

**Ficheiros:**
- Criar: `scratch/vanetza_integration/services/saem/saem_service_catalog.h`
- Criar: `scratch/vanetza_integration/services/saem/saem_service_catalog.cc`
- Criar: `scratch/vanetza_integration/services/saem/saem_permission_policy.h`
- Criar: `scratch/vanetza_integration/services/saem/saem_permission_policy.cc`
- Criar: `scratch/vanetza_integration/services/mrm/mrm_report.h`
- Criar: `scratch/vanetza_integration/services/mrm/mrm_transport_policy.h`
- Criar: `scratch/vanetza_integration/services/mrm/mrm_transport_policy.cc`
- Criar teste: `scratch/test/Green/Services/test_saem_catalog_contract.cc`
- Criar teste: `scratch/test/Green/Services/test_saem_catalog_contract.py`
- Criar teste: `scratch/test/Red/Services/test_mrm_transport_policy.cc`
- Criar teste: `scratch/test/Red/Services/test_mrm_transport_policy.py`
- Criar gate: `scratch/docs/RELEASE2/ETAPA_12_0_SAEM_MRM_GATE.md`

**Interfaces:**
- Consome: `ProtocolDescriptor` e perfil de segurança do broker.
- Produz: `SaemServiceRecord`, `SaemServiceCatalog`, `SaemPermissionPolicy`, `MrmReport` e `MrmTransportPolicy`; consumidos pelos planos 12.1–12.10 quando aplicável.

- [ ] **Passo 1 — Escrever o teste RED**

```cpp
SaemServiceCatalog catalog;
std::string error;
SaemServiceRecord spatem{"spatem", ProtocolId::Spatem, 2004, 137};
SaemServiceRecord unknown{"unknown", ProtocolId::Unknown, 0, 0};
assert(catalog.Register(spatem, error));
assert(!catalog.Register(spatem, error));
assert(!catalog.Register(unknown, error));
SaemPermissionPolicy permissions;
assert(!permissions.Allows(spatem, "unprovisioned-station"));
assert(!MrmReport{"report", 1000, {}, {1}}.Complete());
assert(!MrmReport{"report", 1000, {1}, {}}.Complete());
assert(!MrmTransportPolicy::Valid(
    {static_cast<MrmTransport>(11), "https://example.invalid/mrm", true, true}));
assert(!MrmTransportPolicy::Valid(
    {MrmTransport::HttpTls12, "https://example.invalid/mrm", false, true}));
assert(!MrmTransportPolicy::Valid(
    {MrmTransport::HttpTls13, "https://example.invalid/mrm", true, false}));
```

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Services/test_saem_catalog_contract.py
python3 scratch/test/run_tests.py --test Red/Services/test_mrm_transport_policy.py
```

Resultado esperado: `FAIL` porque os contratos não existem.

- [ ] **Passo 3 — Implementar apenas catálogo e políticas**

SAEM registra serviços derivados de descritores conhecidos e nega permissão por omissão. MRM valida TLS 1.2/1.3, endpoint e presença de conteúdo assinado/encriptado. Não realizar chamadas HTTP nem anunciar serviços em rede.

- [ ] **Passo 4 — Fechar o gate normativo**

Ler TS 104 091 V2.2.1 e TS 103 759 V2.2.1; registrar IDs de serviço, campos ASN.1, endpoints, transportes, perfis criptográficos e limites. Qualquer campo não confirmado mantém G-12.0.8 `BLOCKED` para implementação de rede.

- [ ] **Passo 5 — Confirmar GREEN**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --test Green/Services/test_saem_catalog_contract.py
python3 scratch/test/run_tests.py --test Red/Services/test_mrm_transport_policy.py
python3 scratch/test/run_tests.py --suite all
```

Resultado esperado: `PASS`; nenhuma chamada de rede e nenhum campo normativo inventado.

**Entregável testável:** contratos transversais com negação por omissão e gate documentado.

---

### Tarefa 12.0.9 — Regressão e closeout da fundação

**Objetivo:** consolidar evidência fonte/build/runtime/segurança/regressão e liberar os planos 12.1–12.10.

**Ficheiros:**
- Criar: `scratch/docs/RELEASE2/ETAPA_12_0_ACETACAO.md`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/acceptance-manifest.json`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/source-evidence.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/build-evidence.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/runtime-evidence.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/security-evidence.txt`
- Criar: `scratch/docs/RELEASE2/evidence/12_0/regression-evidence.txt`
- Criar teste: `scratch/test/Green/Foundation/test_foundation_acceptance.py`

**Interfaces:**
- Consome: todos os gates, relatórios, logs, hashes e resultados das tarefas anteriores.
- Produz: `FoundationAcceptanceManifest` e estado `CLOSED / VALIDATED` ou `BLOCKED`; consumido pelo roadmap e pelos planos individuais.

- [ ] **Passo 1 — Escrever o teste RED do manifesto**

```python
manifest = json.loads(ACCEPTANCE_MANIFEST.read_text())
required = {"source", "build", "runtime", "security", "regression"}
assert set(manifest["evidence"]) == required
assert all(item["status"] == "PASS"
           for item in manifest["acceptance"].values())
assert manifest["open_blocking_gates"] == []
```

- [ ] **Passo 2 — Executar e confirmar RED**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_foundation_acceptance.py
```

Resultado esperado: `FAIL` porque o manifesto ainda não existe.

- [ ] **Passo 3 — Executar a matriz final**

```bash
cmake --build cmake-cache --clean-first --target ns3.47-v2x_sumo-default -j2
python3 scratch/test/run_tests.py --suite all
python3 -m pytest scratch/v2x_analyzer/tests -v
python3 scratch/test/run_tests.py --test Red/Foundation/test_shared_registry_e2e.py
python3 scratch/test/run_tests.py --test Red/Security/test_certificate_chain_forgery.py
python3 scratch/test/run_tests.py --test Red/Security/test_ssp_mismatch.py
python3 scratch/test/run_tests.py --test Red/LDM/test_ldm_freshness_rejection.py
```

Repetir a regressão no worktree 26.09 se G-12.0.3 tiver escolhido esse prefixo. Registrar comando, exit code, artefacto e critério para cada linha.

- [ ] **Passo 4 — Confirmar GREEN e fechar documentação**

```bash
python3 scratch/test/run_tests.py --test Green/Foundation/test_foundation_acceptance.py
git -C /home/mmendes/final/ns-3.47 diff --check
git -C /home/mmendes/final/ns-3.47 status --short --branch
```

Resultado esperado: `PASS`, nenhum gate bloqueante e nenhuma regressão. Se algum gate falhar, o closeout permanece `BLOCKED` e os planos 12.1–12.10 não começam.

**Entregável testável:** manifesto de aceitação completo e estado de fundação verificável.

---

## 7. Matriz de aceitação

Estado inicial desta tarefa documental: `PASS` apenas para inventário de fonte; `BLOCKED` para gates; `NOT RUN` para build/runtime futuros.

| ID | Critério | Tarefa | Evidência esperada | Estado inicial |
|---|---|---|---|---|
| FOUND-01 | HEAD/branch/status/diff registados | 12.0.1 | Manifesto Git | PASS - source |
| FOUND-02 | Cinco alterações PKI/CRL preservadas | 12.0.1 | Patch e hashes | PASS - source |
| FOUND-03 | Branch/commit de baseline autorizado para alterações locais | 12.0.1 | Trabalho local autorizado; PRs #72–#74 são histórico publicado | PASS - escopo local |
| FOUND-04 | Prefixo 26.02 identificado sem mistura | 12.0.2 | Cache, headers, libs e build alvo | PASS |
| FOUND-05 | 26.09 construído isolado | 12.0.2 | Build/ctest/install 117/117 | PASS upstream |
| FOUND-06 | Regressão dupla CAM/DENM/SPATEM/CPM/VAM | 12.0.2 | Logs por prefixo | BLOCKED - a integração 26.09 não compila |
| FOUND-07 | Decisão Vanetza registada | 12.0.2 | Manter 26.02 até compatibilidade demonstrada | PASS - decisão provisória |
| FOUND-08 | Descriptor neutro sem tipos ASN.1 | 12.0.3 | Teste de compilação | NOT RUN |
| FOUND-09 | Registro único e lookup fail-closed | 12.0.3 | Contrato C++ | NOT RUN |
| FOUND-10 | Catálogo inicial com ports/AIDs/messageIds | 12.0.3 | Contrato C++ | NOT RUN |
| FOUND-10B | Famílias/perfis com AID partilhado e transporte IP sem BTP | 12.0.3 | Teste sintético AVM + `TransportRequest` | NOT RUN |
| FOUND-11 | Backend criptográfico real | 12.0.4 | Autoteste e link | NOT RUN |
| FOUND-12 | Cadeia AT→AA→Root verificada | 12.0.4 | Teste positivo/negativo | NOT RUN |
| FOUND-13 | SSP validado, não apenas PSID | 12.0.4 | Teste de mismatch | NOT RUN |
| FOUND-14 | Trust/issuer/CRL ausentes rejeitam | 12.0.4 | Teste fail-closed | NOT RUN |
| FOUND-15 | Forjado/expirado/revogado/fora da região rejeitados | 12.0.4 | Matriz security | NOT RUN |
| FOUND-16 | Migração escolhida por medição | 12.0.5 | Gate de acoplamento | BLOCKED |
| FOUND-17 | SPATEM ou CPM dispatchado pelo registry | 12.0.5 | E2E | NOT RUN |
| FOUND-18 | Comportamento externo preservado | 12.0.5 | Comparação TX/RX | NOT RUN |
| FOUND-19 | LDM add/update/expire | 12.0.6 | Teste lifecycle | NOT RUN |
| FOUND-20 | Stale/out-of-order não atualizam LDM | 12.0.6 | Teste negativo | NOT RUN |
| FOUND-21 | Identidades separadas | 12.0.6 | Teste de chaves | NOT RUN |
| FOUND-22 | Analyzer C++/Python sem drift | 12.0.7 | Teste de paridade | NOT RUN |
| FOUND-23 | Fixtures positivas/negativas diferenciadas | 12.0.7 | Matriz de harness | NOT RUN |
| FOUND-24 | Relatórios CPM/SPATEM preservados | 12.0.7 | Suite analyzer | NOT RUN |
| FOUND-25 | Catálogo SAEM e negação por omissão | 12.0.8 | Contrato | NOT RUN |
| FOUND-26 | MRM TLS 1.2/1.3 e conteúdo assinado/encriptado | 12.0.8 | Política | NOT RUN |
| FOUND-27 | Gate normativo SAEM/MRM fechado | 12.0.8 | TS/CDD documentados | BLOCKED |
| FOUND-28 | Build de produção PASS | 12.0.9 | `ns3.47-v2x_sumo-default` | NOT RUN |
| FOUND-29 | Suite Green+Red e analyzer PASS | 12.0.9 | Logs de teste | NOT RUN |
| FOUND-30 | Regressão anterior PASS | 12.0.9 | Matriz por protocolo | NOT RUN |
| FOUND-31 | Manifesto final sem gates bloqueantes | 12.0.9 | Aceitação | NOT RUN |

---

## 8. Evidência mínima por fase

### 8.1 Taxonomia

| Tipo | O que prova | Artefactos |
|---|---|---|
| Source | Requisito reflectido no código e testes | path:line, diff, fixtures, contrato |
| Build | Compilação/linkagem com um prefixo único | CMake,Ninja,exit code,símbolos |
| Runtime | Comportamento observado no simulador | logs TX/RX, contadores, E2E |
| Security | Cadeia, assinatura, SSP, CRL e replay | vetores positivos/negativos |
| Regression | Protocolos anteriores preservados | matriz CAM/DENM/SPATEM/CPM/VAM |

Cada `PASS` registra comando, exit code, artefacto, hash quando aplicável e critério verificado. Não reutilizar logs de outra versão como prova.

### 8.2 Estrutura de evidência

```text
scratch/docs/RELEASE2/evidence/12_0/
├── baseline-manifest.json
├── pki-crl.patch
├── pki-crl.sha256
├── vanetza-gate-report.json
├── vanetza-26.02-build.txt
├── vanetza-26.09-build.txt
├── vanetza-26.02-runtime.txt
├── vanetza-26.09-runtime.txt
├── source-evidence.txt
├── build-evidence.txt
├── runtime-evidence.txt
├── security-evidence.txt
├── regression-evidence.txt
└── acceptance-manifest.json
```

Os artefactos novos podem permanecer ignorados por `.gitignore:*`. A decisão de rastreabilidade é parte de G-12.0.1; este plano não altera o ignore nem força stage.

### 8.3 Evidência de fonte já coletada

Os caminhos `vanetza-upstream/...` são relativos a `/home/mmendes/Documents/Qoder/2026-11-29/e471f35c`; os demais são relativos a `/home/mmendes/final/ns-3.47`.

| Path | Linhas | Facto |
|---|---|---|
| `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md` | 137-180 | Descriptor e migração aprovados |
| `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md` | 182-231 | Fundação 12.0 |
| `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md` | 613-688 | Segurança, replay e PacketContext |
| `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md` | 967-1101 | Regressão e evidência |
| `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md` | 423-534 | Autoridade de identidade e separação |
| `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md` | 731-803 | PKI, SSP e fail-closed |
| `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md` | 852-932 | LDM, frescura e replay |
| `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc` | 275-755 | Handlers por porta |
| `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h` | 8-30 | Perfis V3 atuais |
| `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc` | 129-194 | Fail-closed atual |
| `vanetza-upstream/vanetza/facilities/CMakeLists.txt` | 1-14 | Facilities 26.09 |
| `vanetza-upstream/vanetza/security/v3/certificate_validator.cpp` | 69-104,168-173,250-256 | Limitações do validador |
| `vanetza-upstream/vanetza/security/v3/certificate.cpp` | 212-225,595-615 | PSID versus SSP |

---

## 9. Riscos e mitigação

| Risco | Impacto | Mitigação | Gate |
|---|---|---|---|
| Perda de trabalho PKI/CRL | Alteração destrutiva e baseline falso | Manifesto, patch, hashes e autorização antes de código | G-12.0.1 |
| Mistura Vanetza 26.02/26.09 | ABI/codec/segurança incompatíveis | Prefixos e worktrees isolados; regressão dupla | G-12.0.2/G-12.0.3 |
| Novos ficheiros ignorados | Fundação não reproduzível em clone | Decisão explícita de rastreabilidade; sem alterar ignore | G-12.0.1 |
| Cadeia aceite sem assinaturas | Confiança indevida | Validador criptográfico e testes de certificado forjado | G-12.0.4 |
| PSID tratado como SSP | Permissão excessiva | Comparação exata de bitmap/mask | G-12.0.4 |
| Backend default dummy | Assinatura sem valor criptográfico | Autoteste com dados adulterados e evidência de link | G-12.0.4 |
| Handler copiado por protocolo | Deriva e regressões | Registry e migração incremental | G-12.0.5 |
| Migração CPM demasiado acoplada | Risco de regressão R2 | Medição e fallback SPATEM/CPM explícito | G-12.0.5 |
| Stale persistente na LDM | Informação perigosa | TTL, ordenação e expiração testadas | G-12.0.6 |
| Identidades confundidas | Impersonação/rastreabilidade errada | Chave LDM separada e `PacketContext` único | G-12.0.6 |
| Analyzer drift | Métricas enganosas | Paridade C++/Python e fixtures mistas | G-12.0.7 |
| SAEM/MRM antecipados | Implementação de draft/valores errados | Contratos mínimos e gate publicado-only | G-12.0.8 |
| Regressão VAM mal interpretada | Declarar VBS completo | VAM está `DONE_WITH_SCOPE_LIMITS`; manter as limitações explícitas | G-12.0.9 |
| Evidência histórica reutilizada | Falso PASS | Logs e hashes da execução corrente | G-12.0.9 |

---

## 10. Definição de DONE

A Etapa 12.0 está `CLOSED / VALIDATED` apenas quando:

```text
baseline PKI/CRL preservado e autorizado
Vanetza 26.02/26.09 comparado sem mistura
ProtocolDescriptor e registry testados
SPATEM ou CPM migrado com comportamento equivalente
cadeia criptográfica, SSP, CRL e assinatura validados
AID/perfil desconhecido ou não configurado rejeitado
LDM add/update/expire e frescura validados
analyzer e harness sem drift e com fixtures negativas
SAEM/MRM com contratos e gates normativos registados
CAM/DENM/SPATEM/CPM/VAM sem regressão
build de produção, suite e analyzer PASS
manifesto final sem gates bloqueantes
```

`DONE` não significa interoperabilidade OTA, certificação ETSI, conclusão VAM ou implementação dos protocolos 12.1–12.10. Os planos individuais só podem começar após esta aceitação e aprovação própria.

---

## 11. Próximo passo após aprovação

Executar 12.0.1 e obter a decisão de baseline. Em seguida executar 12.0.2. Nenhuma alteração de runtime, segurança ou transporte deve preceder esses dois gates. A migração concreta é decidida em 12.0.5; SPATEM é a proposta primária, não uma decisão já executada.

---

## 12. Referências

### Normativas

- ETSI TS 103 301 V2.3.1: https://etsi.org/deliver/etsi_ts/103300_103399/103301/02.03.01_60/ts_103301v020301p.pdf
- ETSI TS 103 248 V2.5.1: https://etsi.org/deliver/etsi_TS/103200_103299/103248/02.05.01_60/ts_103248v020501p.pdf
- ETSI TS 102 965 V2.4.1: https://etsi.org/deliver/etsi_ts/102900_102999/102965/02.04.01_60/ts_102965v020401p.pdf
- ETSI TS 103 097: https://www.etsi.org/deliver/etsi_ts/103000_103099/103097/
- ETSI TS 103 324 V2.1.1: https://www.etsi.org/deliver/etsi_ts/103300_103399/103324/02.01.01_60/ts_103324v020101p.pdf
- ETSI TS 104 091 V2.2.1: https://etsi.org/deliver/etsi_ts/104000_104099/104091/02.02.01_60/ts_104091v020201p.pdf
- ETSI TS 103 759 V2.2.1: https://etsi.org/deliver/etsi_ts/103700_103799/103759/02.02.01_60/ts_103759v020201p.pdf

### Projeto e implementação

- Especificação mestre: `scratch/docs/RELEASE2/ETAPA_12_ROADMAP_V2X_RELEASE2.md`
- Plano CPM: `scratch/docs/CPM/ETAPA_10_CPM_PLANO.md`
- Plano VAM: `scratch/docs/VAM/ETAPA_11_VAM_PLANO.md`
- Plano SPATEM: `scratch/docs/SPATEM/ETAPA_9_SPATEM_PLANO.txt`
- Runtime: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc`
- Perfis V3: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h`
- Verify dispatcher: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.cc`
- Upstream Vanetza: https://github.com/riebl/vanetza
- Checkout local upstream: `/home/mmendes/Documents/Qoder/2026-11-29/e471f35c/vanetza-upstream`
- Commit upstream auditado: `12eb84d6fac022d1b5d942bad08707a0c9a1291a`

---

## Apêndice A — Hashes do trabalho PKI/CRL observado

```text
fda1a1945be9d7faf4313a08012681d09d2a3a44f3977bf9968a0d267ca9dd48  scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc
c835ff857aba43988d1602dc4cdbca48fbe5f96bf479e1a51bdbcac87f0e2a42  scratch/test/Red/CPM/test_cpm_synthetic_e2e.py
c13520d2045b119ac660560a4f44faca747e0631229bd2705d44278c55c7e35b  scratch/test/Red/Context/test_vehicle_credential_discovery.py
4cb7ce8187f5a74a1844edbce843a184d940743f6ddc617f1a74102d9d06080a  scratch/test/Red/Security/test_v3_pki_fixture.py
a9f9e7abdf7bb3e92fd067f82820d51c78fc104d02b14c04136a0e7e7f60fe42  scratch/test/support/pki_fixture.py
```

Estes hashes são evidência dos cinco ficheiros rastreados observados durante a escrita do plano. Os dois ficheiros não rastreados concorrentes não são incluídos porque estavam a ser escritos por outro processo; a Tarefa 12.0.1 deve inventariar e hashear tudo antes de qualquer implementação.

---

**Estado do documento:** PROPOSED — execução autorizada nesta conversa. Gates funcionais/normativos continuam a bloquear apenas as fatias que dependem deles; o gate Vanetza 26.09 permanece bloqueado pela incompatibilidade documentada.
**Próxima fase autorizada após aprovação:** 12.0.1 — Baseline e preservação PKI/CRL.
