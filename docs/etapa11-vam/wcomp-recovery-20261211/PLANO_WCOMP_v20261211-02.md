---
title: "Etapa 11.6 — ASN.1 / UPER — Plano de recuperação e validação WCOMP"
status: "IN PROGRESS — WCOMP SEMANTICS RED"
type: "TECHNICAL RECOVERY AND VALIDATION PLAN"
date: 2026-12-11
project: "ns-3.47 + Vanetza + ETSI ITS VAM"
stage: "ETAPA 11.6 — ASN.1 / UPER VAM codec"
scope: "asn1c WITH COMPONENTS semantics, generated C constraints and VAM UPER validation"
baseline: "ETSI ITS VAM / CDD V2.4.1 — official ASN.1 inputs"
parent_plan: "ETAPA_11_VAM_PLANO(2).md"
related_state:
  - "WCOMP reconstruction experiment"
  - "ETSI V2.4.1 official generation evidence"
  - "Git custody and disk-space audit — pending"
---

# Etapa 11.6 — ASN.1 / UPER — Plano de recuperação e validação WCOMP

## 1. Objetivo

Este plano detalha a recuperação técnica da subfase **11.6 — ASN.1 / UPER VAM codec** da Etapa 11.

O objetivo imediato é garantir que o compilador ASN.1 interpreta, preserva, emite e executa corretamente as restrições `WITH COMPONENTS` presentes no módulo ETSI VAM e no CDD compatível da edição aprovada. O trabalho incide sobre a cadeia:

```text
ETSI VAM / CDD ASN.1
    -> parser ASN.1
    -> constraint fixer
    -> constraint AST
    -> C code emitter
    -> generated C descriptors / constraint callbacks
    -> compile and link
    -> runtime constraint validation
    -> UPER encode / decode
    -> semantic comparison
```

O problema não é apenas gerar ficheiros `.c` e `.h`. As restrições `WITH COMPONENTS` têm de conservar a semântica ASN.1, incluindo presença, ausência, opcionalidade, restrições de valor, aliases, estruturas aninhadas e operadores booleanos. Uma restrição que desaparece durante o fixing ou que é emitida com lógica incorreta pode permitir valores inválidos ou rejeitar valores válidos.

O resultado desta subfase deverá ser um codec gerado a partir dos inputs oficiais ETSI V2.4.1, com as constraints relevantes efetivamente aplicadas em runtime e com fixtures positivas e negativas reproduzíveis.

Este plano é subordinado ao documento `ETAPA_11_VAM_PLANO(2).md`. Não substitui os gates das fases 11.7 e seguintes.

## 2. Princípios de implementação e validação

Mantêm-se os princípios gerais da Etapa 11:

```text
código plausível != comportamento demonstrado
build limpo != constraints corretas
árvore ASN.1 preservada != C emitter correto
C gerado != runtime validado
UPER round-trip != VBS funcional
run local != interoperabilidade externa
```

Cada correção deverá seguir a sequência:

```text
requisito / semântica ASN.1
    -> evidência do AST e da implementação atual
    -> fixture RED mínima
    -> alteração mínima
    -> rebuild isolado
    -> teste GREEN
    -> teste negativo / fail-closed
    -> compilação C gerado
    -> runtime acceptance
    -> hashes e evidência guardados
    -> commit limitado
    -> push verificado
```

Não usar `FATAL()` como sinónimo de falha do compilador sem verificar o fluxo real de retorno. Qualquer caso WCOMP não suportado deverá resultar numa falha de geração propagada ao chamador, nunca numa constraint silenciosamente ignorada.

Não realizar operações de limpeza destrutiva antes de identificar os artefactos de fonte, backups, fixtures, logs e manifests que têm de ser preservados.

Não usar `git add .` ou `git add -A`. Cada commit deve incluir apenas ficheiros intencionais e revistos.

## 3. Baseline normativo e proveniência ASN.1

### 3.1 Edição selecionada

A geração oficial deste trabalho usa a combinação ETSI ITS VAM / CDD **V2.4.1** confirmada na auditoria técnica realizada em 2026-12-11.

A referência V2.3.1 que ainda consta em partes do plano global é histórica e deverá ser atualizada no registo de decisões normativas da Etapa 11. A baseline de geração deste subplano é V2.4.1; não misturar fontes ASN.1 de V2.3.1, V2.4.1 e CDD Vanetza release2.

### 3.2 Inputs oficiais congelados

Diretório de proveniência:

```text
/home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/
    recovery-20261210-01/
        provenance/
            etsi-asn1-inputs-20261211-01/
```

Inputs confirmados:

| Input | SHA-256 |
|---|---|
| `VAM-PDU-Descriptions.asn` | `a49ee1e97eb34eb1509219aad91e1f224db8b327b5ddbd4763aec8a193c7deff` |
| `ETSI-ITS-CDD.asn` | `4759290c600cd2cf273849654eb49bf278564db307e480455dc8b485d5a6803b` |

Os ficheiros locais usados para a geração foram comparados com os inputs oficiais e considerados byte-idênticos na auditoria registada. O CDD existente no release Vanetza não deve substituir o CDD ETSI selecionado sem nova comparação normativa e de hashes.

### 3.3 Geração oficial anterior à reconstrução WCOMP

Diretório:

```text
/home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/
    recovery-20261210-01/
        generation-official-v241-20261211-uper.txSzST/
```

Evidência anteriormente obtida:

```text
ASN.1 generation: PASS
generated C sources: 554
generated H headers: 437
manifest entries: 991
strict policy: 553 PASS
strict policy failures: 0
```

`converter-example.c` foi excluído da política estrita porque depende da opção `-DPDU`. A geração usa os skeletons da mesma árvore do compilador e suporta UPER. A opção `-gen-PER` não existe nesta versão do compilador e não deve ser usada.

Os ficheiros gerados e o respetivo manifest são evidência de geração, não prova de enforcement completo de todas as constraints WCOMP.

### 3.4 Inventário WCOMP

O inventário inicial encontrou **26 ocorrências `WITH COMPONENTS` em 14 owners ASN.1 distintos**:

```text
VAM-PDU-Descriptions.asn:
    ItsPduHeaderVam
    VruClusterInformationContainer

ETSI-ITS-CDD.asn:
    BasicLaneInformation
    EventZone
    InterferenceManagementZoneDefinition
    MapemElementReference
    MapPosition
    ObjectClass
    PathPredicted2
    PathPointPredicted
    RadialShape
    RadialShapeDetails
    RoadConfigurationSection
    VruClusterInformation
```

