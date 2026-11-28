# F2A — Relógio ITS comum e freshness Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Corrigir o domínio temporal ITS em CAM/DENM, unificar a conversão temporal dos serviços e rejeitar mensagens stale/future antes de replay.

**Architecture:** Um conversor puro resolve época ITS + elapsed ns-3 com overflow e range verificados. A época é parseada uma vez no `SimulationContext`; TX guarda o instante ITS no `PacketContext`; RX resolve o instante de recepção e aplica políticas de freshness absolutas, modulares CAM e UTC SPATEM.

**Tech Stack:** C++23, GCC 11, ns-3.47, Vanetza Clock/ASN.1, CMake/Ninja, Python unittest, harness C++ existentes.

**Spec:** `docs/superpowers/specs/2026-11-28-v2x-f2a-its-clock-design.md`

## Global Constraints

- Base: `116c2c8aedb9c5e3210ff61f47976785d1205ef9`; branch: `integration/v2x-f2a-its-clock`; spec commit: `23bf57e`.
- Execução inline e sequencial; cada commit local exige confirmação explícita; nenhum push.
- TimestampIts válido: `0..4398046511103` ms (`2^42-1`).
- Elapsed ns-3 negativo é rejeitado; conversão para ms usa divisão inteira para baixo.
- Não existe fallback para tempo relativo quando um serviço temporal está ativo.
- Freshness inicial: CAM 1000/1000 ms, DENM 5000/1000 ms, SPATEM 1000/1000 ms, CPM 1000/1000 ms (idade/skew futuro).
- CAM exige `maximumAgeMs + maximumFutureSkewMs < 32768`.
- Testes não executam `cmake` nem `ninja -j`; o target de produção é preparado fora da suite e validado com `ninja -n`.
- Nenhum skip novo é permitido; os sete skips PKI existentes permanecem inalterados nesta fatia.

## File Structure

| File | Responsibility |
|---|---|
| `scratch/vanetza_integration/context/its_time/its_time_converter.h` | Tipos e API pura de conversão/freshness |
| `scratch/vanetza_integration/context/its_time/its_time_converter.cc` | Overflow, range, módulos e validação temporal |
| `scratch/vanetza_integration/context/its_time/its_freshness_policy.h` | Políticas iniciais por serviço |
| `scratch/vanetza_integration/context/simulation_context/simulation_context.{h,cc}` | Época ITS parseada e configuração transaccional |
| `scratch/v2x/v2x_sumo.cc` | Arranque fail-closed da época |
| `scratch/vanetza_integration/cam/builder/cam_builder.cc` | GDT CAM absoluto |
| `scratch/vanetza_integration/denm/builder/denm_builder.cc` | Detection/reference DENM absolutos |
| `scratch/vanetza_integration/cpm/perception/cpm_temporal_transform.cc` | Delega no conversor comum |
| `scratch/vanetza_integration/vam/poti/vam_poti_temporal_transform.cc` | Delega no conversor comum |
| `scratch/vanetza_integration/wrappers/vanetza/position/ns3_position_provider.cc` | Timestamp de posição absoluto verificado |
| `scratch/vanetza_integration/spatem/emitter/spatem_rsu_position_provider.cc` | Timestamp RSU SPATEM absoluto |
| `scratch/vanetza_integration/cpm/emitter/cpm_rsu_position_provider.cc` | Timestamp RSU CPM absoluto |
| `scratch/vanetza_integration/context/packet/packet_context.{h,cc}` | Instante ITS TX/RX e reset |
| `scratch/vanetza_integration/rx/rx_context_builder/rx_context_builder.cc` | Resolução do instante ITS de recepção |
| `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc` | Aborto RX quando o instante ITS não resolve |
| `scratch/vanetza_integration/rx/rx_decode/rx_decode.cc` | Freshness CAM antes de replay |
| `scratch/vanetza_integration/denm/rx/denm_rx_pipeline.cc` | Freshness DENM antes de replay |
| `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc` | Freshness UTC SPATEM antes de replay |
| `scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc` | Freshness CPM antes de replay |
| `scratch/CMakeLists.txt` | Registo do novo conversor |
| `docs/ARCHITECTURE.md` | Contrato temporal canónico |
| `docs/development/CURRENT_STATE.md` | Estado demonstrado e limitações |

---

### Task 1: Conversor ITS e políticas de freshness

**Files:**
- Create: `scratch/vanetza_integration/context/its_time/its_time_converter.h`
- Create: `scratch/vanetza_integration/context/its_time/its_time_converter.cc`
- Create: `scratch/vanetza_integration/context/its_time/its_freshness_policy.h`
- Create: `scratch/test/Red/Context/test_its_time_converter.cc`
- Create: `scratch/test/Red/Context/test_its_time_converter.py`
- Modify: `scratch/CMakeLists.txt:132`

**Interfaces:**
- Consumes: `vanetza::Clock`, `ItsStartTimeParser`, `ItsUtcTimeReference`.
- Produces: `ItsTimestamp`, `ItsFreshnessPolicy`, `ItsTimeConverter`, `kCamFreshnessPolicy`, `kDenmFreshnessPolicy`, `kSpatemFreshnessPolicy`, `kCpmFreshnessPolicy`.

- [ ] **Step 1: Write the failing converter test**

Create `test_its_time_converter.cc` with these checks:

```cpp
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/its_time/its_freshness_policy.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace
{
bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
    return condition;
}

vanetza::Clock::time_point EpochMs(std::int64_t milliseconds)
{
    return vanetza::Clock::time_point{
        std::chrono::milliseconds(milliseconds)};
}
}

int main()
{
    bool ok = true;
    ItsTimestamp timestamp{};
    std::string error;

    ok &= Check(ItsTimeConverter::Resolve(EpochMs(12345), 6789, timestamp, error) &&
                timestamp.microsecondsIts == 12351789 &&
                timestamp.millisecondsIts == 12351 &&
                timestamp.generationDeltaTime == 12351,
                "offset_epoch_and_floor_milliseconds");

    ok &= Check(ItsTimeConverter::Resolve(EpochMs(65535), 2000, timestamp, error) &&
                timestamp.millisecondsIts == 65537 &&
                timestamp.generationDeltaTime == 1,
                "gdt_wrap");

    ok &= Check(!ItsTimeConverter::Resolve(EpochMs(0), -1, timestamp, error),
                "negative_elapsed_rejected");

    constexpr std::int64_t maxTimestampMs = 4398046511103LL;
    ok &= Check(ItsTimeConverter::Resolve(EpochMs(maxTimestampMs), 0, timestamp, error),
                "max_timestamp_accepted");
    ok &= Check(!ItsTimeConverter::Resolve(EpochMs(maxTimestampMs), 1000, timestamp, error),
                "timestamp_range_overflow_rejected");
    ok &= Check(!ItsTimeConverter::Resolve(
                    vanetza::Clock::time_point{std::chrono::microseconds(
                        std::numeric_limits<std::int64_t>::max())},
                    std::numeric_limits<std::int64_t>::max(), timestamp, error),
                "int64_overflow_rejected");

    ok &= Check(ItsTimeConverter::ValidateAbsoluteFreshness(
                    1000, 2000, kCamFreshnessPolicy, error),
                "absolute_fresh_boundary_accept");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    -1, 2000, kCamFreshnessPolicy, error),
                "absolute_missing_rejected");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    999, 2000, kCamFreshnessPolicy, error),
                "absolute_stale_rejected");
    ok &= Check(!ItsTimeConverter::ValidateAbsoluteFreshness(
                    3001, 2000, kCamFreshnessPolicy, error),
                "absolute_future_rejected");

    ok &= Check(ItsTimeConverter::ValidateCamFreshness(
                    65535, 2, kCamFreshnessPolicy, error),
                "cam_wrap_accept");
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    64537, 2, kCamFreshnessPolicy, error),
                "cam_stale_rejected");
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    1002, 65535, kCamFreshnessPolicy, error),
                "cam_future_rejected");

    ItsUtcTimeReference utc{};
    const vanetza::Clock::time_point utcEpoch =
        vanetza::Clock::at("2007-01-01 00:00:00");
    ok &= ItsStartTimeParser::ConvertToUtc(utcEpoch, utc, error);
    ok &= Check(ItsTimeConverter::ValidateUtcFreshness(
                    utc, utcEpoch.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_freshness_accept");
    auto staleUtc = utc;
    staleUtc.dSecond = staleUtc.dSecond > 1001
        ? staleUtc.dSecond - 1001 : 0;
    if (staleUtc.dSecond == 0 && utc.dSecond <= 1001)
    {
        staleUtc.minuteOfYear = (staleUtc.minuteOfYear + 527039) % 527040;
        staleUtc.dSecond = 60000 - (1001 - utc.dSecond);
    }
    ok &= Check(!ItsTimeConverter::ValidateUtcFreshness(
                    staleUtc, utcEpoch.time_since_epoch().count() / 1000,
                    kSpatemFreshnessPolicy, error),
                "utc_freshness_stale_rejected");

    ItsFreshnessPolicy ambiguous{40000, 40000};
    ok &= Check(!ItsTimeConverter::ValidateCamFreshness(
                    1, 2, ambiguous, error),
                "cam_ambiguous_window_rejected");

    std::cout << (ok ? "ITS_TIME_CONVERTER=PASS\n" : "ITS_TIME_CONVERTER=FAIL\n");
    return ok ? 0 : 1;
}
```

Create `test_its_time_converter.py` using the existing cache-driven helper:

```python
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "support"))
from cpp_harness import build_cpp_test


class TestItsTimeConverter(unittest.TestCase):
    def test_converter_contract(self):
        root = Path(__file__).resolve().parents[4]
        integration = root / "scratch/vanetza_integration"
        with tempfile.TemporaryDirectory(prefix="its-time-converter-") as directory:
            binary = Path(directory) / "test_its_time_converter"
            build_cpp_test(
                root / "scratch/test/Red/Context/test_its_time_converter.cc",
                [
                    integration / "context/its_time/its_time_converter.cc",
                    integration / "context/its_time/its_start_time_parser.cc",
                ],
                ["-lvanetza_common"],
                binary,
                root,
            )
            result = subprocess.run(
                [str(binary)], cwd=root, text=True, capture_output=True, timeout=20
            )
            output = result.stdout + result.stderr
            self.assertEqual(result.returncode, 0, output)
            self.assertIn("ITS_TIME_CONVERTER=PASS", output)
```

- [ ] **Step 2: Run the test and verify RED**

```bash
cd /home/mmendes/final/ns-3.47
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter.py
```

Expected: compile failure because `its_time_converter.h` does not exist.

- [ ] **Step 3: Implement the converter and policies**

Create `its_freshness_policy.h`:

```cpp
#pragma once

#include "vanetza_integration/context/its_time/its_time_converter.h"

inline constexpr ItsFreshnessPolicy kCamFreshnessPolicy{1000, 1000};
inline constexpr ItsFreshnessPolicy kDenmFreshnessPolicy{5000, 1000};
inline constexpr ItsFreshnessPolicy kSpatemFreshnessPolicy{1000, 1000};
inline constexpr ItsFreshnessPolicy kCpmFreshnessPolicy{1000, 1000};
```

Create `its_time_converter.h`:

```cpp
#pragma once

#include <cstdint>
#include <string>

#include "vanetza/common/clock.hpp"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"

struct ItsTimestamp
{
    std::int64_t microsecondsIts = -1;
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

    static bool ValidateUtcFreshness(
        const ItsUtcTimeReference& message,
        std::int64_t receptionTimestampItsMs,
        const ItsFreshnessPolicy& policy,
        std::string& error);
};
```

Create `its_time_converter.cc`:

```cpp
#include "vanetza_integration/context/its_time/its_time_converter.h"

#include <algorithm>
#include <chrono>
#include <limits>

namespace
{
constexpr std::int64_t kMicrosecondsPerMillisecond = 1000;
constexpr std::int64_t kMaxTimestampItsMs = 4398046511103LL;
constexpr std::int64_t kGenerationDeltaModulus = 65536;
constexpr std::int64_t kCamAmbiguityLimit = 32768;
constexpr std::int64_t kMinutesPerYear = 527040;

bool Reject(std::string& error, const char* reason)
{
    error = reason;
    return false;
}

bool ValidTimestamp(std::int64_t value)
{
    return value >= 0 && value <= kMaxTimestampItsMs;
}

std::int64_t WrapDifference(std::int64_t value, std::int64_t modulus)
{
    value %= modulus;
    if (value < 0)
    {
        value += modulus;
    }
    return value;
}
}

bool ItsFreshnessPolicy::Valid() const noexcept
{
    return maximumAgeMs > 0;
}

bool ItsTimeConverter::Resolve(
    const vanetza::Clock::time_point& epoch,
    std::int64_t elapsedUs,
    ItsTimestamp& output,
    std::string& error)
{
    output = {};
    const auto epochUs = epoch.time_since_epoch().count();

    if (epochUs < 0)
    {
        return Reject(error, "ITS epoch precedes the ITS epoch");
    }
    if (elapsedUs < 0)
    {
        return Reject(error, "Elapsed simulation time must be non-negative");
    }
    if (elapsedUs > std::numeric_limits<std::int64_t>::max() - epochUs)
    {
        return Reject(error, "Absolute ITS time overflows int64 microseconds");
    }

    const auto absoluteUs = epochUs + elapsedUs;
    const auto absoluteMs = absoluteUs / kMicrosecondsPerMillisecond;
    if (!ValidTimestamp(absoluteMs))
    {
        return Reject(error, "Absolute ITS time is outside the TimestampIts range");
    }

    output.microsecondsIts = absoluteUs;
    output.millisecondsIts = absoluteMs;
    output.generationDeltaTime =
        static_cast<std::uint16_t>(absoluteMs % kGenerationDeltaModulus);
    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateAbsoluteFreshness(
    std::int64_t messageTimestampItsMs,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(messageTimestampItsMs) ||
        !ValidTimestamp(receptionTimestampItsMs))
    {
        return Reject(error, "Invalid absolute freshness input or policy");
    }

    const auto ageMs = receptionTimestampItsMs - messageTimestampItsMs;
    if (ageMs > static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "Message is stale");
    }
    if (ageMs < -static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "Message is in the future");
    }

    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateCamFreshness(
    std::uint16_t generationDeltaTime,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(receptionTimestampItsMs) ||
        static_cast<std::int64_t>(policy.maximumAgeMs) +
                static_cast<std::int64_t>(policy.maximumFutureSkewMs) >=
            kCamAmbiguityLimit)
    {
        return Reject(error, "Invalid or ambiguous CAM freshness policy");
    }

    const auto receptionDelta =
        static_cast<std::int64_t>(receptionTimestampItsMs % kGenerationDeltaModulus);
    const auto wrapped = WrapDifference(
        static_cast<std::int64_t>(generationDeltaTime) - receptionDelta +
            kCamAmbiguityLimit,
        kGenerationDeltaModulus);
    const auto difference = wrapped - kCamAmbiguityLimit;

    if (difference < -static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "CAM message is stale");
    }
    if (difference > static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "CAM message is in the future");
    }

    error.clear();
    return true;
}

bool ItsTimeConverter::ValidateUtcFreshness(
    const ItsUtcTimeReference& message,
    std::int64_t receptionTimestampItsMs,
    const ItsFreshnessPolicy& policy,
    std::string& error)
{
    if (!policy.Valid() || !ValidTimestamp(receptionTimestampItsMs))
    {
        return Reject(error, "Invalid UTC freshness input or policy");
    }

    ItsUtcTimeReference reception{};
    if (!ItsStartTimeParser::ConvertToUtc(
            vanetza::Clock::time_point{
                std::chrono::milliseconds(receptionTimestampItsMs)},
            reception,
            error))
    {
        return false;
    }

    if (message.minuteOfYear >= kMinutesPerYear || message.dSecond > 60999)
    {
        return Reject(error, "SPATEM UTC reference is outside its valid range");
    }

    const auto minuteDifference = WrapDifference(
        static_cast<std::int64_t>(message.minuteOfYear) -
            static_cast<std::int64_t>(reception.minuteOfYear) +
            kMinutesPerYear / 2,
        kMinutesPerYear) - kMinutesPerYear / 2;

    const auto differenceMs =
        minuteDifference * 60000LL +
        static_cast<std::int64_t>(message.dSecond) -
        static_cast<std::int64_t>(reception.dSecond);

    if (differenceMs < -static_cast<std::int64_t>(policy.maximumAgeMs))
    {
        return Reject(error, "SPATEM message is stale");
    }
    if (differenceMs > static_cast<std::int64_t>(policy.maximumFutureSkewMs))
    {
        return Reject(error, "SPATEM message is in the future");
    }

    error.clear();
    return true;
}
```

Add the converter source once to `vanetza_cam_encoder_obj`, immediately after `its_start_time_parser.cc`.

- [ ] **Step 4: Run the converter test and verify GREEN**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter.py
```

Expected: `ITS_TIME_CONVERTER=PASS`, zero failures/errors.

- [ ] **Step 5: Build the production target**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
LC_ALL=C ninja -C cmake-cache -n ns3.47-v2x_sumo-default
```

Expected: build exit 0 and `ninja: no work to do.`

- [ ] **Step 6: Commit after explicit confirmation**

```bash
git add scratch/vanetza_integration/context/its_time/its_time_converter.h \
        scratch/vanetza_integration/context/its_time/its_time_converter.cc \
        scratch/vanetza_integration/context/its_time/its_freshness_policy.h \
        scratch/test/Red/Context/test_its_time_converter.cc \
        scratch/test/Red/Context/test_its_time_converter.py \
        scratch/CMakeLists.txt
git commit -m "feat(v2x): add checked ITS time conversion"
```

---

### Task 2: Época ITS parseada e arranque fail-closed

**Files:**
- Modify: `scratch/vanetza_integration/context/simulation_context/simulation_context.h:1-27`
- Modify: `scratch/vanetza_integration/context/simulation_context/simulation_context.cc:1-20`
- Modify: `scratch/v2x/v2x_sumo.cc:464-471`
- Create: `scratch/test/Red/Context/test_simulation_context_its_time.cc`
- Create: `scratch/test/Red/Context/test_simulation_context_its_time.py`

**Interfaces:**
- Consumes: `ItsStartTimeParser`.
- Produces: `SimulationContext::itsEpoch`, `SimulationContext::ConfigureItsTime`, `SimulationContext::ClearItsTime`.

- [ ] **Step 1: Write the failing epoch test**

```cpp
#include "vanetza_integration/context/simulation_context/simulation_context.h"

#include <iostream>
#include <string>

int main()
{
    std::string error;
    bool ok = true;

    ok &= SimulationContext::ConfigureItsTime("2026-10-22T10:00:00", error);
    ok &= SimulationContext::itsEpoch.has_value();
    ok &= SimulationContext::itsEpoch->time_since_epoch().count() == 719748005000000LL;

    const auto previous = *SimulationContext::itsEpoch;
    ok &= !SimulationContext::ConfigureItsTime("invalid", error);
    ok &= *SimulationContext::itsEpoch == previous;

    SimulationContext::ClearItsTime();
    ok &= !SimulationContext::itsEpoch.has_value();
    ok &= SimulationContext::itsStartTime.empty();

    std::cout << (ok ? "SIMULATION_CONTEXT_ITS_TIME=PASS\n"
                      : "SIMULATION_CONTEXT_ITS_TIME=FAIL\n");
    return ok ? 0 : 1;
}
```

The Python harness compiles this test with `simulation_context.cc`, `its_start_time_parser.cc` and `-lvanetza_common` using `build_cpp_test`, then requires `SIMULATION_CONTEXT_ITS_TIME=PASS`.

- [ ] **Step 2: Run the test and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_simulation_context_its_time.py
```

Expected: compile failure because `ConfigureItsTime`, `ClearItsTime` and `itsEpoch` do not exist.

- [ ] **Step 3: Implement transactional epoch configuration**

Add to `simulation_context.h`:

```cpp
#include <optional>
#include "vanetza/common/clock.hpp"

namespace SimulationContext
{
extern std::optional<vanetza::Clock::time_point> itsEpoch;

bool ConfigureItsTime(const std::string& utc, std::string& error);
void ClearItsTime() noexcept;
}
```

Add to `simulation_context.cc`:

```cpp
#include "vanetza_integration/context/its_time/its_start_time_parser.h"

std::optional<vanetza::Clock::time_point> itsEpoch;

