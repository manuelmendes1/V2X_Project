# F2A — Relógio ITS comum e freshness

Data: 28 de novembro de 2026.
Estado: design aprovado em conversa; implementação não iniciada.
Branch: `integration/v2x-f2a-its-clock`.
Base: `116c2c8aedb9c5e3210ff61f47976785d1205ef9`.

## 1. Objetivo

Criar uma única conversão verificada entre o tempo relativo ns-3 e o tempo absoluto ITS, aplicá-la à geração e recepção dos serviços temporais e eliminar o uso de tempo relativo como TimestampIts.

O resultado deve permitir que CAM, DENM, SPATEM, CPM e VAM partilhem a mesma época ITS, que os campos UPER representem o instante correto e que mensagens antigas ou futuras sejam rejeitadas por uma política de freshness explícita.

## 2. Contexto e evidência

- `SimulationContext::itsStartTime` já guarda a configuração UTC, mas não existe um valor parseado e partilhado.
- `ItsStartTimeParser` já converte UTC para TAI/ITS e trata leap seconds.
- `CamBuilder` calcula `generationDeltaTime` como `Simulator::Now().GetMilliSeconds() % 65536`, sem somar a época ITS.
- `DenmBuilder` usa `triggerTimestampUs / 1000` diretamente como `detectionTimeItsMs` e `referenceTimeItsMs`.
- O scheduler DENM produz `triggerTimestampUs` a partir do relógio ns-3 relativo.
- SPATEM, CPM, VAM e os position providers já compõem manualmente `itsStartTime + elapsed`, mas não partilham um helper de overflow/conversão.
- O `PacketContext` RX guarda apenas o timestamp ns-3 relativo; não existe instante ITS de recepção para validar freshness.
- Não há política de freshness temporal nas pipelines RX atuais.

Estes factos correspondem aos GAP-013 e GAP-014 do roadmap e ao achado A-04 da auditoria local.

## 3. Âmbito

### Incluído

1. Conversor ITS comum, com verificação de domínio e overflow.
2. Parse da época uma única vez no arranque e disponibilização no `SimulationContext`.
3. CAM GDT absoluto derivado do TimestampIts.
4. DENM `detectionTimeItsMs` e `referenceTimeItsMs` distintos e corretos.
5. Uso do conversor pelos emissores SPATEM/CPM/VAM e position providers temporais.
6. Timestamp ITS de recepção no `PacketContext`.
7. Validação de freshness para CAM, DENM, SPATEM e CPM.
8. Testes positivos, negativos, de fronteira, overflow e UPER.
9. Atualização da documentação de arquitetura e estado atual.

### Excluído

1. Binding certificado→estação.
2. CRL contínua, reload e PKI efémera.
3. Conclusão TX, replay, DCC e ingestão SUMO.
4. Operação VAM TX/RX.
5. MQTT, NAP e aplicação exterior.
6. Calibração de desempenho ou limites de carga.

## 4. Arquitetura

### 4.1 `ItsTimeConverter`

Novo componente em `scratch/vanetza_integration/context/its_time/`.

Responsabilidades:

- Receber uma época ITS já parseada e um elapsed ns-3 em microssegundos.
- Verificar que a época e o elapsed são não negativos e que a soma não excede `int64_t`.
- Converter para milissegundos com divisão inteira para baixo, determinística e testada; submicrossegundos não criam arredondamento dependente de plataforma.
- Verificar o intervalo TimestampIts `0..2^42-1`.
- Derivar `generationDeltaTime = timestampItsMs % 65536`.
- Validar freshness absoluta e modular com janelas explícitas.
- Resolver referências UTC SPATEM para ITS usando anos candidatos e a conversão inversa exacta, incluindo duração real do ano e segundos extra.

Interface conceptual:

```cpp
struct ItsTimestamp
{
    std::int64_t millisecondsIts = -1;
    std::uint16_t generationDeltaTime = 0;
};

struct ItsFreshnessPolicy
{
    std::uint32_t maximumAgeMs = 0;
    std::uint32_t maximumFutureSkewMs = 0;
    bool Valid() const noexcept;
};

class ItsTimeConverter final
{
public:
    static bool Resolve(
        const vanetza::Clock::time_point& epoch,
        std::int64_t elapsedUs,
        ItsTimestamp& output,
        std::string& error);

    static bool ValidateAbsoluteFreshness(
        std::int64_t messageTimestampItsMs,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);

    static bool ValidateCamFreshness(
        std::uint16_t generationDeltaTime,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);
};
```