A contagem e os owners devem ser reconfirmados contra os inputs cujos hashes estão registados antes da aceitação final.

## 4. Localização do trabalho e limites de Git

### 4.1 Árvore experimental isolada

A reconstrução WCOMP está isolada em:

```text
/home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/
    recovery-20261210-01/
        experiments/
            wcomps-reconstruction-20261210/
```

Variáveis de referência:

```bash
EXP="/home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/recovery-20261210-01/experiments/wcomps-reconstruction-20261210"
SRC="$EXP/source"
BUILD="$EXP/build"
BIN="$BUILD/asn1c/asn1c"
```

O build é Autotools/Automake com VPATH para `source`; não é um build CMake/Ninja.

### 4.2 Limite de repositório

A árvore `EXP` foi identificada anteriormente como não sendo um Git worktree. Logo, as alterações dentro de `EXP/source` não podem ser preservadas por um commit feito diretamente nesse diretório.

Antes de qualquer commit/push, é obrigatório identificar:
1. o repositório Git proprietário do código original `asn1c`;
2. o repositório do projeto V2X onde deverá residir o plano e a evidência;
3. as branches, remotes, HEADs e alterações locais de cada worktree;
4. a forma de versionar o patch experimental sem misturar artefactos gerados ou trabalho de outros protocolos.

Não assumir que o repositório ns-3, o checkout Vanetza e o código `asn1c` são o mesmo repositório.

## 5. Problema técnico e semântica a preservar

### 5.1 Estrutura da constraint

A parser distingue:

```text
ACT_CT_WCOMP
ACT_CT_WCOMPS
ACT_CA_SET
ACT_CA_UNI
ACT_CA_INT
ACT_CA_EXC
ACT_CA_AEX
ACT_EL_EXT
ACT_EL_VALUE
```

`ACT_CT_WCOMP` representa `WITH COMPONENT`; `ACT_CT_WCOMPS` representa `WITH COMPONENTS`.

Para `WITH COMPONENTS`:

```text
FullSpecification:
    { TypeConstraints }

PartialSpecification:
    { ..., TypeConstraints }
```

A representação AST observada usa:
- `ACT_CT_WCOMPS` sem `ACT_EL_EXT` para FullSpecification;
- `ACT_CT_WCOMPS` com `ACT_EL_EXT` como primeiro elemento para PartialSpecification.

O marcador `ACT_EL_EXT` não é descartável neste contexto: informa o compilador de que a especificação é parcial.

### 5.2 Operadores booleanos

O emitter tem de preservar a estrutura lógica da AST:

| AST | Semântica |
|---|---|
| `ACT_CA_SET` | AND |
| `ACT_CA_INT` | AND |
| `ACT_CA_UNI` | OR |
| `ACT_CT_WCOMPS` | AND das restrições explícitas dos componentes |
| `ACT_CT_WCOMP` | constraint do componente |
| `ACT_CA_EXC` / `ACT_CA_AEX` | semântica de exclusão; implementar corretamente ou falhar a geração |

Não emitir cada alternativa de uma união como uma sequência de `if` independentes. Isso converte OR em AND.

Para `MapPosition`, a expressão conceptual esperada é:

```c
((st->laneId != 0) && (st->connectionId == 0))
||
((st->laneId == 0) && (st->connectionId != 0))
```

### 5.3 Flags de presença no AST

Definições confirmadas em `asn1p_expr.h`:

| Flag | Valor |
|---|---:|
| `EM_INDIRECT` | `0x01` |
| `EM_OMITABLE` | `0x02` |
| `EM_OPTIONAL` | `0x07` |
| `EM_DEFAULT` | `0x0F` |

As máscaras são cumulativas. Por isso, um teste booleano simples:

```c
flags & EM_OPTIONAL
```

não é suficiente para classificar `OPTIONAL`: um membro `DEFAULT` também contém os bits de `EM_OPTIONAL`.

A classificação tem de testar `DEFAULT` primeiro e comparar a máscara completa de `OPTIONAL`. O teste conceptual a implementar é:

```c
int is_default =
    (flags & EM_DEFAULT) == EM_DEFAULT;

int is_optional =
    !is_default &&
    ((flags & EM_OPTIONAL) == EM_OPTIONAL);
```

Este fragmento é a regra de classificação a validar, não uma autorização para substituir indiscriminadamente todas as utilizações de `EM_OPTIONAL` no compilador. `member_optional` também descreve características da representação C e terá de ser analisado separadamente.

### 5.4 Presença por tipo

As regras de presença devem ser tratadas explicitamente para `SEQUENCE`/`SET` e `CHOICE`, considerando `OPTIONAL` e `DEFAULT`. A interpretação Full/Partial também tem de ser preservada até ao emitter.

Não inferir a semântica de `DEFAULT` apenas a partir de `EM_OPTIONAL`. Confirmar as condições contra a edição ASN.1 aplicável e cobrir com fixtures isoladas.

## 6. Trabalho realizado e evidência confirmada

### 6.1 Geração ETSI V2.4.1

- Inputs VAM e CDD oficiais identificados e hashes registados.
- Geração oficial isolada executada.
- 554 fontes C e 437 headers gerados.
- Manifest com 991 entradas.
- Strict policy: 553 resultados PASS e zero falhas, com a exclusão documentada de `converter-example.c`.
- Não declarar ainda aceitação WCOMP de runtime com base nesta geração.

### 6.2 Inventário e diagnóstico WCOMP

- 26 ocorrências em 14 owners identificadas.
- Parser e fixer analisados.
- AST de `MapPosition` demonstrou que a união de alternativas era preservada no fixing.
- O emitter atual foi identificado como ponto onde a estrutura OR não era representada adequadamente.
- Teste RED inicial de `MapPosition` confirmou a falha: os casos nenhum presente e ambos presentes eram aceites, embora devessem ser rejeitados.

### 6.3 Patch F1 — preservação de PartialSpecification

Ficheiro:

```text
source/libasn1fix/asn1fix_constraint.c
```

SHA-256 atual após F1:

```text
2d462ff4b47cb38420ee9c4d007f3ca2fa07709c9abf2a2570469879cd185c4a
```

O patch trata `ACT_CT_WCOMPS` em `_remove_extensions()`:
- preserva `ACT_EL_EXT`;
- preserva os componentes explícitos que aparecem depois do marcador;
- processa recursivamente os componentes explicitamente listados;
- evita aplicar a remoção normal de extensões a esta estrutura.

