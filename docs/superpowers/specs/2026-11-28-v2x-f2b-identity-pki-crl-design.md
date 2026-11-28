# F2B — Identidade certificado→estação, PKI efémera e CRL contínua

Data: 28 de novembro de 2026.
Estado: design aprovado em conversa; implementação não iniciada.
Branch: `integration/v2x-f2b-identity-pki-crl`.
Base: `main` em `a3af7a9cca3291bd9ecc6554abb772fbcef7cfd6`.

## 1. Objectivo

Fechar os gates semânticos de segurança que faltam da Fase 2: vincular o certificado V3 verificado à identidade ITS-S resolvida, gerar PKI/CRL de teste sem dependências externas e manter a revogação válida durante toda a execução.

O resultado deve impedir que um ticket válido para A seja usado no endpoint B, mesmo que o payload declare `stationId` B, e garantir que uma CRL expirada ou inválida nunca seja usada como se estivesse válida.

## 2. Contexto e evidência

- `PacketContext` RX guarda `verificationPerformed`, `verificationSucceeded`, `verificationReport` e `verifiedItsAid`, mas não guarda `VerifyConfirm.certificate_id`.
- Os verificadores Vehicle/SPATEM/CPM obtêm o veredito criptográfico real, mas não registam a identidade do certificado verificado.
- Os pipelines comparam o `stationId` do payload com o emissor resolvido por link MAC/MID/IPv4; isso não prova que a chave verificada pertença àquela estação.
- `V2xV3CrlLoader::Load` valida `thisUpdate/nextUpdate` apenas no instante do carregamento e devolve um `RevocationMemoryLookup` sem metadados temporais.
- Os três domínios carregam a CRL uma vez nos construtores dos verificadores.
- O emissor V3 standard existente em `/home/mmendes/final/v2x-pki-lab` suporta Vehicle dual AID 36/37 e SPATEM AID 137; não cobre CPM AID 639 nem emissão de CRL.
- Sete testes All continuam condicionados a variáveis PKI externas.

Estes factos correspondem aos GAP-012, GAP-015 e GAP-016 do roadmap.

## 3. Âmbito

### Incluído

1. Registry local confiável `HashedId8→stationId`.
2. Propagação do certificado verificado no `PacketContext`.
3. Binding certificado→estação para CAM, DENM, SPATEM e CPM.
4. Emissor V3 de teste integrado no repositório.
5. Perfis CAM-only, DENM-only, Vehicle dual, SPATEM e CPM.
6. CRLs Root-assinadas vazias e de revogação do AA.
7. Snapshot CRL com `nextUpdate`, refresh atómico, lazy e agendado.
8. Fixtures temporárias automáticas e remoção dos skips PKI após E2E verde.
9. Validação uniforme da política de paths canónicos/sem symlinks nos domínios Vehicle, SPATEM e CPM.
10. Documentação, revisão e gate F2 completo.

### Excluído

1. Binding para VAM/AID 638, que continua evaluation-only.
2. Revogação leaf AT/RSU ou linkage-value CRL.
3. PKI de produção, rotação de pseudónimos ou HSM.
4. Conclusão TX, replay/DCC bounds e ingestão SUMO robusta.
5. MQTT, NAP, aplicação exterior e interoperabilidade externa.
6. Alteração dos perfis UPER ou dos envelopes BTP/GeoNetworking.

## 4. Arquitetura de identidade

### 4.1 Registry confiável

Novo componente `V2xV3IdentityRegistry`, com uma instância por processo de simulação.

Interface conceptual:

```cpp
class V2xV3IdentityRegistry final
{
public:
    static V2xV3IdentityRegistry& Instance() noexcept;

    bool Register(
        const vanetza::security::HashedId8& certificateId,
        std::uint32_t stationId,
        std::string& error);

    std::optional<std::uint32_t> FindStationId(
        const vanetza::security::HashedId8& certificateId) const;

    bool Validate(
        const ns3::PacketContext& context,
        std::uint32_t expectedStationId,
        std::string& error) const;

    void Clear() noexcept;
};
```

Regras:

- Um `HashedId8` só pode pertencer a um `stationId`.
- Várias credenciais podem pertencer ao mesmo `stationId` para suportar rotação.
- O registry é populado apenas por configuração/credenciais locais confiáveis; pacotes recebidos nunca criam entradas.
- `Clear()` é chamado no início e no fim da simulação e nos testes que isolam o registry.
- A identidade do certificado é representada em hex canónico, minúsculo e com 16 dígitos.

### 4.2 Resultado V3 neutro

`PacketContext` ganha:

```cpp
std::string verifiedCertificateIdHex;
```

Os verificadores Vehicle, SPATEM e CPM preenchem este campo somente quando `VerifyConfirm.certificate_id` está presente. O campo é limpo em `Reset()` e não é preenchido a partir do signer identifier ainda não verificado.

### 4.3 População do registry