O conversor não conhece ns-3, serviços, certificados ou pipelines. A dependência de `vanetza::Clock` limita-se ao tipo temporal já adotado pelo projeto.

### 4.2 Época no `SimulationContext`

- `itsStartTime` continua como representação textual canónica.
- É adicionado `std::optional<vanetza::Clock::time_point> itsEpoch`.
- Uma função de configuração parseia `itsStartTime` uma única vez e só publica `itsEpoch` após sucesso.
- O arranque rejeita CAM/DENM/SPATEM/CPM/VAM temporais sem época válida; não existe fallback relativo.
- Os testes podem configurar a época diretamente, sem repetir parsing em cada builder.

### 4.3 CAM

- `CamBuilder` resolve `ItsTimestamp` com `itsEpoch + Simulator::Now()`.
- `camInput.generationDeltaTime` recebe o módulo calculado pelo conversor.
- O timestamp ITS resolvido é guardado no `PacketContext` TX para observabilidade e contratos.
- Falha de resolução produz contexto inválido e razão explícita, sem enviar CAM.

### 4.4 DENM

- O scheduler continua a registar o elapsed ns-3 do evento em `triggerTimestampUs`.
- `DenmBuilder` calcula:
  - `detectionTimeItsMs = itsEpoch + triggerTimestampUs`;
  - `referenceTimeItsMs = itsEpoch + now`.
- Se a deteção for posterior à referência, a geração falha com `denm_detection_after_reference` e o ActionID não é consumido.
- Os dois campos deixam de ser artificialmente iguais.
- A validação de identidade e posição existente é preservada.
- Falha de tempo invalida o contexto antes do encode.

### 4.5 SPATEM, CPM, VAM e position providers

- A composição manual de época e elapsed é substituída pelo conversor.
- SPATEM continua a converter TimestampIts para os campos UTC/CDD existentes.
- CPM continua a usar `referenceTimeItsMs` e deltas já validados.
- VAM continua evaluation-only; apenas a referência temporal do encoder é unificada.
- Nenhum formato UPER ou perfil de serviço é alterado.

### 4.6 Recepção e freshness

- `PacketContext` ganha `itsTimestampMs`, com `-1` como ausência.
- `RxContextBuilder` resolve o instante ITS de recepção e falha fechado se a época não estiver disponível.
- As fixtures de teste passam a fornecer explicitamente o instante ITS; não há bypass de produção.
- CAM valida `generationDeltaTime` com diferença modular wrap-aware.
- DENM valida `referenceTimeItsMs`, não `detectionTimeItsMs`, para freshness.
- SPATEM valida o timestamp absoluto decodificado. `ItsUtcTimeReference` inclui o ano; `ItsStartTimeParser::ConvertToIts` resolve `minuteOfYear/dSecond` com leap seconds. A freshness testa os anos anterior/actual/seguinte e escolhe o instante ITS mais próximo, evitando wrap fixo de 527040 minutos.
- CPM valida `referenceTimeItsMs`.
- VAM não recebe operacionalmente nesta fase.

Política inicial de projeto, não normativa:

| Serviço | Idade máxima | Skew futuro máximo |
|---|---:|---:|
| CAM | 1000 ms | 1000 ms |
| DENM | 5000 ms | 1000 ms |
| SPATEM | 1000 ms | 1000 ms |
| CPM | 1000 ms | 1000 ms |

Para CAM, a soma das janelas deve ser inferior a 32768 ms para evitar ambiguidade modular. Os valores são política científica inicial e serão recalibrados na fase de desempenho, sem alterar o contrato do conversor.

## 5. Fluxo de dados

TX:

`--itsStartTime → ItsStartTimeParser → SimulationContext::itsEpoch → ItsTimeConverter → CAM/DENM/SPATEM/CPM/VAM → UPER`

RX:

`access/GeoNet/BTP → RxContextBuilder → itsEpoch + now → PacketContext.itsTimestampMs → decode → freshness → replay → entrega`

A verificação criptográfica continua antes do decode. A freshness temporal é aplicada depois do decode e antes do replay/entrega.

## 6. Política de erros

| Condição | Resultado |
|---|---|
| `itsStartTime` ausente ou inválido num serviço temporal ativo | Arranque ou geração falha fechada |
| Elapsed negativo ou soma overflow | Geração falha; timestamp não é publicado |
| DENM detection posterior a reference | Geração falha com `denm_detection_after_reference` |
| TimestampIts fora de `0..2^42-1` | Geração/decode falha |
| Timestamp RX ausente | Freshness falha; mensagem não avança |
| Mensagem mais antiga que a política | Drop `*_stale` antes de replay |
| Mensagem demasiado futura | Drop `*_future` antes de replay |
| Fronteira exata da política | Aceite |
| CAM atravessa wrap de 65536 | Idade calculada sem sinal ambíguo |

As razões são neutras, estáveis e observáveis no `PacketContext` e nos logs.

## 7. Estratégia de testes

### 7.1 Unitário

- Época ITS não múltipla de 65536 ms.
- Conversão de elapsed exacto e submilissegundo em ms, com divisão para baixo.
- Rejeição de elapsed negativo.
- Limite inferior e superior de TimestampIts.
- Overflow de `int64_t` e de TimestampIts.
- Freshness absoluta: dentro, antiga, futura e ausente.
- Freshness CAM: antes/depois do wrap e rejeição ambígua.
- Freshness UTC SPATEM: wrap de ano não bissexto, leap second no fim do ano e rejeição stale.
- Round-trip UTC→ITS→UTC no limite superior do ano 9999.

### 7.2 Contrato e UPER

- CAM com época deslocada: GDT decodificado exacto.
- DENM com deteção e referência diferentes: ambos os campos decodificados exactos.
- Mesmo instante de referência em CAM, DENM, SPATEM, CPM e VAM.
- Nenhum trailing byte ou alteração de perfil.

### 7.3 Integração

- `RxContextBuilder` produz `itsTimestampMs`.
- Pipelines rejeitam stale/future antes de replay.
- Fixtures Red/Green são actualizadas com contexto temporal explícito.
- Suite All, analyzer e build de produção passam sem novos skips.

## 8. Critérios de aceitação

1. Um timestamp de época não múltiplo de 65536 produz o GDT CAM esperado.
2. DENM detection/reference correspondem a `itsStartTime + trigger` e `itsStartTime + now`.
3. O UPER decodificado confirma os valores em todos os serviços temporais.
4. Overflow, época ausente e elapsed negativo falham sem fallback.
5. Freshness aceita as fronteiras e rejeita stale/future antes de replay.
6. O wrap CAM é determinístico e não aceita janelas ambíguas.
7. O wrap UTC SPATEM usa a duração real do ano e normaliza leap seconds.
8. DENM rejeita deteção posterior à referência.
9. A suite All fica verde, sem aumento do número de skips.
10. `docs/ARCHITECTURE.md` e `docs/development/CURRENT_STATE.md` descrevem o novo contrato temporal.

## 9. Riscos e mitigação

- **Mudança de comportamento em cenários sem `--itsStartTime`:** falha explícita no arranque; documentação e fixtures actualizadas.
- **Diferença entre ns-3, SUMO e ITS:** apenas ns-3 elapsed entra no conversor; SUMO continua como mobilidade lógica.
- **Wrap CAM:** janela modular limitada e testada.
- **Política de freshness incorrecta:** valores identificados como política de projeto e calibração futura separada.
- **Regressão de fixtures:** actualização no mesmo commit, com negativo preservado.

## 10. Rollout e rollback

- Implementação em pequenos commits TDD: conversor, época, TX, RX/freshness, documentação.
- Cada commit exige confirmação local do utilizador e suite verde.
- Rollback remove o commit da fatia e restaura o comportamento anterior; nenhum dado remoto é alterado.
- A branch `integration/v2x-f2a-its-clock` só é integrada em `main` após o gate F2A e revisão do diff.