Evidência de comportamento:
- rebuild Automake executado com sucesso;
- `asn1fix_constraint.c` recompilado;
- `libasn1fix` relinked;
- executável `asn1c` relinked;
- hash do executável mudou de `b99aaffc...` para `0d9a69dd...`;
- fixture Full/Partial fixada com sucesso;
- `FullRestricted` preserva `laneId PRESENT` sem `...`;
- `PartialRestricted` preserva `...` e `laneId PRESENT`.

Hashes observados:

```text
asn1c executable:
0d9a69ddc923c11d808542f8a03a4eedc3bf1a1661f265ef295feda3327376c6

Full/Partial fixture:
ed8cfb25a181d6b4401518260fe6e7513c75d301a7eeaaffe8301501ac981358

fixed-tree.txt:
1f2d08c94ee76b235250597be29b2f617771ff1390795edf9228f7aeb31bce5f
```

Estado: `FIXER_PARTIAL_PRESERVATION = PASS` para a fixture mínima. Não demonstra ainda a execução da constraint em runtime.

### 6.4 Patch A1 / A1b — emitter WCOMP

Ficheiro:

```text
source/libasn1compiler/asn1c_constraint.c
```

SHA-256 atual:

```text
517debc681f602904a984983d379c975f0b0ae4e765d7f2606ebc6f8c31ebb58
```

O trabalho existente inclui:
- helper de emissão de checks WCOMP;
- caminho de cleanup e rejeição de certas formas não suportadas;
- recursão sobre `ACT_CA_SET`;
- deteção de WCOMP e propagação de erro em alguns caminhos;
- tratamento inicial de presença em `SEQUENCE` e `CHOICE`.

Limitações conhecidas:
- a classificação de `OPTIONAL` usa `!(flags & EM_OPTIONAL)`, incorreta para máscaras cumulativas;
- a classificação de `PRESENT`/`ABSENT` também usa o teste incorreto;
- a lógica de união/interseção/exclusão não está completa;
- os callsites e a propagação de `-1` ainda necessitam de audit/validação completa;
- não existe ainda acceptance completa de runtime para o conjunto de fixtures.

Backup criado nesta sessão:

```text
$EXP/backups/presence-mask-a1b-20261211.ih5q8i/asn1c_constraint.c
```

A cópia tem o estado A1b anterior à próxima correção de presença. A árvore de backups contém ainda baselines A1 e outros snapshots; antes de limpeza, gerar um inventário com hashes e confirmar quais os snapshots indispensáveis.

### 6.5 Resultado RED mais recente — DEFAULT PRESENT

Probe:

```text
$EXP/probes/presence-mask-red-20261211.A8GKv1/
```

Inputs:

```text
valid/input.asn1
invalid-default/input.asn1
```

Hashes:

```text
valid/input.asn1:
f73506cfe9e3d19bd36b7d10051125570c0d3a3b7ef11dee1de3b43109e2449a

invalid-default/input.asn1:
11c24ffa7dea590d625ff06b641573dcc6c01f0a2127607592bf4dd30a6d3258
```

Resultado:

```text
VALID_OPTIONAL_EXIT=0
DEFAULT_PRESENT_EXIT=0
PRESENCE_DEFAULT_MISCLASSIFICATION_RED=CONFIRMED
```

O módulo válido com `OPTIONAL PRESENT`, `OPTIONAL ABSENT` e `OPTIONAL` foi gerado.

O módulo inválido contendo `DEFAULT PRESENT` também foi gerado:
- `InvalidDefaultPresent.c` criado;
- `InvalidDefaultPresent.h` criado;
- o próprio `asn1c` reportou `Compiled InvalidDefaultPresent.c/.h`, isto é, aceitou a especificação e emitiu os ficheiros C/H; isto **não** demonstra que esses ficheiros tenham sido compilados por GCC;
- nenhuma mensagem `FATAL:` ou `ERROR:` no output fornecido.

Este resultado confirma um defeito no tratamento de presença: o compilador permite uma forma inválida em vez de rejeitar a geração. A causa está alinhada com o uso incorreto da máscara cumulativa `EM_OPTIONAL`.

O output fornecido contém 8 124 linhas por causa da pesquisa de padrões nos ficheiros C/H gerados. Não contém medições de `df`, `du` ou espaço livre e não permite identificar os maiores consumidores do disco.

## 7. Estado técnico consolidado

| Área | Estado | Evidência / limite |
|---|---|---|
| ETSI VAM / CDD V2.4.1 inputs | PASS | Hashes e origem registados |
| Geração oficial ASN.1 | PASS | 554 C, 437 H, manifest 991 |
| Inventário de 26 WCOMP / 14 owners | PASS inicial | Requer reconfirmação antes do acceptance final |
| Parser WCOMP | PASS parcial | AST reconhece `ACT_CT_WCOMP(S)` |
| Fixer Full/Partial | PASS na fixture mínima | F1 rebuild e output fixado |
| Preservação de `ACT_EL_EXT` | PASS na fixture mínima | Partial mantém marcador e membros |
| Presence flags | RED confirmado | `DEFAULT PRESENT` incorretamente gerado |
| `MapPosition` union | RED confirmado anteriormente | Runtime baseline aceitou nenhum/ambos |
| Boolean emitter | INCOMPLETE | OR/AND ainda não plenamente implementado |
| Error propagation fail-closed | INCOMPLETE | Auditar todos os callsites e retornos |
| Generated C compile/runtime WCOMP | INCOMPLETE | Falta suite completa |
| VAM UPER round-trip | INCOMPLETE | Depende de constraints WCOMP corretas |
| BTP / GN / PKI / VAM TX-RX | BLOCKED BY 11.6 | Não iniciar antes do codec aceite |

## 8. Fase WCOMP-1 — fechar semântica de presença

### Objetivo

Corrigir a classificação `OPTIONAL` / `DEFAULT` e provar que o compilador rejeita constraints de presença que não são aplicáveis.

### Ações

1. Preservar a cópia A1b e os hashes atuais.
2. Rever todas as leituras de `marker.flags` no helper WCOMP.
3. Introduzir classificação explícita `is_default` e `is_optional`, sem alterar globalmente outras utilizações das máscaras.
4. Distinguir `DEFAULT`, `OPTIONAL` e membros obrigatórios.
5. Confirmar a aplicação a `SEQUENCE`/`SET` e `CHOICE`.
6. Preservar FullSpecification e PartialSpecification.
7. Definir comportamento explícito para formas inválidas/não suportadas: diagnóstico e retorno negativo de geração.
8. Rebuild do compilador isolado.

### Matriz RED/GREEN

