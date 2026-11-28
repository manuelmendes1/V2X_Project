# F2B — Identidade, PKI e CRL Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Vincular o certificado V3 verificado à estação resolvida, gerar PKI/CRL efémera e manter a CRL válida durante toda a execução.

**Architecture:** Um registry local confiável mapeia `HashedId8→stationId`; os verificadores propagam o certificado real e os pipelines aplicam binding antes de decode. Um emissor V3 de teste versionado cria credenciais e CRLs; um manager CRL mantém snapshots atómicos com refresh lazy/agendado e fail-closed.

**Tech Stack:** C++23, GCC 11, ns-3.47, Vanetza V3/ASN.1, OpenSSL, CMake/Ninja, Python unittest.

**Spec:** `docs/superpowers/specs/2026-11-28-v2x-f2b-identity-pki-crl-design.md`

## Global Constraints

- Base: `main` em `a3af7a9cca3291bd9ecc6554abb772fbcef7cfd6`; branch: `integration/v2x-f2b-identity-pki-crl`; spec commit: `121d9b1`.
- Execução inline e sequencial; confirmação explícita antes de cada commit local; nenhum push.
- Nenhum certificado recebido pode criar entrada no registry.
- Nenhuma mensagem pode ser entregue sem binding certificado→estação.
- CRL expirada sem reload produz fail-closed; CRL inválida nunca substitui uma válida.
- Revogação leaf/linkage-value e VAM/AID 638 ficam fora do escopo.
- Chaves privadas apenas em diretórios temporários `0600`; diretórios `0700`; nenhuma chave em Git ou logs.
- Testes não executam `cmake` nem `ninja -j`; o target de produção é preparado fora da suite.
- Nenhum skip oculto; os sete skips PKI só são removidos após E2E aprovado.

## File Structure

| File | Responsibility |
|---|---|
| `context/its_station_identity/v2x_v3_identity_registry.{h,cc}` | Registry confiável certificado→estação |
| `context/packet/packet_context.{h,cc}` | Identidade do certificado verificado |
| `wrappers/vanetza/security/v2x_v3_certificate_id.{h,cc}` | Conversão canónica HashedId8↔hex |
| `wrappers/vanetza/security/{denm,spatem,cpm}_v3_verify_service.cc` | Propagação de `certificate_id` |
| `wrappers/vanetza/security/{denm,spatem,cpm}_v3_sign_service.{h,cc}` | Registo do certificado local |
| `rx/rx_verify/rx_verify.cc` | Binding CAM |
| `denm/rx/denm_rx_pipeline.cc` | Binding da origem DENM antes do decode |
| `spatem/rx/spatem_rx_pipeline.cc` | Binding SPATEM antes do decode |
| `cpm/rx/cpm_rx_pipeline.cc` | Binding CPM antes do decode |
| `test/support/v3_pki_issuer/main.cpp` | Emissor V3 standard de teste |
| `test/support/pki_fixture.py` | Criação/limpeza de fixtures PKI temporárias |
| `wrappers/vanetza/security/v2x_v3_crl_loader.{h,cc}` | Snapshot CRL com `nextUpdate` |
| `wrappers/vanetza/security/v2x_v3_crl_manager.{h,cc}` | Refresh atómico, lazy e agendado |
| `wrappers/vanetza/security/v2x_v3_crl_verifier.{h,cc}` | Verificação CRL sem recursão |
| `test/Red/Security/test_v3_pki_issuer.py` | Contrato do emissor |
| `test/Red/Security/test_v3_crl_manager.{cc,py}` | Continuidade CRL |
| `test/Red/Context/test_vehicle_credential_discovery.py` | PKI Vehicle automática |
| `test/Red/CPM/test_cpm_synthetic_e2e.py` | PKI CPM automática |
| `docs/ARCHITECTURE.md`, `docs/development/CURRENT_STATE.md` | Contrato e estado final |

---

### Task 1: Registry de identidade V3