- `DenmV3SignService` recebe o `stationId` do veículo e regista o certificado activo em `ReloadActiveCredential()`.
- A rotação de credencial regista o novo certificado para o mesmo `stationId`; o certificado anterior deixa de ser activo, mas a sua revogação continua a ser tratada pela CRL.
- `SpatemV3SignService` e `CpmV3SignService` recebem o `stationId` do RSU e registam o ticket após validação certificado/chave.
- Falha de registo, colisão ou digest ausente é fatal na inicialização do signer.

### 4.4 Pontos de binding

- **CAM:** em `RxVerify::Process`, após sucesso criptográfico e antes do decode, contra `sender.identity.stationId`.
- **SPATEM:** após o gate V3 e antes do decode, contra `context.senderStationId` resolvido pelo boundary RX.
- **CPM:** após o gate V3 e antes do decode, contra `context.senderStationId`.
- **DENM:** o MID GeoNetworking é resolvido antes do decode; o certificado é validado contra `gnSource->identity.stationId`. Após o decode, o `ActionID.originatingStationId` continua a ser comparado com essa mesma origem.

O DENM encaminhado continua a distinguir emissor imediato de origem semântica.

### 4.5 Razões de rejeição

| Condição | Razão |
|---|---|
| `certificate_id` ausente após V3 success | `v3_certificate_identity_missing` |
| Certificado não registado localmente | `v3_certificate_identity_unregistered` |
| Certificado registado para outra estação | `v3_certificate_identity_mismatch` |
| Colisão de registo | Falha de inicialização |

O mismatch é registado sem conteúdo sensível e bloqueia decode/replay/entrega.

## 5. Emissor PKI efémera

### 5.1 Integração

Criar o utilitário de teste `v2x_test_pki_issuer`, adaptado do emissor standard V3 já auditado no laboratório local. O utilitário é compilado contra Vanetza/OpenSSL e não é usado em runtime de produção.

### 5.2 Perfis

| Perfil | Domínio | AIDs Root/AA | AIDs AT/RSU |
|---|---|---|---|
| `vehicle-cam-only` | Vehicle | 36 | 36 |
| `vehicle-denm-only` | Vehicle | 37 | 37 |
| `vehicle-dual-aid` | Vehicle | 36,37 | 36,37 |
| `spatem-rsu` | RSU SPATEM | 137 | 137, SSP `01 80` |
| `cpm-rsu` | RSU CPM | 639 | 639, SSP de projecto `01` |

O SSP CPM é uma política explícita do projecto, não uma alegação normativa; o runtime actual exige presença do AID 639.

### 5.3 Saída

Cada execução cria um diretório imutável com:

- `authorities/root/` e `authorities/aa/`;
- `trust-store/trusted-root.cert`;
- `certificate-chain/root.cert` e `aa.cert`;
- `issued-tickets/<perfil>/<id>-ticket-000.cert` e `.pem`;
- `revocation/crl.oer`;
- `credential-map.tsv` para veículos;
- `manifest.txt` com perfil, AIDs, validade, hashes e digests.

A emissão é feita em staging privado e publicada por rename atómico no mesmo filesystem. Chaves têm modo `0600`; diretórios `0700`; ficheiros públicos `0644`. Não existe sobrescrita.

### 5.4 CRLs emitidas

- CRL Root-assinada, AID 622, com `thisUpdate/nextUpdate`.
- Variante vazia, sem revogações.
- Variante que revoga o digest do AA.
- A assinatura, o round-trip OER e a validade são verificados antes da publicação.
- Leaf/linkage-value continuam fora do escopo.

### 5.5 Fixtures Python

Um helper de suporte invoca o emissor para criar diretórios temporários por domínio/perfil, injeta os caminhos nos testes e remove tudo no fim. A suite deixa de depender de `V2X_TEST_VEHICLE_PKI_RUN_DIR`, `V2X_TEST_VEHICLE_PKI_DUAL_RUN_DIR` ou `CPM_SYNTHETIC_E2E_PKI`.

## 6. CRL contínua

### 6.1 Snapshot

`V2xV3CrlLoader` passa a devolver:

```cpp
struct V2xV3CrlSnapshot
{
    std::unique_ptr<vanetza::security::v3::RevocationMemoryLookup> lookup;
    vanetza::security::v3::Time32 nextUpdate{};
};
```

O snapshot só é publicado depois de validar envelope, assinatura Root, AID 622, ASN.1, entradas e intervalo temporal.

### 6.2 Manager

Novo `V2xV3CrlManager` implementa `RevocationLookup` e mantém um `shared_ptr` para o snapshot corrente.

Responsabilidades:

- `EnsureValid(now)`: devolve `false` se não houver snapshot válido.
- Reload lazy quando `now >= nextUpdate`.
- Troca atómica do snapshot somente após reload completo e válido.
- CRL inválida não substitui a válida; se a válida já expirou, a verificação falha fechada.
- `is_revoked()` delega no snapshot corrente; sem snapshot, comporta-se fail-closed.
- Mutex protege a troca e a leitura do snapshot.

### 6.3 Verificador CRL dedicado

O reload usa um verificador CRL separado, com o mesmo Root/AA/backend mas sem `RevocationLookup` de aplicação. Isto evita recursão quando o CRL é verificado pelo mesmo validator que consulta o manager.