| Fixture | Resultado esperado |
|---|---|
| `OPTIONAL PRESENT` em `SEQUENCE` | geração aceite e runtime verifica presença |
| `OPTIONAL ABSENT` em `SEQUENCE` | geração aceite e runtime verifica ausência |
| `OPTIONAL` em `SEQUENCE` | geração aceite, sem inventar requisito de presença |
| `DEFAULT PRESENT` em `SEQUENCE` | geração rejeitada |
| `DEFAULT ABSENT` em `SEQUENCE` | geração rejeitada se não for forma permitida pela regra aplicável |
| `PRESENT` num membro obrigatório | seguir regra ASN.1 confirmada; não assumir sem fixture |
| `ABSENT` num membro obrigatório | seguir regra ASN.1 confirmada; não assumir sem fixture |
| `PRESENT` em alternativa `CHOICE` | geração aceite e runtime valida alternativa selecionada |
| `ABSENT` em alternativa `CHOICE` | geração aceite e runtime valida alternativa não selecionada |
| `OPTIONAL` aplicado a `CHOICE` | geração rejeitada se a gramática/regra aplicável não o permitir |

### Critério de saída

A fixture válida continua a gerar; `DEFAULT PRESENT` é rejeitado no compile/generation stage; os checks positivos e negativos executam corretamente no runtime; nenhum membro obrigatório ou default é confundido com opcional.

## 9. Fase WCOMP-2 — FullSpecification / PartialSpecification

### Objetivo

Fazer o emitter respeitar a distinção que F1 já preserva no AST.

### Requisitos

- FullSpecification: a lista explícita tem semântica completa nos termos ASN.1 aplicáveis; componentes omitidos não podem ser tratados como se existisse `...`.
- PartialSpecification: o marcador `ACT_EL_EXT` significa que os componentes não listados não recebem restrições explícitas adicionais.
- A classificação deve ser obtida da AST, não inferida por nomes ou defaults de C.
- Preservar o marker durante fixing, alias resolution e geração.

### Testes

1. Full com um componente explicitamente presente.
2. Full omitindo um componente OPTIONAL.
3. Partial com um componente explicitamente presente.
4. Partial omitindo um componente OPTIONAL.
5. Full e Partial sobre aliases de SEQUENCE.
6. Regressão da fixture mínima `FullRestricted` / `PartialRestricted`.

### Critério de saída

A AST e o C gerado refletem a diferença Full/Partial; os casos válidos e inválidos executam com resultados esperados.

## 10. Fase WCOMP-3 — emitter booleano completo

### Objetivo

Representar a árvore de operadores WCOMP sem alterar a lógica booleana.

### Ações

1. Construir um helper que gere uma expressão booleana C a partir da AST.
2. Tratar `ACT_CA_SET` e `ACT_CA_INT` como AND.
3. Tratar `ACT_CA_UNI` como OR.
4. Tratar `ACT_CT_WCOMPS` como AND dos componentes explícitos, respeitando o marcador Partial.
5. Tratar `ACT_CT_WCOMP` de acordo com o tipo e a constraint do membro.
6. Tratar `ACT_CA_EXC` e `ACT_CA_AEX` com semântica correta ou falhar explicitamente.
7. Não emitir verificações imperativas independentes para cada ramo de uma união.
8. Usar agrupamento explícito de parênteses para preservar precedência.
9. Evitar alterações permanentes a `arg->expr`; restaurar estado em todos os caminhos.
10. Garantir cleanup consistente dos buffers e nomes temporários.

### Acceptance principal: MapPosition

Semântica:

```text
(laneId PRESENT AND connectionId ABSENT)
OR
(laneId ABSENT AND connectionId PRESENT)
```

Tabela runtime:

| laneId | connectionId | Esperado |
|---|---|---|
| absent | absent | REJECT |
| present | absent | ACCEPT |
| absent | present | ACCEPT |
| present | present | REJECT |

Critério adicional: a constraint combinada tem de preservar a união na AST e produzir C cuja expressão seja equivalente à tabela acima.

## 11. Fase WCOMP-4 — constraints de valor, aliases e aninhamento

### Objetivo

Garantir que WCOMP não funciona apenas para presença simples, mas também para as formas concretas presentes no VAM/CDD.

### Cobertura mínima

- constraints de valor inteiro simples;
- conjunto de valores (`1 | 2 | 4`);
- ranges e interseções;
- aliases de SEQUENCE;
- aliases de CHOICE;
- membros aninhados;
- união de constraints;
- interseção de constraints;
- composição de presença e valor no mesmo componente;
- ausência de alterações indevidas no layout C base;
- componentes com representação indireta/pointer;
- constraints em estruturas extensíveis.

### Critério de saída

Cada fixture tem testes positivos e negativos; o C gerado compila; o runtime aceita somente os valores autorizados; o layout de tipos base não é alterado por constraints de subtype.

## 12. Fase WCOMP-5 — fail-closed e propagação de erro

### Objetivo

Nenhum WCOMP desconhecido, malformado ou ainda não suportado pode desaparecer silenciosamente durante a geração.

### Contrato dos retornos

Preservar a semântica:

```text
 0 -> verificações concretas emitidas
 1 -> fallback / delegação estrutural necessária
-1 -> falha de geração
```

### Ações

- Auditar todos os callsites de `asn1c_emit_constraint_checking_code()`.
- Tratar `-1` separadamente de `1`.
- Propagar o erro até `asn1_compile()`/`asn1c_compile_expr()`.
- Confirmar que o caminho de falha gera erro observável e exit code não-zero.
- Não depender apenas de `FATAL()`, porque o logger não encerra o processo.
- Não deixar C incompleto ser aceite como output final.
- Restaurar `arg->expr`, indentação e estado do output antes de propagar o erro.
- Garantir cleanup de `field_name`, range objects e abufs.

### Critério de saída

Cada AST WCOMP não suportada resulta numa falha de geração observável; nenhuma forma é silenciosamente ignorada.

## 13. Fase WCOMP-6 — regressão dos 26 owners ETSI

### Objetivo

Executar o compilador corrigido sobre os inputs oficiais completos e demonstrar cobertura para todos os WCOMP relevantes.

### Ações

1. Recalcular inventário a partir dos inputs oficiais com hashes verificados.
2. Mapear cada ocorrência para AST owner, type kind, aliases e operadores.
3. Classificar cada occurrence como supported, intentionally rejected ou unresolved.
4. Gerar C para os 26 casos.
5. Compilar os ficheiros afetados.
6. Executar runtime fixtures para os owners com constraints verificáveis.
7. Confirmar que nenhum WCOMP relevante foi ignorado ou removido no fixing.
8. Registar explicitamente qualquer caso cuja semântica exija tratamento ainda não implementado.