**Files:**
- Create: `scratch/vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h`
- Create: `scratch/vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.cc`
- Modify: `scratch/vanetza_integration/context/packet/packet_context.h:156-164`
- Modify: `scratch/vanetza_integration/context/packet/packet_context.cc:252-287`
- Modify: `scratch/CMakeLists.txt:303-307`
- Create: `scratch/test/Red/Context/test_v2x_v3_identity_registry.cc`
- Create: `scratch/test/Red/Context/test_v2x_v3_identity_registry.py`

**Interfaces:**
- Consumes: `vanetza::security::HashedId8`, `ns3::PacketContext`.
- Produces: `V2xV3IdentityRegistry::{Instance,Register,FindStationId,Validate,Clear}` e `PacketContext.verifiedCertificateIdHex`.

- [ ] **Step 1: Write the failing registry test**

```cpp
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/context/packet/packet_context.h"

#include <iostream>
#include <string>

int main()
{
    auto& registry = ns3::V2xV3IdentityRegistry::Instance();
    registry.Clear();

    vanetza::security::HashedId8 id{};
    id.fill(0x11);
    std::string error;
    bool ok = registry.Register(id, 1001, error);
    ok &= registry.FindStationId(id) == std::optional<std::uint32_t>{1001};

    ns3::PacketContext context{};
    context.verifiedCertificateIdHex = "1111111111111111";
    ok &= registry.Validate(context, 1001, error);
    ok &= !registry.Validate(context, 1002, error);

    context.verifiedCertificateIdHex.clear();
    ok &= !registry.Validate(context, 1001, error);
    context.verifiedCertificateIdHex = "2222222222222222";
    ok &= !registry.Validate(context, 1001, error);

    vanetza::security::HashedId8 other{};
    other.fill(0x11);
    ok &= registry.Register(other, 1002, error);
    ok &= registry.Register(id, 1001, error);

    registry.Clear();
    ok &= !registry.FindStationId(id).has_value();
    std::cout << (ok ? "V2X_V3_IDENTITY_REGISTRY=PASS\n"
                      : "V2X_V3_IDENTITY_REGISTRY=FAIL\n");
    return ok ? 0 : 1;
}
```

The Python harness compiles this test with `v2x_v3_identity_registry.cc`, `packet_context.cc`, `packet_payload.cc`, `packet_types.cc` and `-lvanetza_common`.

- [ ] **Step 2: Run the test and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_v2x_v3_identity_registry.py
```

Expected: missing registry header/source and missing `verifiedCertificateIdHex`.

- [ ] **Step 3: Implement the registry and PacketContext field**

Use `std::unordered_map<HashedId8, std::uint32_t>`. `Register` rejects zero station IDs, empty IDs and collisions. `Validate` requires a 16-digit lowercase hexadecimal ID, resolves it to `HashedId8`, and compares the registered station. Add `verifiedCertificateIdHex` next to the RX verification fields and reset it in `PacketContext::Reset()`.

- [ ] **Step 4: Register the source and run GREEN**

Add `v2x_v3_identity_registry.cc` once to `vanetza_cam_encoder_obj`, build, and rerun the registry test. Expected: `V2X_V3_IDENTITY_REGISTRY=PASS`.

- [ ] **Step 5: Commit after explicit confirmation**

```bash
git add scratch/vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h \
        scratch/vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.cc \
        scratch/vanetza_integration/context/packet/packet_context.h \
        scratch/vanetza_integration/context/packet/packet_context.cc \
        scratch/CMakeLists.txt \
        scratch/test/Red/Context/test_v2x_v3_identity_registry.cc \
        scratch/test/Red/Context/test_v2x_v3_identity_registry.py