bool ConfigureItsTime(const std::string& utc, std::string& error)
{
    if (utc.empty())
    {
        itsStartTime.clear();
        itsEpoch.reset();
        error.clear();
        return true;
    }

    vanetza::Clock::time_point parsed{};
    if (!ItsStartTimeParser::ParseUtc(utc, parsed, error))
    {
        return false;
    }

    itsStartTime = utc;
    itsEpoch = parsed;
    error.clear();
    return true;
}

void ClearItsTime() noexcept
{
    itsStartTime.clear();
    itsEpoch.reset();
}
```

- [ ] **Step 4: Wire the command-line preflight**

Replace the direct assignment at `v2x_sumo.cc:464` with:

```cpp
std::string itsTimeError;
if (!SimulationContext::ConfigureItsTime(itsStartTime, itsTimeError))
{
    std::cerr << "[ITS_TIME] invalid --itsStartTime: " << itsTimeError << '\n';
    return 2;
}

const bool temporalServiceEnabled =
    enableCam || enableDenm || enableSpatem || enableCpm ||
    enableVamGeneration || enableVamEvaluationScenario;
if (temporalServiceEnabled && !SimulationContext::itsEpoch.has_value())
{
    std::cerr << "[ITS_TIME] --itsStartTime is required for temporal services\n";
    return 2;
}
```

Keep the remaining `SimulationContext` assignments unchanged.

- [ ] **Step 5: Run epoch and parser tests**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_simulation_context_its_time.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_start_time_parser.py
```

Expected: both PASS.

- [ ] **Step 6: Build, run wiring contracts and commit after confirmation**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/VAM/test_vam_generation_scheduler_controller_wiring.py
```

```bash
git add scratch/vanetza_integration/context/simulation_context/simulation_context.h \
        scratch/vanetza_integration/context/simulation_context/simulation_context.cc \
        scratch/v2x/v2x_sumo.cc \
        scratch/test/Red/Context/test_simulation_context_its_time.cc \
        scratch/test/Red/Context/test_simulation_context_its_time.py
git commit -m "feat(v2x): configure one checked ITS epoch"
```

---

### Task 3: CAM GDT absoluto

**Files:**
- Modify: `scratch/vanetza_integration/cam/builder/cam_builder.cc:114-123`
- Create: `scratch/test/Red/CAM/test_cam_builder_its_time.cc`
- Create: `scratch/test/Red/CAM/test_cam_builder_its_time.py`

**Interfaces:**
- Consumes: `SimulationContext::itsEpoch`, `ItsTimeConverter`, `PacketContext::itsTimestampMs`.
- Produces: CAM `generationDeltaTime` absoluto e timestamp ITS TX.

- [ ] **Step 1: Write the failing CAM builder test**

The C++ harness sets a geodetic vehicle position, configures an epoch whose millisecond value is not a multiple of 65536, schedules the build at 1234 ms and checks the decoded input:

```cpp
#include "vanetza_integration/cam/builder/cam_builder.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/wrappers/vanetza/cam/vanetza_cam_codec.h"

#include <ns3/simulator.h>

#include <iostream>
#include <string>