### Critério de saída

Todos os 26 casos estão cobertos por evidência; não existe WCOMP silenciosamente ignorado; qualquer restrição não suportada provoca uma falha explícita, nunca uma aceitação falsa.

## 14. Fase WCOMP-7 — UPER fixtures e codec VAM

### Objetivo

Validar o codec ASN.1/UPER VAM usando a geração oficial V2.4.1 após a conclusão das constraints WCOMP.

### Testes mínimos

```text
VAM fixture válida
    -> UPER encode
    -> bytes
    -> UPER decode
    -> semantic comparison
```

Cobrir:
- fixture válida VAM da edição selecionada;
- `ItsPduHeaderVam` e `VruClusterInformationContainer`;
- campos obrigatórios e presença condicional;
- containers opcionais aplicáveis;
- valores limite;
- payload truncado;
- bytes inválidos;
- message ID / protocol version incompatíveis;
- enumerações fora do perfil suportado;
- campos obrigatórios ausentes;
- constraints WCOMP violadas;
- round-trip sem perda dos campos semânticos essenciais.

### Critério de saída

UPER encode/decode e semantic comparison passam para as fixtures válidas; decoder/constraint checker rejeita fixtures inválidas; os hashes da geração e os resultados ficam guardados.

## 15. Sequência operacional e gates

| Gate | Descrição | Estado atual |
|---|---|---|
| 11.6-A | Proveniência ETSI V2.4.1 / inputs | PASS |
| 11.6-B | Geração oficial baseline | PASS |
| 11.6-C | Inventário WCOMP 26 / 14 owners | PASS inicial |
| 11.6-D | Parser e AST WCOMP | PARTIAL |
| 11.6-E | Fixer Full/Partial F1 | PASS na fixture mínima |
| 11.6-F | Presence masks A1b | RED |
| 11.6-G | Boolean emitter AND/OR/EXC/AEX | BLOCKED |
| 11.6-H | Error propagation fail-closed | PARTIAL |
| 11.6-I | Runtime WCOMP cross-regression | BLOCKED |
| 11.6-J | VAM UPER round-trip / negative fixtures | BLOCKED |
| 11.6-K | Acceptance 11.6 | BLOCKED |

Não avançar para 11.7 BTP/GN nem 11.8 PKI enquanto os gates 11.6-F a 11.6-J não estiverem aceites.

## 16. Estratégia de Git, commit e push

### 16.1 Objetivo

Preservar o trabalho existente antes de qualquer limpeza de disco, sem misturar alterações de ns-3, Vanetza, asn1c ou outros protocolos.

### 16.2 Inventário obrigatório

Inspecionar separadamente, se existirem:

```text
/home/mmendes/final/ns-3.47
/home/mmendes/final/vanetza
/home/mmendes/final/v2x-pki-lab
$EXP
```

Para cada worktree, recolher:

```text
git rev-parse --show-toplevel
git status --short --branch
git log -1 --oneline
git remote -v
git diff --stat
git diff --cached --stat
git ls-files --others --exclude-standard
```

`$EXP` foi anteriormente identificado como diretório experimental sem `.git`. Confirmar novamente. Não executar `git init` nesse diretório sem decisão explícita.

### 16.3 Preservação do patch experimental

Antes de mover ou limpar ficheiros:

- criar um manifest SHA-256 dos fontes alterados e respetivos backups;
- criar patches textuais entre os baselines guardados e os fontes atuais;
- guardar fixtures ASN.1 e harnesses C que sejam fonte de teste;
- guardar logs de build e resultados RED/GREEN selecionados;
- excluir fontes gerados em massa, object files e ficheiros temporários, salvo se forem evidência indispensável;
- confirmar que os patches reproduzem exatamente os hashes atuais.

Se o código `asn1c` não pertencer a um worktree Git disponível, versionar no repositório de projeto apropriado um pacote documental de patches, fixtures, manifests e logs essenciais. A decisão de aplicar os patches diretamente ao repositório de origem exige identificar primeiro esse repositório e a sua baseline.

### 16.4 Regras de staging e commit

- Criar uma branch de trabalho adequada no repositório que efetivamente contém o código.
- Adicionar paths explícitos com `git add -- <paths>`.
- Rever `git diff --cached --check` e `git diff --cached`.
- Não incluir diretórios `build/`, `.libs/`, `*.o`, `*.lo`, executáveis, ficheiros gerados em massa ou outputs de `rg` por omissão.
- Não usar `git add .` ou `git add -A`.
- Fazer commits separados para documentação, patch de código e evidência, quando aplicável.
- Só fazer push depois de confirmar remote, branch upstream e conteúdo do commit.
- Guardar o commit ID e confirmar que o remote contém o commit enviado.

Mensagens indicativas, apenas após a validação correspondente:

```text
docs(vam): add ASN.1 WCOMP recovery plan
test(asn1c): reproduce DEFAULT presence misclassification
fix(asn1c): preserve partial WITH COMPONENTS constraints
fix(asn1c): emit boolean WITH COMPONENTS expressions
test(asn1c): validate WCOMP runtime semantics
```

Não usar mensagens que afirmem `fix` ou `pass` antes de o comportamento estar demonstrado.

## 17. Auditoria de espaço em disco e política de limpeza

### 17.1 Objetivo

Identificar os maiores consumidores de espaço e recuperar capacidade sem apagar fonte, baselines, backups ou evidência necessária à continuação da Etapa 11.6.

O output entregue em 2026-12-11 contém 8 124 linhas de diagnóstico gerado por `rg`; não inclui resultados `df`/`du`. Portanto, o espaço livre e os diretórios responsáveis continuam por medir.

### 17.2 Auditoria não destrutiva

Executar primeiro:

```bash
set -euo pipefail

echo "===== FILESYSTEM ====="
df -hT / /home
df -ih / /home

echo
echo "===== TOP-LEVEL FINAL ====="
du -xhd1 /home/mmendes/final 2>/dev/null | sort -h

echo
echo "===== V2X ARTIFACTS ====="
du -xhd2 /home/mmendes/final/v2x-artifacts 2>/dev/null | sort -h | tail -n 100

echo
echo "===== RECOVERY 20261210 ====="
RECOVERY="/home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/recovery-20261210-01"
du -xhd3 "$RECOVERY" 2>/dev/null | sort -h | tail -n 120

echo
echo "===== LARGE FILES IN RECOVERY (>500 MiB) ====="
find "$RECOVERY" -xdev -type f -size +500M \
    -printf '%s bytes\t%p\n' 2>/dev/null | sort -n

echo
echo "===== JOURNAL ====="
journalctl --disk-usage 2>/dev/null || true
```