git commit -m "feat(v2x): add trusted certificate identity registry"
```

---

### Task 2: Propagação e binding do certificado verificado

**Files:**
- Create: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.{h,cc}`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.cc:344-475`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.cc:151-219`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.cc:151-195`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.{h,cc}`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_sign_service.{h,cc}`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_sign_service.{h,cc}`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc:166-191`
- Modify: `scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc:100-124`
- Modify: `scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc:94-116`
- Modify: `scratch/vanetza_integration/context/simulation_controller/simulation_controller.cc`
- Modify: `scratch/vanetza_integration/rx/rx_verify/rx_verify.cc:5-23`
- Modify: `scratch/vanetza_integration/denm/rx/denm_rx_pipeline.cc:148-313`
- Modify: `scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc:164-193`
- Modify: `scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc:343-382`
- Modify: `scratch/CMakeLists.txt`
- Create: `scratch/test/Red/Context/test_v2x_v3_identity_binding.cc`
- Create: `scratch/test/Red/Context/test_v2x_v3_identity_binding.py`
- Modify: `scratch/test/Red/CAM/test_cam_rx_identity_binding.cc`
- Modify: `scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.cc`
- Modify: `scratch/test/Red/CPM/test_cpm_rx_pipeline.cc`

**Interfaces:**
- Consumes: `V2xV3IdentityRegistry`, `VerifyConfirm.certificate_id`, signer certificate material.
- Produces: `PacketContext.verifiedCertificateIdHex`, registry populado e gates de binding.

- [ ] **Step 1: Write failing binding tests**

Extend the existing CAM/SPATEM/CPM identity fixtures with:

```cpp
context.verificationSucceeded = true;
context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
V2xV3IdentityRegistry::Instance().Clear();
V2xV3IdentityRegistry::Instance().Register(
    *vanetza::security::v3::get_certificate_id(
        boost::get<vanetza::security::v3::SecuredMessage>(message).signer_identifier()),
    expectedStationId, error);
```

Add negative cases for empty ID, unregistered ID and ID registered to another station. Add a DENM forwarded case where the immediate sender differs from the GeoNetworking origin.

- [ ] **Step 2: Run tests and verify RED**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_rx_pipeline.py
```

Expected: binding cases are accepted because no certificate identity is propagated.

- [ ] **Step 3: Add canonical certificate ID conversion**

Implement `V2xV3CertificateId::ToHex(const HashedId8&)` and `FromHex(const std::string&)`. Reject malformed hex in `FromHex`.

- [ ] **Step 4: Propagate the verified ID**

In each domain verifier, after `verify()` returns, copy `confirm.certificate_id` into `RxBridgeContext::Current()->verifiedCertificateIdHex` using `ToHex`. Do this for success and failure when the ID is present; never infer it from the unverified signer identifier.

- [ ] **Step 5: Register local signer certificates**

Add `std::uint32_t stationId` to the three sign-service constructors. Register the active Vehicle certificate in `ReloadActiveCredential()` and the RSU ticket after certificate/key validation. Pass `m_vehicle.identity.stationId`, `m_endpoint.StationId()` and the CPM endpoint station ID at construction sites. Clear the registry in simulation start/shutdown.

- [ ] **Step 6: Add binding gates**

- CAM: after cryptographic success in `RxVerify::Process`.
- SPATEM/CPM: after V3 success and before decode.
- DENM: resolve `senderMid` to `gnSource` before decode, validate the certificate against `gnSource->identity.stationId`, then decode and compare ActionID origin.

Use `MarkDrop`/`Fail` with the three spec reasons and emit a neutral log event.

- [ ] **Step 7: Run focused tests, build and commit after confirmation**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_v2x_v3_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CAM/test_cam_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/SPATEM/test_spatem_rx_identity_binding.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_rx_pipeline.py
```

```bash
git add scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.h \
        scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.h \
        scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_sign_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_sign_service.h \
        scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_sign_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_sign_service.h \
        scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_sign_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/geonet/vanetza_geonet_adapter.cc \
        scratch/vanetza_integration/spatem/emitter/spatem_rsu_runtime.cc \
        scratch/vanetza_integration/cpm/emitter/cpm_rsu_runtime.cc \
        scratch/vanetza_integration/context/simulation_controller/simulation_controller.cc \
        scratch/vanetza_integration/rx/rx_verify/rx_verify.cc \
        scratch/vanetza_integration/denm/rx/denm_rx_pipeline.cc \
        scratch/vanetza_integration/spatem/rx/spatem_rx_pipeline.cc \
        scratch/vanetza_integration/cpm/rx/cpm_rx_pipeline.cc \
        scratch/CMakeLists.txt \
        scratch/test/Red/Context/test_v2x_v3_identity_binding.cc \
        scratch/test/Red/Context/test_v2x_v3_identity_binding.py \
        scratch/test/Red/CAM/test_cam_rx_identity_binding.cc \
        scratch/test/Red/SPATEM/test_spatem_rx_identity_binding.cc \
        scratch/test/Red/CPM/test_cpm_rx_pipeline.cc