### 6.4 Agendamento

- O manager agenda refresh em `max(1 s, (nextUpdate - now) / 2)`, garantindo pelo menos um evento antes da expiração.
- O evento ns-3 é cancelado/substituído a cada reload.
- O callback captura um estado `weak_ptr`, evitando uso após destruição do verifier.
- Testes unitários podem desactivar o agendamento e avançar `ManualRuntime`; `EnsureValid` mantém a semântica lazy.

### 6.5 Integração nos domínios

Os verificadores Vehicle, SPATEM e CPM:

1. Constroem o manager com a CRL inicial.
2. Anexam o manager ao `DefaultCertificateValidator`.
3. Chamam `EnsureValid(runtime.now())` antes de cada verificação de aplicação.
4. Se falhar, devolvem `Configuration_Problem` com razão `crl_unavailable`, sem consultar o snapshot expirado.

## 7. Fluxos

TX:

`credencial local → registry certificado→estação → signer V3 → BTP/GeoNet`

RX:

`GeoNet/BTP → V3 verify → PacketContext.verifiedCertificateIdHex → registry binding → decode → freshness → replay → entrega`

CRL:

`timer/expiração → loader com verificador dedicado → snapshot válido → swap atómico → validator`

## 8. Política de erros

| Falha | Resposta |
|---|---|
| Certificado ausente no veredito | Rejeitar antes de decode |
| Certificado não registado | Rejeitar; `v3_certificate_identity_unregistered` |
| Certificado de outra estação | Rejeitar; `v3_certificate_identity_mismatch` |
| Colisão de certificado no registry | Falhar inicialização |
| CRL expirada sem reload | `crl_unavailable`; fail-closed |
| CRL nova inválida | Não substituir a válida; falhar se a válida expirou |
| CRL recuperada e válida | Swap atómico e retoma |
| Emissão PKI incompleta | Falhar geração; não publicar diretório parcial |
| Chave privada em log/Git | Proibido; scan e permissões obrigatórios |

## 9. Estratégia de testes

### 9.1 Identidade

- Registo, consulta, colisão, rotação e `Clear`.
- Certificado recebido não altera o registry.
- Binding positivo e negativo para AIDs 36, 37, 137 e 639.
- Ticket A no endpoint B com payload station B.
- DENM encaminhado: certificado da origem, não do emissor imediato.

### 9.2 PKI

- Assinaturas Root/AA/AT, permissões e SSP por perfil.
- Validade, expiração, AID errado e certificado/chave incompatível.
- Paths canónicos, symlinks, modos e ausência de sobrescrita.
- CRL vazia, CRL revogando AA, round-trip OER e assinatura.

### 9.3 CRL

- Snapshot inicial válido.
- Atravessar `nextUpdate` sem refresh produz fail-closed.
- Substituição atómica por CRL novo permite recuperação.
- CRL inválida não substitui a válida.
- Refresh agendado antes da expiração e callback após destruição.

### 9.4 Integração

- Cenários CAM/DENM/SPATEM/CPM com PKI emitida automaticamente.
- Os sete skips só são removidos depois de os cenários passarem.
- All, analyzer, build, secret scan e revisão independente no commit final.

## 10. Critérios de aceitação

1. Nenhuma mensagem é entregue sem binding certificado→estação.
2. Ticket A no endpoint B falha para AIDs 36, 37, 137 e 639.
3. O caso positivo com binding correcto passa.
4. A suite gera PKI efémera sem variáveis externas.
5. CRL expirada sem refresh produz rejeição; CRL novo assinado recupera.
6. CRL inválida nunca substitui uma válida.
7. Nenhuma chave privada ou credencial é versionada ou registada em logs.
8. All fica verde sem skips ocultos; os sete skips PKI são removidos apenas com E2E aprovado.
9. A política de paths canónicos/sem symlinks tem o mesmo resultado nos três domínios.
10. A documentação descreve o perfil real de identidade, PKI e CRL.

## 11. Riscos e mitigação

- **Registo incompleto de credenciais:** registo no signer e validação obrigatória antes de TX.
- **Rotação e certificados antigos:** múltiplas entradas por estação; CRL continua a governar revogação.
- **Recursão CRL/validator:** verificador CRL dedicado sem lookup de aplicação.
- **Callback após destruição:** estado `weak_ptr` e cancelamento do evento.
- **Fixtures não reproduzíveis:** emissor versionado, staging atómico e manifesto.
- **Expiração durante a suite:** validade controlada e geração por cenário.
- **Segredos nos testes:** chaves apenas em diretórios temporários `0600`, scan e `.gitignore`.

## 12. Rollout e rollback

- F2B.1: registry/binding com testes sintéticos.
- F2B.2: emissor e fixtures automáticas.
- F2B.3: manager CRL e integração nos três domínios.
- F2B.4: E2E, remoção de skips, documentação e gate.
- Cada commit exige confirmação local e suite verde; nenhum push implícito.
- Rollback remove o commit da fatia e restaura o comportamento anterior, sem tocar em `main` directamente.