Este inventário é read-only. Não apagar nada com base apenas no tamanho de um diretório.

### 17.3 Classificação antes de remover

**Preservar obrigatoriamente até commit/push confirmado:**

- inputs oficiais ASN.1 e respetivos hashes;
- patches e fontes atuais do compilador/fixer;
- baselines originais necessários para reconstruir diffs;
- backups A1/A1b/F1 e respetivos manifests;
- fixtures ASN.1 e harnesses C;
- resultados RED/GREEN selecionados;
- logs de build necessários para provar a recompilação;
- manifest de geração oficial e ficheiros de proveniência.

**Potencialmente regenerável, após confirmação de backup e commit:**

- object files (`*.o`, `*.lo`, `*.la`) e diretórios Automake `.libs/`;
- build tree isolada, mantendo os fontes e a configuração suficiente para a reconstruir;
- árvores de geração duplicadas, desde que uma cópia oficial completa e o seu manifest estejam preservados;
- código C/H gerado em probes temporárias, desde que fixtures e comandos de geração estejam preservados;
- outputs extensos de `rg`, dumps e logs duplicados que não sejam evidência única.

**Não remover sem decisão específica:**

- a única cópia de `source/`;
- a única cópia do baseline usado nos patches;
- a única geração oficial V2.4.1;
- os harnesses que demonstram RED;
- diretórios de trabalho que ainda não tenham sido versionados ou arquivados;
- qualquer diretório cujo conteúdo e função ainda não estejam identificados.

### 17.4 Critério de saída

O inventário mostra filesystem, inodes, top consumers e ficheiros grandes; cada candidato à limpeza tem uma classificação (preservar, regenerável, duplicado, desconhecido); commits/push ou pacote de preservação estão confirmados; a recuperação de espaço é medida com `df -hT` antes/depois.

Nenhum comando `rm`, `git clean`, `git gc --prune=now` ou remoção recursiva deverá ser executado antes desta classificação.

## 18. Riscos técnicos e mitigação

### 18.1 Máscaras cumulativas

**Risco:** `EM_DEFAULT` satisfaz um teste por não-zero de `EM_OPTIONAL`.

**Mitigação:** classificar `DEFAULT` primeiro e usar comparação da máscara completa, com fixtures RED/GREEN.

### 18.2 Full/Partial colapsados

**Risco:** o fixer remove `ACT_EL_EXT` e os componentes subsequentes.

**Mitigação:** F1 preserva marker e filhos em `ACT_CT_WCOMPS`; manter regressão Full/Partial.

### 18.3 União emitida como conjunção

**Risco:** ramos alternativos tornam-se todos obrigatórios.

**Mitigação:** construir expressão booleana da AST e testar `MapPosition`.

### 18.4 Constraints silenciosamente ignoradas

**Risco:** o compilador gera ficheiros sem as verificações exigidas.

**Mitigação:** propagar `-1`, auditar callsites e testar explicitamente os paths não suportados.

### 18.5 Representação C incorreta

**Risco:** optional pointer, default e membro obrigatório são confundidos.

**Mitigação:** separar semântica ASN.1 da representação C; testar `EM_INDIRECT`, `EM_OMITABLE`, `DEFAULT` e `OPTIONAL` separadamente.

### 18.6 Perda de evidência por falta de espaço

**Risco:** remover backups, fontes ou fixtures antes de preservar os patches.

**Mitigação:** inventário Git, manifest SHA-256 e cópia versionada antes de limpeza.

### 18.7 Mistura de versões ASN.1/CDD

**Risco:** gerar com CDD incompatível com a edição VAM declarada.

**Mitigação:** manter inputs V2.4.1 e hashes congelados; não misturar CDD Vanetza release2.

## 19. Fora do âmbito deste subplano

```text
VAM BTP port 2018 / GeoNetworking SHB runtime integration
VAM ITS security signing / verification
PKI credentials / VAM SSP provisioning
VAM TX/RX production path
VBS role and trigger implementation
SUMO pedestrian E2E
VRU cluster runtime
LDM / replay / freshness runtime integration
v2x_analyzer VAM metrics
CAM / DENM / SPATEM / CPM production regression
OTA interoperability / ETSI certification
```

Estes itens continuam no plano principal da Etapa 11. Não podem ser declarados concluídos através dos testes do compilador WCOMP.

## 20. Definição de DONE para a subfase WCOMP

A recuperação WCOMP fica `DONE` quando:

```text
official ETSI V2.4.1 ASN.1 inputs and CDD hashes confirmed
26 WITH COMPONENTS occurrences inventoried
FullSpecification / PartialSpecification preserved
OPTIONAL / DEFAULT / mandatory presence semantics validated
SEQUENCE / SET / CHOICE presence checks validated
value constraints validated
SET / UNION / INTERSECTION / EXCEPT semantics preserved
aliases and nested component constraints validated
unsupported WCOMP forms fail generation explicitly
all error paths propagate -1
generated C compiles
runtime positive and negative fixtures PASS
all affected official VAM / CDD owners accounted for
no WCOMP constraint silently dropped
patches / fixtures / manifests / logs preserved in Git
commit IDs and push verified
```

`DONE` para esta subfase não significa, por si só, que VAM esteja integrado no BTP, assinado, transmitido ou recebido pelo runtime ns-3.

## 21. Próximo passo operacional

A prioridade imediata foi alterada por causa do aviso de falta de espaço em disco:

1. Preservar e versionar o trabalho atual, sem executar limpeza destrutiva.
2. Identificar o worktree Git correto para o código experimental e para a documentação.
3. Criar commits limitados e confirmar o push.
4. Executar a auditoria read-only de espaço em disco.
5. Classificar os candidatos a limpeza e recuperar espaço de forma medida.
6. Só depois retomar a correção `EM_OPTIONAL`/`EM_DEFAULT`, começando pelo RED já confirmado e convertendo-o em GREEN.

O último estado funcional do compilador continua **RED** para `DEFAULT PRESENT`. Não avançar para o emitter booleano completo antes de corrigir e validar a classificação de presença.

## 22. Registo de evidência e referências

Artefactos e paths de referência:

```text
EXP:
  /home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/
  recovery-20261210-01/experiments/wcomps-reconstruction-20261210

F1 source:
  source/libasn1fix/asn1fix_constraint.c

A1/A1b source:
  source/libasn1compiler/asn1c_constraint.c

F1 Full/Partial probe:
  probes/wcomps-full-partial-preservation-20261211.unD3BT/

Presence mask RED:
  probes/presence-mask-red-20261211.A8GKv1/

A1b backup:
  backups/presence-mask-a1b-20261211.ih5q8i/

Official generation:
  /home/mmendes/final/v2x-artifacts/etapa11-vam-etsi-241/
  recovery-20261210-01/generation-official-v241-20261211-uper.txSzST/
```

Hashes conhecidos a reconfirmar antes do commit:

```text
asn1fix_constraint.c:
2d462ff4b47cb38420ee9c4d007f3ca2fa07709c9abf2a2570469879cd185c4a

asn1c_constraint.c:
517debc681f602904a984983d379c975f0b0ae4e765d7f2606ebc6f8c31ebb58

asn1c executable:
0d9a69ddc923c11d808542f8a03a4eedc3bf1a1661f265ef295feda3327376c6

Presence valid fixture:
f73506cfe9e3d19bd36b7d10051125570c0d3a3b7ef11dee1de3b43109e2449a

Presence invalid DEFAULT fixture:
11c24ffa7dea590d625ff06b641573dcc6c01f0a2127607592bf4dd30a6d3258
```

Cada novo resultado deverá ser acrescentado com comando, exit code, hash do input, hash do executável/fonte relevante e conclusão limitada ao comportamento efetivamente demonstrado.


## 23. Atualização de estado — auditoria Git e disco (2026-12-11 13:52 UTC)

### 23.1 Git

O inventário local confirmou:

```text
Repository:
  /home/mmendes/final/ns-3.47

Current branch:
  feat/etapa11-closeout-20261209

HEAD:
  f594b7b feat(vam): wire cluster lifecycle into the SUMO scenario runtime

Working tree:
  CLEAN

origin/main...HEAD:
  0 2

origin/feat/v2x-native-geonet-vam...HEAD:
  0 5

Remote branch chore/vam-wcomp-recovery-20261211:
  NOT FOUND
```

A branch atual contém dois commits que ainda não estão em `origin/main`:
- `0757c3d feat(vam): close ETAPA 11 async TX, cluster VAM and analyzer metrics`
- `f594b7b feat(vam): wire cluster lifecycle into the SUMO scenario runtime`

A branch `origin/feat/v2x-native-geonet-vam` é ancestral do HEAD local, com cinco commits posteriores no HEAD. A referência remota `origin/audit/vam-etsi-241` não existe no conjunto de refs locais.

O repositório `ns-3.47` está limpo. O repositório `v2x-pki-lab` tem alterações locais independentes (quatro ficheiros modificados e dois untracked) e fica fora dos commits desta recuperação. O diretório `vanetza` e a árvore experimental WCOMP não foram reconhecidos como Git worktrees.

**Decisão operacional:** criar uma branch de recuperação a partir do HEAD atual, mantendo os dois commits VAM ancestrais, e nela acrescentar apenas o plano e o pacote de preservação WCOMP. Não fazer force push, rebase ou commit das alterações `v2x-pki-lab`.

Antes de publicar, inspecionar os dois commits locais e executar `git push --dry-run`. O push efetivo só deverá ocorrer após staging e revisão do pacote de preservação.

### 23.2 Espaço em disco

Medições confirmadas:

```text
Filesystem /dev/sda2:
  type: ext4
  size: 116G
  used: 109G
  available: 976M
  use: 100%

Inodes:
  25% used
```

Maiores consumidores observados:

| Local | Tamanho |
|---|---:|
| `/home/mmendes/.cache` | 16G |
| `/home/mmendes/final` | 6.0G |
| `/home/mmendes/final/ns-3.47` | 3.8G |
| `/var` | 7.7G |
| `/var/lib` | 6.5G |
| `/var/log` | 828M |
| `/home/mmendes/.qoder` | 816M |
| `/home/mmendes/.config` | 822M |
| `/home/mmendes/.codex` | 726M |

A experiência WCOMP mede aproximadamente:

```text
source/  24M
build/  176M
probes/ 162M
backups/ 44K
```

A árvore WCOMP, com cerca de 362 MB, não explica por si só o uso de 109 GB na partição raiz. O cache de utilizador, `/var/lib`, `/var/log` e diretórios de sistema ainda requerem decomposição. O output recebido não contém o resultado final da auditoria `docker/podman`, nem a discriminação completa de `/var/lib`, nem a decomposição dos 16 GB em `.cache`.

**Não existe ainda um candidato aprovado para remoção.** Em particular:
- não apagar `/home/mmendes/.cache` integralmente;
- não apagar `/var/lib` ou `/var/log` por diretório;
- não apagar `EXP/build`, `EXP/probes` ou backups antes de preservar os fontes, fixtures e evidência relevante;
- não correr `git clean`, `rm -rf`, `docker system prune` ou `git gc --prune=now`.

### 23.3 Próximas ações

1. Rever o conteúdo dos dois commits locais relativamente a `origin/main`.
2. Inventariar baselines, snapshots e diffs do compilador WCOMP, com SHA-256.
3. Preparar um pacote pequeno, sem object files, executáveis ou C/H gerado em massa.
4. Adicionar o plano e o pacote à branch de recuperação com paths explícitos.
5. Rever staged diff, fazer commit e push sem force.
6. Confirmar o commit remoto.
7. Completar auditoria read-only de `/`, `.cache`, `/var/lib`, `/var/log` e eventuais ficheiros apagados mas ainda abertos.
8. Só então decidir e executar limpeza seletiva, medindo `df -hT /` antes/depois.

Até o pacote de recuperação estar preservado e o push verificado, a limpeza continua bloqueada.


## 24. Atualização de estado — push VAM, repositório fonte ASN.1 e Docker (2026-12-11)

### 24.1 Branch V2X publicada

A branch de preservação foi criada e publicada com sucesso:

```text
repository: /home/mmendes/final/ns-3.47
branch: chore/vam-wcomp-recovery-20261211
HEAD: f594b7b65f5adef3332a51392e88589ec53caa77
upstream: origin/chore/vam-wcomp-recovery-20261211
push: PASS
working tree: clean, immediately after push
```

O push contém os dois commits VAM que estavam apenas locais relativamente a `origin/main`:
- `0757c3d feat(vam): close ETAPA 11 async TX, cluster VAM and analyzer metrics`
- `f594b7b feat(vam): wire cluster lifecycle into the SUMO scenario runtime`