git commit -m "feat(v2x): bind verified certificates to stations"
```

---

### Task 3: Emissor V3 standard com perfis completos

**Files:**
- Create: `scratch/test/support/v3_pki_issuer/main.cpp`
- Modify: `scratch/CMakeLists.txt`
- Create: `scratch/test/Red/Security/test_v3_pki_issuer.py`
- Modify: `docs/development/THIRD_PARTY_NOTICES.md`

**Interfaces:**
- Consumes: audited issuer source from `/home/mmendes/final/v2x-pki-lab/tools/standard-v3-issuer/main.cpp`.
- Produces: executable `v2x_test_pki_issuer` and perfis Vehicle/SPATEM/CPM.

- [ ] **Step 1: Vendor the audited issuer and add the build target**

Copy the audited source into the repository, preserve its OpenSSL/Vanetza checks, and add:

```cmake
add_executable(v2x_test_pki_issuer
    scratch/test/support/v3_pki_issuer/main.cpp)
target_compile_features(v2x_test_pki_issuer PRIVATE cxx_std_17)
target_link_libraries(v2x_test_pki_issuer PRIVATE
    -Wl,--start-group ${VANETZA_LIBS} -Wl,--end-group OpenSSL::Crypto)
set_target_properties(v2x_test_pki_issuer PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_OUTPUT_DIRECTORY}/scratch)
```

- [ ] **Step 2: Write the failing issuer contract test**

The Python test invokes `--dry-run` for every profile and asserts exact markers:

```text
ISSUER_PROFILE=standard
CREDENTIAL_PROFILE=<profile>
DOMAIN=<domain>
ROOT_ISSUE_AIDS=<aids>
AA_ISSUE_AIDS=<aids>
AT_APPLICATION_AIDS=<aids>
FILES_WRITTEN=0
DRY_RUN=PASS
```

It also asserts rejection of multiple RSU tickets and invalid nested validity.

- [ ] **Step 3: Run the test and verify RED**

Expected: target/source absent.

- [ ] **Step 4: Extend profile parsing and permissions**

Add `vehicle-cam-only`, `vehicle-denm-only` and `cpm-rsu`. Implement:

```cpp
void add_cam_application_permissions(Certificate&);
void add_denm_application_permissions(Certificate&);
void add_cpm_issue_permissions(Certificate&);
void add_cpm_application_permissions(Certificate&);
```

Use the existing CAM/DENM SSP values, SPATEM `01 80`, and CPM project SSP `01`. Validation must assert exact Root/AA/AT AID sets and reject cross-profile permissions.

- [ ] **Step 5: Generalise output and run GREEN**

Replace `--lab-root` with `--output`, keep immutable run directories and staging rename, write `credential-map.tsv` and `manifest.txt`, then run the issuer contract test and build the target.

- [ ] **Step 6: Commit after explicit confirmation**

```bash
git add scratch/test/support/v3_pki_issuer/main.cpp \
        scratch/CMakeLists.txt \
        scratch/test/Red/Security/test_v3_pki_issuer.py \
        docs/development/THIRD_PARTY_NOTICES.md