int main()
{
    std::string error;
    if (!SimulationContext::ConfigureItsTime("2026-10-22T10:00:00", error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    ns3::VehicleState vehicle;
    vehicle.identity.vehId = "veh0";
    vehicle.identity.nodeId = 1;
    vehicle.identity.stationId = 9001;
    vehicle.mobility.geodeticPosition = ns3::VehicleGeodeticPosition{-9.1393, 38.7223};
    vehicle.mobility.speed = 10.0;
    vehicle.mobility.heading = 90.0;

    ns3::CamGenerationContext generated;
    ns3::Simulator::Schedule(ns3::MilliSeconds(1234), [&]()
    {
        generated = ns3::CamBuilder::Build(vehicle).value();
    });
    ns3::Simulator::Run();

    const auto expectedMs =
        SimulationContext::itsEpoch->time_since_epoch().count() / 1000 + 1234;
    const auto encoded = VanetzaCamCodec::Encode(generated.camInput);
    VanetzaCamDecodeResult decoded{};
    if (encoded.success)
    {
        decoded = VanetzaCamCodec::Decode(encoded.bytes, 0);
    }
    const bool ok = generated.packetContext &&
        generated.packetContext->itsTimestampMs == expectedMs &&
        generated.camInput.generationDeltaTime == expectedMs % 65536 &&
        encoded.success && decoded.success &&
        decoded.message.generationDeltaTime == expectedMs % 65536;

    std::cout << (ok ? "CAM_BUILDER_ITS_TIME=PASS\n"
                      : "CAM_BUILDER_ITS_TIME=FAIL\n");
    return ok ? 0 : 1;
}
```

The Python harness uses the production compile/link recipe extraction already implemented in `scratch/test/Red/VAM/test_vam_proximity_snapshot_builder.py:20-105`: replace only `main_source`, `main_object`, test source and temporary output names. Require `CAM_BUILDER_ITS_TIME=PASS`.

- [ ] **Step 2: Run the test and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_builder_its_time.py
```

Expected: compile failure because `PacketContext::itsTimestampMs` does not exist yet, or assertion failure showing GDT 1234 instead of epoch-derived GDT.

- [ ] **Step 3: Implement CAM time resolution**

Add `itsTimestampMs` to `PacketContext` in this task so later DENM/RX tasks share the field:

```cpp
std::int64_t itsTimestampMs = -1;
```

Reset `itsTimestampMs` to `-1` in `PacketContext::Reset()`; preserve it in `ClearExecutionState()` because it is immutable packet metadata, like `timestamp`.

Replace the relative GDT block in `CamBuilder` with:

```cpp
ItsTimestamp itsTimestamp{};
std::string itsTimeError;
if (!SimulationContext::itsEpoch.has_value() ||
    !ItsTimeConverter::Resolve(
        *SimulationContext::itsEpoch,
        static_cast<std::int64_t>(now.GetMicroSeconds()),
        itsTimestamp,
        itsTimeError))
{
    pkt.MarkFailure();
    pkt.reason = "cam_its_time_unavailable";
    return std::nullopt;
}

pkt.itsTimestampMs = itsTimestamp.millisecondsIts;
ctx.camInput.generationDeltaTime = itsTimestamp.generationDeltaTime;
```

Include `its_time_converter.h`.

- [ ] **Step 4: Run CAM builder and existing CAM codec tests**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_builder_its_time.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_wgs84_contract.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Green/CAM/test_cam_codec_coordinate_bounds.py
```

Expected: all PASS.

- [ ] **Step 5: Build and commit after confirmation**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
git add scratch/vanetza_integration/cam/builder/cam_builder.cc \
        scratch/vanetza_integration/context/packet/packet_context.h \
        scratch/vanetza_integration/context/packet/packet_context.cc \
        scratch/test/Red/CAM/test_cam_builder_its_time.cc \
        scratch/test/Red/CAM/test_cam_builder_its_time.py
git commit -m "fix(cam): derive generation delta time from ITS epoch"
```

---

### Task 4: DENM detection e reference absolutos

**Files:**
- Modify: `scratch/vanetza_integration/denm/builder/denm_builder.cc:78-97`
- Create: `scratch/test/Red/DENM/test_denm_builder_its_time.cc`
- Create: `scratch/test/Red/DENM/test_denm_builder_its_time.py`
- Modify: `scratch/test/Red/Context/test_vehicle_credential_discovery.cc:663-674,997-1008`

**Interfaces:**
- Consumes: `SimulationContext::itsEpoch`, `ItsTimeConverter`, `PacketContext::itsTimestampMs`.
- Produces: DENM detection/reference correctos e distintos.

- [ ] **Step 1: Write the failing DENM builder test**

The harness creates a valid `DenmLifecycleResult`, a trigger at 500 ms and schedules generation at 2000 ms:

```cpp
auto lifecycleResult = ns3::DenmLifecycleResult{};
lifecycleResult.action = DenmManagementAction::NEW;
lifecycleResult.actionId.originatingStationId = 9001;
lifecycleResult.actionId.sequenceNumber = 1;

ns3::DenmTriggerRequest trigger{};
trigger.vehicleId = "veh0";
trigger.eventId = "time-test";
trigger.geodeticPosition = Wgs84Position{38.7223, -9.1393};
trigger.causeCode = 2;
trigger.relevanceDistanceMeters = 100.0;
trigger.validityDurationMs = 5000;
trigger.triggerTimestampUs = 500000;

ns3::Simulator::Schedule(ns3::MilliSeconds(2000), [&]()
{
    generated = ns3::DenmBuilder::Build(vehicle, trigger, lifecycleResult);
});
ns3::Simulator::Run();

const auto epochMs =
    SimulationContext::itsEpoch->time_since_epoch().count() / 1000;
const bool ok = generated.packetContext &&
    generated.packetContext->itsTimestampMs == epochMs + 2000 &&
    generated.denmInput.detectionTimeItsMs == epochMs + 500 &&
    generated.denmInput.referenceTimeItsMs == epochMs + 2000;
```

Require marker `DENM_BUILDER_ITS_TIME=PASS` using the same production recipe harness pattern as Task 3.

- [ ] **Step 2: Run the test and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_builder_its_time.py
```

Expected: detection/reference are equal and relative, or `itsTimestampMs` is absent.

- [ ] **Step 3: Implement DENM time resolution**

Replace the relative timestamp block with:

```cpp
ItsTimestamp detection{};
ItsTimestamp reference{};
std::string itsTimeError;
if (!SimulationContext::itsEpoch.has_value() ||
    !ItsTimeConverter::Resolve(
        *SimulationContext::itsEpoch,
        static_cast<std::int64_t>(request.triggerTimestampUs),
        detection,
        itsTimeError) ||
    !ItsTimeConverter::Resolve(
        *SimulationContext::itsEpoch,
        static_cast<std::int64_t>(now.GetMicroSeconds()),
        reference,
        itsTimeError))
{
    pkt.MarkFailure();
    pkt.reason = "denm_its_time_unavailable";
    context.denmInput.actionId.sequenceNumber = 0;
    return context;
}

pkt.itsTimestampMs = reference.millisecondsIts;
context.denmInput.detectionTimeItsMs =
    static_cast<std::uint64_t>(detection.millisecondsIts);
context.denmInput.referenceTimeItsMs =
    static_cast<std::uint64_t>(reference.millisecondsIts);
```

Remove the old `triggerMs == 0` relative-time rejection.

- [ ] **Step 4: Update the existing real-PKI DENM expectations**

In both real-PKI cases, stop deriving `triggerTimestampUs` from the absolute epoch. Keep the parsed `itsStartTime` as the epoch, set:

```cpp
const auto nowUs = ns3::Simulator::Now().GetMicroSeconds();
trigger.triggerTimestampUs = nowUs;
```

Change `itsTimeReady` to depend on successful parsing, not on `triggerTimestampUs > 0`. Immediately before `DenmBuilder::Build`, capture `nowUs` again if the runtime may have advanced. Replace the single `expectedItsMs` with:

```cpp
const auto epochMs = itsStartTime.time_since_epoch().count() / 1000;
const auto expectedDetectionMs = epochMs + trigger.triggerTimestampUs / 1000;
const auto expectedReferenceMs = epochMs + nowUs / 1000;
```

Assert detection and reference separately. The focused Task 4 harness covers distinct detection/reference instants; preserve all existing signature, AID and lifecycle checks.

- [ ] **Step 5: Run DENM tests and commit after confirmation**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_builder_its_time.py
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
git add scratch/vanetza_integration/denm/builder/denm_builder.cc \
        scratch/test/Red/DENM/test_denm_builder_its_time.cc \
        scratch/test/Red/DENM/test_denm_builder_its_time.py \
        scratch/test/Red/Context/test_vehicle_credential_discovery.cc
git commit -m "fix(denm): use absolute ITS detection and reference times"
```

---

### Task 5: Unificar SPATEM, CPM, VAM e position providers

**Files:**
- Modify: `scratch/vanetza_integration/cpm/perception/cpm_temporal_transform.cc:27-75`
- Modify: `scratch/vanetza_integration/vam/poti/vam_poti_temporal_transform.cc:8-96`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/position/ns3_position_provider.cc:23-33`
- Modify: `scratch/vanetza_integration/spatem/emitter/spatem_rsu_position_provider.cc:21-31`
- Modify: `scratch/vanetza_integration/cpm/emitter/cpm_rsu_position_provider.cc:21-31`
- Modify: `scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_timing_mapper.cc:29-98`
- Create: `scratch/test/Red/Context/test_its_time_converter_wiring.py`
- Create: `scratch/test/Red/Context/test_its_time_cross_service.cc`
- Create: `scratch/test/Red/Context/test_its_time_cross_service.py`
- Modify: `scratch/test/Green/CPM/test_cpm_synthetic_perception_source.py`
- Modify: `scratch/test/Green/CPM/test_cpm_temporal_epoch_reference.py`
- Modify: `scratch/test/Green/CPM/test_cpm_temporal_transform.py`
- Modify: `scratch/test/Green/CPM/test_cpm_track_history.py`
- Modify: `scratch/test/Red/CPM/test_cpm_vehicle_perception_source.py`
- Modify: `scratch/test/Red/SPATEM/test_sumo_spatem_intersection_builder_boundary.py`
- Modify: `scratch/test/Red/VAM/test_vam_poti_contract.py`

**Interfaces:**
- Consumes: `ItsTimeConverter`, `SimulationContext::itsEpoch`.
- Produces: timestamps micro/milli absolutos comuns; APIs existentes de CPM/VAM/SPATEM preservadas.

- [ ] **Step 1: Write the failing wiring test**

The Python test reads the listed sources and asserts:

```python
self.assertIn("ItsTimeConverter::Resolve", cpm_source)
self.assertIn("ItsTimeConverter::Resolve", vam_source)
self.assertIn("ItsTimeConverter::Resolve", ns3_position_source)
self.assertIn("ItsTimeConverter::Resolve", spatem_position_source)
self.assertIn("ItsTimeConverter::Resolve", cpm_position_source)
self.assertNotIn("m_itsStartTime + elapsed", ns3_position_source)
self.assertNotIn("std::chrono::microseconds(nowUs)", spatem_position_source)
self.assertNotIn("std::chrono::microseconds(nowUs)", cpm_position_source)
```

- [ ] **Step 2: Run the test and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter_wiring.py
```

Expected: assertions fail because direct arithmetic/relative timestamps remain.

- [ ] **Step 3: Delegate existing transforms to the converter**

For CPM, preserve `BuildReferenceTime` and replace its body with:

```cpp
const auto epoch = vanetza::Clock::time_point{
    std::chrono::microseconds(itsStartClockUs)};
ItsTimestamp resolved{};
if (!ItsTimeConverter::Resolve(epoch, elapsedSimulationUs, resolved, error))
{
    return false;
}
outputReferenceTimeItsMs = resolved.millisecondsIts;
return true;
```

For VAM, use `resolved.microsecondsIts` for position/generation timestamps and `resolved.generationDeltaTime` for GDT; preserve the existing strict position-age rule.

For `Ns3PositionProvider`, resolve from `m_itsStartTime` and `Simulator::Now()` and set `m_fix.timestamp` from `resolved.microsecondsIts`; throw `std::runtime_error` on failure.

For SPATEM/CPM RSU position providers, require `SimulationContext::itsEpoch`, resolve the current elapsed and throw on failure. Do not change their constructors.

For `SumoTrafficLightTimingMapper::BuildReference`, keep the public string signature but parse once into a local epoch and call `ItsTimeConverter::Resolve`; pass `resolved.millisecondsIts` to `ItsStartTimeParser::ConvertToUtc`.

Update every direct harness that compiles `cpm_temporal_transform.cc`, `vam_poti_temporal_transform.cc` or `sumo_traffic_light_timing_mapper.cc` to compile `its_time_converter.cc` and `its_start_time_parser.cc` and link `libvanetza_common`. Prefer `build_cpp_test` so include/library paths come from CMakeCache.

- [ ] **Step 4: Add the cross-service reference test and run temporal/service tests**

Create `test_its_time_cross_service.cc` with one epoch/elapsed pair and compare every temporal projection:

```cpp
#include "vanetza_integration/context/its_time/its_time_converter.h"
#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/cpm/perception/cpm_temporal_transform.h"
#include "vanetza_integration/vam/poti/vam_poti_temporal_transform.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_timing_mapper.h"

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

int main()
{
    const std::string utc = "2026-10-22T10:00:00";
constexpr std::int64_t elapsedUs = 1234567;
vanetza::Clock::time_point epoch{};
std::string error;
if (!ItsStartTimeParser::ParseUtc(utc, epoch, error)) return 1;

ItsTimestamp common{};
if (!ItsTimeConverter::Resolve(epoch, elapsedUs, common, error)) return 1;

std::int64_t cpmMs = -1;
if (!CpmTemporalTransform::BuildReferenceTime(
        epoch.time_since_epoch().count(), elapsedUs, cpmMs, error)) return 1;

std::uint16_t vamGdt = 0;
if (!VamPotiTemporalTransform::ComputeGenerationDeltaTime(
        common.microsecondsIts, vamGdt, error)) return 1;

SumoSpatemTimeReference spatem{};
if (!SumoTrafficLightTimingMapper::BuildReference(
        utc, elapsedUs, spatem, error)) return 1;

ItsUtcTimeReference expectedUtc{};
if (!ItsStartTimeParser::ConvertToUtc(
        vanetza::Clock::time_point{
            std::chrono::microseconds(common.microsecondsIts)},
        expectedUtc, error)) return 1;

const bool ok = cpmMs == common.millisecondsIts &&
    vamGdt == common.generationDeltaTime &&
    spatem.minuteOfYear == expectedUtc.minuteOfYear &&
    spatem.dSecond == expectedUtc.dSecond &&
    spatem.absoluteItsTimestampUs == common.microsecondsIts;
std::cout << (ok ? "ITS_TIME_CROSS_SERVICE=PASS\n"
                  : "ITS_TIME_CROSS_SERVICE=FAIL\n");
return ok ? 0 : 1;
}
```

The Python wrapper builds this harness with the production compile/link recipe and requires `ITS_TIME_CROSS_SERVICE=PASS`. Run:

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter_wiring.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_cross_service.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Green/CPM/test_cpm_synthetic_perception_source.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/VAM/test_vam_poti_contract.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_semantic_timing.py
```

Expected: all PASS with unchanged UPER profiles.

- [ ] **Step 5: Build and commit after confirmation**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
git add scratch/vanetza_integration/cpm/perception/cpm_temporal_transform.cc \
        scratch/vanetza_integration/vam/poti/vam_poti_temporal_transform.cc \
        scratch/vanetza_integration/wrappers/vanetza/position/ns3_position_provider.cc \
        scratch/vanetza_integration/spatem/emitter/spatem_rsu_position_provider.cc \
        scratch/vanetza_integration/cpm/emitter/cpm_rsu_position_provider.cc \
        scratch/vanetza_integration/sumo_adapter/sumo_traffic_light_timing_mapper.cc \
        scratch/test/Red/Context/test_its_time_converter_wiring.py \
        scratch/test/Red/Context/test_its_time_cross_service.cc \
        scratch/test/Red/Context/test_its_time_cross_service.py \
        scratch/test/Green/CPM/test_cpm_synthetic_perception_source.py \
        scratch/test/Green/CPM/test_cpm_temporal_epoch_reference.py \
        scratch/test/Green/CPM/test_cpm_temporal_transform.py \
        scratch/test/Green/CPM/test_cpm_track_history.py \
        scratch/test/Red/CPM/test_cpm_vehicle_perception_source.py \
        scratch/test/Red/SPATEM/test_sumo_spatem_intersection_builder_boundary.py \
        scratch/test/Red/VAM/test_vam_poti_contract.py \
        docs/superpowers/plans/2026-11-28-v2x-f2a-its-clock.md
git commit -m "refactor(v2x): share checked ITS time across services"
```

---

### Task 6: Freshness RX antes de replay

**Files:**
- Modify: `scratch/vanetza_integration/context/packet/packet_context.{h,cc}`
- Modify: `scratch/vanetza_integration/rx/rx_context_builder/rx_context_builder.cc:10-44`
- Modify: `scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc:1015-1019`
- Modify: `scratch/vanetza_integration/rx/rx_decode/rx_decode.cc:17-45`
- Modify: `scratch/vanetza_integration/denm/rx/denm_rx_pipeline.cc:154-175`
- Modify: `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc:180-245`
- Modify: `scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc` after decode
- Modify: `scratch/test/Red/CAM/test_cam_rx_identity_binding.cc`
- Modify: `scratch/test/Red/CAM/test_cam_rx_identity_binding.py`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_semantic_timing.cc`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_semantic_timing.py`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.cc`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.py`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_wrong_btp_dispatch.py`
- Modify: `scratch/test/Green/SPATEM/test_spatem_rx_multi_intersection.cc`
- Modify: `scratch/test/Green/SPATEM/test_spatem_rx_multi_intersection.py`
- Modify: `scratch/test/Red/CPM/test_cpm_rx_pipeline.cc`
- Modify: `scratch/test/Red/CPM/test_cpm_rx_pipeline.py`
- Modify: `scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc`
- Modify: `scratch/test/Red/VAM/test_vam_scenario_subject_runtime_udp.cc`
- Modify: `scratch/test/Red/VAM/test_vam_vru_endpoint_lifecycle.cc`
- Create: `scratch/test/Red/DENM/test_denm_rx_freshness.cc`
- Create: `scratch/test/Red/DENM/test_denm_rx_freshness.py`

**Interfaces:**
- Consumes: `ItsTimeConverter`, freshness policies, `PacketContext::itsTimestampMs`.
- Produces: drops `cam_stale`, `cam_future`, `denm_stale`, `denm_future`, `spatem_stale`, `spatem_future`, `cpm_stale`, `cpm_future`.

- [ ] **Step 1: Write failing freshness tests**

Extend CAM identity fixture with two cases:

```cpp
context.itsTimestampMs = 2000;
context.senderStationId = 1001;
// Encode CAM with GDT 999 -> stale for kCamFreshnessPolicy.
// Encode CAM with GDT 3001 -> future for kCamFreshnessPolicy.
```

Extend SPATEM semantic fixture with a context whose `itsTimestampMs` corresponds to minute 100/dSecond 1000, then payloads at minute 99/dSecond 58999 (1001 ms stale) and minute 100/dSecond 2001 (1001 ms future).

Extend CPM `MakeVerifiedContext()` with `itsTimestampMs = 123456`, then add payload cases at reference 122455 (stale) and 124457 (future).

Create a focused DENM harness that decodes valid DENMs and processes them with: reference 1000/reception 2000 (accept), reference 1000/reception 6001 (5001 ms stale), and reference 2001/reception 999 (1002 ms future). Require marker `DENM_RX_FRESHNESS=PASS`.

- [ ] **Step 2: Run freshness tests and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_semantic_timing.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_rx_pipeline.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_rx_freshness.py
```

Expected: stale/future cases are accepted because no freshness gate exists.

- [ ] **Step 3: Resolve RX ITS time and abort early**

In `RxContextBuilder::Build`:

```cpp
ItsTimestamp itsTimestamp{};
std::string itsTimeError;
if (!SimulationContext::itsEpoch.has_value() ||
    !ItsTimeConverter::Resolve(
        *SimulationContext::itsEpoch,
        static_cast<std::int64_t>(now.GetMicroSeconds()),
        itsTimestamp,
        itsTimeError))
{
    ctx.itsTimestampMs = -1;
    ctx.MarkFailure();
    ctx.reason = "rx_its_time_unavailable";
    return ctx;
}
ctx.itsTimestampMs = itsTimestamp.millisecondsIts;
```

In `VanetzaRuntime::ReceivePacket`, immediately after `RxContextBuilder::Build`:

```cpp
if (ctx.itsTimestampMs < 0)
{
    V2XWriteLog(ctx, V2XLogLevel::ERROR, "RX", "ITS_TIME_UNAVAILABLE", ctx.reason);
    return;
}
```

- [ ] **Step 4: Add service freshness gates**

CAM, after station binding in `RxDecode::Process`:

```cpp
std::string freshnessError;
if (!ItsTimeConverter::ValidateCamFreshness(
        message.generationDeltaTime, ctx.itsTimestampMs,
        kCamFreshnessPolicy, freshnessError))
{
    ctx.MarkDrop();
    ctx.reason = freshnessError.find("stale") != std::string::npos
        ? "cam_stale"
        : freshnessError.find("future") != std::string::npos
            ? "cam_future" : "cam_freshness_invalid";
    return false;
}
```

DENM, after decode:

```cpp
if (message.referenceTimeItsMs > 4398046511103ULL)
{
    ctx.MarkDrop();
    ctx.reason = "denm_reference_time_out_of_range";
    return;
}
if (!ItsTimeConverter::ValidateAbsoluteFreshness(
        static_cast<std::int64_t>(message.referenceTimeItsMs),
        ctx.itsTimestampMs, kDenmFreshnessPolicy, freshnessError))
{
    ctx.MarkDrop();
    ctx.reason = freshnessError.find("stale") != std::string::npos
        ? "denm_stale"
        : freshnessError.find("future") != std::string::npos
            ? "denm_future" : "denm_freshness_invalid";
    return;
}
```

SPATEM, after timing validation and before identity/replay, validate every intersection carrying `minuteOfYear/dSecond` with `ValidateUtcFreshness`; missing fields produce `spatem_timestamp_missing`.

CPM, after decode and before replay:

```cpp
if (!ItsTimeConverter::ValidateAbsoluteFreshness(
        message.referenceTimeItsMs, context.itsTimestampMs,
        kCpmFreshnessPolicy, freshnessError))
{
    context.MarkDrop();
    context.reason = freshnessError.find("stale") != std::string::npos
        ? "cpm_stale"
        : freshnessError.find("future") != std::string::npos
            ? "cpm_future" : "cpm_freshness_invalid";
    return;
}
```

- [ ] **Step 5: Update all direct pipeline fixtures**

Every fixture that calls a production RX pipeline directly must set `itsTimestampMs` to the same ITS instant encoded in its payload. In particular:

- CAM identity fixtures set `itsTimestampMs` explicitly before `RxDecode::Process`.
- SPATEM identity fixtures add `minuteOfYear/dSecond` to their payload and set the matching reception instant; semantic and multi-intersection fixtures derive the reception instant from their existing UTC fields.
- `test_spatem_rx_wrong_btp_dispatch.cc` is reviewed to confirm it rejects before freshness; if it reaches decode, it also receives a matching timestamp.
- CPM `MakeVerifiedContext()` sets `itsTimestampMs = 123456`, matching `MakeValidInput()`; stale/future cases override both values coherently.
- The new DENM harness sets reception and reference times explicitly.

Do not add a production bypass. Preserve existing negative identity/timing cases and add stale/future cases separately.

- [ ] **Step 6: Run RX tests and commit after confirmation**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_semantic_timing.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Green/SPATEM/test_spatem_rx_multi_intersection.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_rx_pipeline.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_rx_freshness.py
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
```

```bash
git add scratch/vanetza_integration/context/packet/packet_context.h \
        scratch/vanetza_integration/context/packet/packet_context.cc \
        scratch/vanetza_integration/rx/rx_context_builder/rx_context_builder.cc \
        scratch/vanetza_integration/vanetza_runtime/vanetza_runtime.cc \
        scratch/vanetza_integration/rx/rx_decode/rx_decode.cc \
        scratch/vanetza_integration/denm/rx/denm_rx_pipeline.cc \
        scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc \
        scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc \
        scratch/test/Red/CAM/test_cam_rx_identity_binding.cc \
        scratch/test/Red/CAM/test_cam_rx_identity_binding.py \
        scratch/test/Red/SPATEM/test_spatem_rx_semantic_timing.cc \
        scratch/test/Red/SPATEM/test_spatem_rx_semantic_timing.py \
        scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.cc \
        scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.py \
        scratch/test/Red/SPATEM/test_spatem_rx_wrong_btp_dispatch.py \
        scratch/test/Green/SPATEM/test_spatem_rx_multi_intersection.cc \
        scratch/test/Green/SPATEM/test_spatem_rx_multi_intersection.py \
        scratch/test/Red/CPM/test_cpm_rx_pipeline.cc \
        scratch/test/Red/CPM/test_cpm_rx_pipeline.py \
        scratch/test/Red/CPM/test_cpm_synthetic_e2e.cc \
        scratch/test/Red/VAM/test_vam_scenario_subject_runtime_udp.cc \
        scratch/test/Red/VAM/test_vam_vru_endpoint_lifecycle.cc \
        scratch/test/Red/DENM/test_denm_rx_freshness.cc \
        scratch/test/Red/DENM/test_denm_rx_freshness.py \
        docs/superpowers/plans/2026-11-28-v2x-f2a-its-clock.md
git commit -m "fix(v2x): reject stale and future ITS messages"
```

---

### Task 7: Documentação, verificação integral e gate F2A

**Files:**
- Modify: `docs/ARCHITECTURE.md:72-115`
- Modify: `docs/development/CURRENT_STATE.md:15-27`
- Modify: `docs/superpowers/specs/2026-11-28-v2x-f2a-its-clock-design.md` apenas se a implementação descobrir ambiguidade comprovada.

**Interfaces:**
- Consumes: todos os commits anteriores.
- Produces: gate F2A verificável e evidência fresca.

- [ ] **Step 1: Update architecture and current state**

Document:

- `itsStartTime` é parseado uma vez e `itsEpoch` é obrigatório em serviços temporais ativos.
- CAM GDT, DENM detection/reference, CPM/VAM e position providers usam `ItsTimeConverter`.
- `PacketContext.itsTimestampMs` é a autoridade temporal RX.
- Freshness ocorre após decode e antes de replay/entrega.
- Políticas iniciais e limites de wrap CAM.
- Binding certificado→estação, CRL contínua e PKI efémera continuam pendentes.

- [ ] **Step 2: Run the full verification matrix**

```bash
cd /home/mmendes/final/ns-3.47
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
LC_ALL=C ninja -C cmake-cache -n ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=scratch python3 -m unittest discover -s scratch/v2x_analyzer/tests -p 'test_*.py' -v
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --suite all
git diff --check
secrun scan scratch docs
```

Expected:

- Build exit 0; Ninja dry-run `no work to do`.
- Analyzer 11/11.
- All zero failures/errors, sem skips novos.
- Whitespace e secret scan limpos.

- [ ] **Step 3: Review the complete branch diff**

```bash
git diff 116c2c8...HEAD --stat
git diff 116c2c8...HEAD --check
git status --short
```

Confirm that only F2A files changed and that `main`/remote não foram alterados.

- [ ] **Step 4: Commit documentation after explicit confirmation**

```bash
git add docs/ARCHITECTURE.md docs/development/CURRENT_STATE.md
git commit -m "docs(v2x): record checked ITS time and freshness contract"
```

- [ ] **Step 5: Present integration options**

Run the full suite once more on the exact final commit, then present:

1. Merge local para `main`.
2. Manter a branch como está.
3. Push e PR apenas com autorização separada.

Não eliminar a branch nem fazer push sem decisão explícita.

---

### Task 8: Correcções da revisão temporal

**Files:**
- Modify: `scratch/vanetza_integration/context/its_time/its_start_time_parser.{h,cc}`
- Modify: `scratch/vanetza_integration/context/its_time/its_time_converter.cc`
- Modify: `scratch/vanetza_integration/denm/builder/denm_builder.cc`
- Modify: `scratch/test/Red/Context/test_its_time_converter.cc`
- Modify: `scratch/test/Red/DENM/test_denm_builder_its_time.cc`
- Modify: `docs/superpowers/specs/2026-11-28-v2x-f2a-its-clock-design.md`
- Modify: `docs/ARCHITECTURE.md`
- Modify: `docs/superpowers/plans/2026-11-28-v2x-f2a-its-clock.md`

**Interfaces:**
- Consumes: `ItsUtcTimeReference`, `ItsStartTimeParser`.
- Produces: `ItsUtcTimeReference::year`, `ItsStartTimeParser::ConvertToIts`, freshness UTC com anos candidatos e `denm_detection_after_reference`.

- [ ] **Step 1: Write failing year-wrap, leap-second and future-DENM tests**

Add converter checks for 2026-12-31 23:59:59.500 versus 2027-01-01 00:00:00.000, 2016-12-31 23:59:60.000 versus 2017-01-01 00:00:01.000, and 23:59:60.500 versus 00:00:00.000. Add a parser round-trip for 9999-06-01. Add a DENM builder case with trigger 3500 ms and generation 3000 ms.

- [ ] **Step 2: Run tests and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_builder_its_time.py
```

Expected: missing `year`/inverse conversion and DENM future detection accepted.

- [ ] **Step 3: Implement exact UTC inversion and DENM ordering**

Add `year` to `ItsUtcTimeReference`, populate it in `ConvertToUtc`, and implement `ConvertToIts` with real year length, leap boundaries, support through year 9999 and overflow checks. In `ValidateUtcFreshness`, resolve previous/current/next year candidates and choose the closest ITS instant. In `DenmBuilder`, reject `detectionTimeItsMs > referenceTimeItsMs` with `denm_detection_after_reference`.

- [ ] **Step 4: Run focused regressions and build**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_converter.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_start_time_parser.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/DENM/test_denm_builder_its_time.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_semantic_timing.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_its_time_cross_service.py
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
```

- [ ] **Step 5: Run All and commit after explicit confirmation**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --suite all
git add scratch/vanetza_integration/context/its_time/its_start_time_parser.h \
        scratch/vanetza_integration/context/its_time/its_start_time_parser.cc \
        scratch/vanetza_integration/context/its_time/its_time_converter.cc \
        scratch/vanetza_integration/denm/builder/denm_builder.cc \
        scratch/test/Red/Context/test_its_time_converter.cc \
        scratch/test/Red/DENM/test_denm_builder_its_time.cc \
        docs/superpowers/specs/2026-11-28-v2x-f2a-its-clock-design.md \
        docs/ARCHITECTURE.md \
        docs/superpowers/plans/2026-11-28-v2x-f2a-its-clock.md
git commit -m "fix(v2x): handle UTC year wrap and future DENM detection"
```