O push ainda não contém o plano WCOMP, patches de `asn1c`, fixtures nem evidência da experiência.

### 24.2 Repositório Git real do código asn1c

Foi descoberto que `EXP/source` é um Git worktree independente:

```text
root:
  $EXP/source

branch:
  vlm_master

HEAD:
  3ed510a (grafted)

remote:
  origin https://github.com/mouse07410/asn1c.git

status:
  6 tracked modified files
  5 untracked historical snapshots
```

Modificações tracked:

```text
libasn1compiler/asn1c_C.c
libasn1compiler/asn1c_constraint.c
libasn1compiler/asn1c_naming.c
libasn1compiler/asn1c_naming.h
libasn1compiler/asn1c_out.h
libasn1fix/asn1fix_constraint.c
```

Estatística local:

```text
6 tracked files changed
1129 insertions(+)
263 deletions(-)
```

Snapshots untracked:

```text
libasn1compiler/asn1c_constraint.c.pre-wcomps-choice-20261211-01
libasn1compiler/asn1c_constraint.c.pre-wcomps-emitter-20261207-01
libasn1compiler/asn1c_constraint.c.pre-wcomps-namespace-fix-20261207-01
libasn1compiler/asn1c_constraint.c.pre-wcomps-public-lookup-20261207-01
libasn1compiler/asn1c_constraint.c.pre-wcomps-range-20261211-01
```

O HEAD aparece como `(grafted)`, indicando que o checkout não contém a história completa do repositório. O remote `mouse07410/asn1c` é distinto do remote `manuelmendes1/V2X_Project`; não publicar alterações nesse remote sem confirmar que é o destino pretendido e que o utilizador tem autorização. A estratégia de preservação é criar patch/diff, guardar as fontes correntes, snapshots e baselines no pacote de recuperação dentro da branch V2X já publicada, e opcionalmente criar commit local na branch auxiliar de `asn1c`, sem push automático ao remote externo.

### 24.3 Estado Docker

O Docker usa:

```text
DockerRootDir=/var/lib/docker
```

Consumo reportado:

```text
/var/lib/docker       47G
  overlay2            24G
  volumes             24G
  buildkit             20M
```

`docker system df -v` reportou:

```text
Build cache usage: 23.22GB
```

Existem imagens tagged que devem ser preservadas nesta fase:

```text
vanetza-asn1c:latest
  ID 5a71f073dbe0
  size 692MB

vanetza-asn1c:eefc4cf-fixer5966fef-probe
  ID c6ae961e8a49
  size 369MB

v2x-ns3-runner:2.338.2
  ID f9f0135b204a
  size 3.67GB
  associated with the currently running runner container
```

O container ativo `v2x-ns3-runner-20261211T134343Z-2161` e os seus dois volumes associados devem ser preservados.

Há muitos volumes nomeados `v2x-runner-app-*` e `v2x-ns3-workspace-*` com `LINKS=0`, e o consumo total de volumes é cerca de 24GB. Embora não estejam ligados a containers ativos, podem conter outputs e workspaces persistentes de execuções anteriores. Inspecionar o conteúdo e os timestamps antes de remover.

A saída apresenta múltiplas imagens `dangling` antigas de `v2x-ns3-runner` e várias imagens históricas `vanetza-asn1c-*`. Não remover automaticamente nesta fase.

### 24.4 Primeira limpeza potencial: build cache Docker antigo

O maior alvo regenerável identificado é o build cache Docker (23.22GB). A documentação oficial de Docker define `docker builder prune` como remoção de build cache e suporta o filtro temporal `until`; não é necessário invocar `docker system prune`, que abrange mais classes de recursos. Ver:
- https://docs.docker.com/reference/cli/docker/builder/prune/
- https://docs.docker.com/engine/manage-resources/pruning/

Primeiro passo de limpeza, depois de o pacote de preservação WCOMP ter sido committed e pushed:

```bash
docker builder prune --filter "until=168h"
```

Este comando remove apenas cache de build elegível com idade superior a sete dias, sem pedir `-a` e sem usar `docker system prune`. O espaço efetivamente recuperado deve ser lido no output do comando e confirmado com `df -hT /`. O cache removido pode ter de ser reconstruído, aumentando o tempo de builds futuros. Não assumir que os 23.22GB totais serão integralmente libertados.

Não executar ainda:
```text
docker system prune
docker system prune -a
docker volume prune -a
docker builder prune -a
docker image prune -a
```

### 24.5 Prioridade subsequente dos volumes

Antes de qualquer remoção, listar para cada volume:
- nome e Mountpoint;
- LINKS e containers associados;
- tamanho real em disco;
- primeiro nível de ficheiros/pastas;
- timestamps e provável função.

Volumes com `LINKS=0` são candidatos a investigação, não equivalem a lixo. Em particular, preservar qualquer volume com logs, manifestos, outputs de simulação, source snapshots ou workspaces que não estejam versionados noutro local.

### 24.6 Próxima sequência operacional

1. Criar uma branch local de recuperação no repositório `EXP/source`, preservando os seis ficheiros modificados e os cinco snapshots históricos, sem push ao remote externo.
2. Criar patch binário/textual contra `HEAD=3ed510a`, guardar metadados do shallow/grafted checkout e hashes SHA-256.
3. Preparar pacote pequeno em `ns-3.47/docs/etapa11-vam/wcomp-recovery-20261211/`, incluindo fontes correntes, baselines, fixtures ASN.1, harnesses e logs essenciais — sem build tree ou C/H gerado em massa.
4. Adicionar o plano atualizado, rever staged diff e fazer commit na branch V2X `chore/vam-wcomp-recovery-20261211`.
5. Push e confirmar remote.
6. Só depois executar `docker builder prune --filter "until=168h"` e medir espaço libertado.
7. Inspecionar volumes Docker desligados antes de qualquer remoção.
8. Retomar a correção WCOMP `OPTIONAL` / `DEFAULT` quando existir espaço suficiente e fontes/evidência estiverem preservados.

### 24.7 Gate de segurança da limpeza

A limpeza de volumes, imagens e caches de ferramentas permanece bloqueada até:
- pacote WCOMP estar versionado;
- commit e push confirmados;
- imagens `vanetza-asn1c:latest`, `vanetza-asn1c:eefc4cf-fixer5966fef-probe` e `v2x-ns3-runner:2.338.2` estarem identificadas/preservadas;
- volumes desligados estarem inventariados;
- `df -hT /` confirmar espaço antes/depois de cada operação.