git commit -m "test(v2x): add standard V3 PKI issuer profiles"
```

---

### Task 4: CRLs do emissor e helper de fixtures

**Files:**
- Modify: `scratch/test/support/v3_pki_issuer/main.cpp`
- Create: `scratch/test/support/pki_fixture.py`
- Create: `scratch/test/Red/Security/test_v3_pki_fixture.py`
- Modify: `scratch/test/Red/Security/test_v3_pki_issuer.py`

**Interfaces:**
- Consumes: `v2x_test_pki_issuer`, Root/AA certificates and keys.
- Produces: `revocation/crl.oer`, `credential-map.tsv`, `manifest.txt` e helper temporário.

- [ ] **Step 1: Write failing CRL/fixture tests**

Assert that an issued run contains a Root-signed AID 622 CRL, valid `thisUpdate/nextUpdate`, empty entries by default, and a second run with the AA digest revoked. Assert file modes `0600/0700`, atomic publication and cleanup do contexto Python.

- [ ] **Step 2: Run tests and verify RED**

Expected: no CRL output and no fixture helper.

- [ ] **Step 3: Add CRL generation to the issuer**

Adapt the audited CRL construction/signing block from `test_v3_crl_oer_roundtrip_runtime.cc:149-370`. Add `--crl-validity-seconds` and `--revoke-aa`. Validate ASN.1, sign with the Root key and AID 622, verify the envelope, and write `revocation/crl.oer`.

- [ ] **Step 4: Implement the fixture helper**

```python
from contextlib import contextmanager
from pathlib import Path
import re
import subprocess
import tempfile


@contextmanager
def temporary_pki(profile: str, vehicles: int = 1, *, revoke_aa: bool = False):
    root = Path(__file__).resolve().parents[3]
    issuer = root / "build/scratch/v2x_test_pki_issuer"
    with tempfile.TemporaryDirectory(prefix=f"v2x-{profile}-") as temporary:
        output = Path(temporary) / "run"
        command = [
            str(issuer), "--output", str(output),
            "--profile", profile, "--vehicles", str(vehicles),
        ]
        if revoke_aa:
            command.append("--revoke-aa")
        result = subprocess.run(
            command, cwd=root, text=True, capture_output=True, check=True
        )
        match = re.search(r"^GENERATION_PUBLISHED=(.+)$", result.stdout, re.MULTILINE)
        if not match:
            raise RuntimeError("PKI issuer did not publish a generation path")
        yield Path(match.group(1)).resolve()


def certificate_map(run_directory: Path) -> Path:
    mapping = run_directory / "credential-map.tsv"
    if not mapping.is_file():
        raise RuntimeError(f"PKI credential map is missing: {mapping}")
    return mapping
```

The helper locates `build/scratch/v2x_test_pki_issuer`, creates a `TemporaryDirectory`, invokes the issuer, yields the run path and removes the directory on exit.

- [ ] **Step 5: Run issuer/fixture tests and commit after confirmation**

```bash
ninja -C cmake-cache -j4 v2x_test_pki_issuer
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_pki_issuer.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_pki_fixture.py
```

```bash
git add scratch/test/support/v3_pki_issuer/main.cpp \
        scratch/test/support/pki_fixture.py \
        scratch/test/Red/Security/test_v3_pki_issuer.py \
        scratch/test/Red/Security/test_v3_pki_fixture.py
git commit -m "test(v2x): generate ephemeral PKI and CRL fixtures"
```

---

### Task 5: Snapshot e manager CRL contínuo

**Files:**
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.{h,cc}`
- Create: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_manager.{h,cc}`
- Modify: `scratch/CMakeLists.txt`
- Create: `scratch/test/Red/Security/test_v3_crl_manager.cc`
- Create: `scratch/test/Red/Security/test_v3_crl_manager.py`

**Interfaces:**
- Consumes: `V2xV3CrlLoader`, `vanetza::security::v3::RevocationLookup`, `ManualRuntime`.
- Produces: `V2xV3CrlSnapshot`, `V2xV3CrlManager::{EnsureValid,Refresh,is_revoked}`.

- [ ] **Step 1: Write failing manager tests**

Use issued CRLs and `ManualRuntime`:

1. Initial CRL valid: `EnsureValid(now)` succeeds.
2. Advance to `nextUpdate`: `EnsureValid(now)` fails without a new file.
3. Atomically replace `crl.oer` with a new signed CRL: `EnsureValid(now)` succeeds.
4. Tampered replacement: old snapshot is retained; after expiry verification remains fail-closed.
5. `is_revoked` delegates to the current snapshot.

- [ ] **Step 2: Run tests and verify RED**

Expected: loader has no snapshot/nextUpdate and manager does not exist.

- [ ] **Step 3: Extend the loader**

Return `V2xV3CrlSnapshot { lookup, nextUpdate }` from `LoadSnapshot`. Keep `Load` as a thin compatibility wrapper only if existing callers require it during migration; remove it after Task 6.

- [ ] **Step 4: Implement the manager**

Use `std::shared_ptr<V2xV3CrlSnapshot>`, `std::mutex`, `EnsureValid(now)`, `Refresh()` and `is_revoked()`. `Refresh` loads into a local snapshot and swaps only after success. Without a valid snapshot, `is_revoked` returns `true`.

- [ ] **Step 5: Add scheduling**

Schedule `max(1 s, (nextUpdate - now) / 2)` through `ns3::Simulator`, cancel the previous `EventId`, and capture a `weak_ptr` to manager state. Allow `enableScheduling=false` in unit tests.

- [ ] **Step 6: Run manager tests and commit after confirmation**

```bash
ninja -C cmake-cache -j4 v2x_test_pki_issuer ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_crl_manager.py
```

```bash
git add scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.h \
        scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_manager.h \
        scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_manager.cc \
        scratch/CMakeLists.txt \
        scratch/test/Red/Security/test_v3_crl_manager.cc \
        scratch/test/Red/Security/test_v3_crl_manager.py
git commit -m "feat(v2x): add continuous fail-closed CRL manager"
```

---

### Task 6: Integrar CRL manager nos três domínios

**Files:**
- Create: `scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_verifier.{h,cc}`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.cc`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.cc`
- Modify: `scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.cc`
- Modify: `scratch/test/Red/Security/test_v3_crl_service_wiring.py`
- Modify: `scratch/test/Red/Security/test_v3_crl_runtime_config.py`
- Modify: `scratch/CMakeLists.txt`

**Interfaces:**
- Consumes: `V2xV3CrlManager`, dedicated CRL verifier, domain Root/AA configuration.
- Produces: verificação CRL contínua em Vehicle/SPATEM/CPM.

- [ ] **Step 1: Write failing domain tests**

Assert that each verifier owns a manager, attaches it to the application validator, uses a separate CRL verifier and calls `EnsureValid(runtime.now())` before application verification. Add expiry/recovery tests per domain.

- [ ] **Step 2: Run tests and verify RED**

Expected: static one-shot loader wiring remains.

- [ ] **Step 3: Implement dedicated CRL verification**

For each domain, construct a `V2xV3CrlVerifier` with the same Root/AA/backend but no revocation lookup. Pass it to the manager for initial load and reload.

- [ ] **Step 4: Replace one-shot loading**

Construct `V2xV3CrlManager`, attach it to `DefaultCertificateValidator`, and call `EnsureValid` at the start of `verify()`. On failure return `Configuration_Problem` and set `PacketContext.reason = "crl_unavailable"`.

- [ ] **Step 5: Run domain tests, build and commit after confirmation**

```bash
ninja -C cmake-cache -j4 ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_crl_service_wiring.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_crl_runtime_config.py
```

```bash
git add scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_verifier.h \
        scratch/vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_verifier.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.cc \
        scratch/vanetza_integration/wrappers/vanetza/security/cpm_v3_verify_service.cc \
        scratch/test/Red/Security/test_v3_crl_service_wiring.py \
        scratch/test/Red/Security/test_v3_crl_runtime_config.py \
        scratch/CMakeLists.txt
git commit -m "feat(v2x): enforce continuous CRL validity per domain"
```

---

### Task 7: PKI E2E automática e remoção dos skips

**Files:**
- Modify: `scratch/test/Red/Context/test_vehicle_credential_discovery.py`
- Modify: `scratch/test/Red/CPM/test_cpm_synthetic_e2e.py`
- Modify: `scratch/test/Red/Context/test_vehicle_credential_discovery.cc` se forem necessários novos cenários
- Create: `scratch/test/Red/Security/test_v3_identity_binding_e2e.cc`
- Create: `scratch/test/Red/Security/test_v3_identity_binding_e2e.py`

**Interfaces:**
- Consumes: `temporary_pki`, issuer profiles, registry/binding and CRL manager.
- Produces: sete skips removidos e matriz E2E AIDs 36/37/137/639.

- [ ] **Step 1: Write failing automatic-PKI tests**

Replace `skipUnless`/external fixture discovery with `temporary_pki("vehicle-dual-aid", vehicles=2)` and `temporary_pki("cpm-rsu")`. Add positive and ticket-A/endpoint-B cases for CAM, DENM, SPATEM and CPM.

- [ ] **Step 2: Run tests and verify RED**

Expected: external variables are still required or binding negatives are not exercised.

- [ ] **Step 3: Wire fixtures into the harnesses**

Use the generated `credential-map.tsv`, run directory and `revocation/crl.oer`. Keep all existing signature, AID, lifecycle and path assertions.

- [ ] **Step 4: Add the four-AID E2E matrix**

For each AID: valid binding passes; missing ID, unregistered ID and mismatched station drop before replay/delivery. Include revoked-AA and expired-CRL fail-closed cases.

- [ ] **Step 5: Run E2E and commit after confirmation**

```bash
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Context/test_vehicle_credential_discovery.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/CPM/test_cpm_synthetic_e2e.py
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --test Red/Security/test_v3_identity_binding_e2e.py
```

```bash
git add scratch/test/Red/Context/test_vehicle_credential_discovery.py \
        scratch/test/Red/Context/test_vehicle_credential_discovery.cc \
        scratch/test/Red/CPM/test_cpm_synthetic_e2e.py \
        scratch/test/Red/Security/test_v3_identity_binding_e2e.cc \
        scratch/test/Red/Security/test_v3_identity_binding_e2e.py
git commit -m "test(v2x): run identity and PKI E2E without external fixtures"
```

---

### Task 8: Documentação, gate F2 e revisão final

**Files:**
- Modify: `docs/ARCHITECTURE.md`
- Modify: `docs/development/CURRENT_STATE.md`
- Modify: `docs/superpowers/specs/2026-11-28-v2x-f2b-identity-pki-crl-design.md` apenas se a implementação revelar ambiguidade comprovada.
- Modify: `docs/superpowers/plans/2026-11-28-v2x-f2b-identity-pki-crl.md`

**Interfaces:**
- Consumes: todos os commits anteriores.
- Produces: gate F2 verificável e evidência fresca.

- [ ] **Step 1: Update architecture and current state**

Document registry, propagation of `certificate_id`, binding points, issuer profiles, CRL manager, refresh, fail-closed e remoção dos skips.

- [ ] **Step 2: Run the full verification matrix**

```bash
ninja -C cmake-cache -j4 v2x_test_pki_issuer ns3.47-v2x_sumo-default
LC_ALL=C ninja -C cmake-cache -n ns3.47-v2x_sumo-default
PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=scratch python3 -m unittest discover -s scratch/v2x_analyzer/tests -p 'test_*.py' -v
PYTHONDONTWRITEBYTECODE=1 python3 scratch/test/run_tests.py --suite all
git diff --check
secrun scan $(git diff --name-only) $(git ls-files --others --exclude-standard)
```

Expected: build exit 0, analyzer 11/11, All zero failures/errors e zero skips PKI externos.

- [ ] **Step 3: Independent review**

Review the complete branch diff for identity spoofing, registry poisoning, CRL recursion/lifetime, fixture secrecy, path safety and test bypasses. Fix all critical/important findings with TDD before integration.

- [ ] **Step 4: Commit documentation after explicit confirmation**

```bash
git add docs/ARCHITECTURE.md docs/development/CURRENT_STATE.md \
        docs/superpowers/specs/2026-11-28-v2x-f2b-identity-pki-crl-design.md \
        docs/superpowers/plans/2026-11-28-v2x-f2b-identity-pki-crl.md
git commit -m "docs(v2x): record identity PKI and continuous CRL gates"
```

- [ ] **Step 5: Present integration options**

Run All once more on the exact final commit, then offer: merge local para `main`, push/PR com autorização separada, ou manter a branch. Não eliminar a branch nem fazer push sem decisão explícita.
