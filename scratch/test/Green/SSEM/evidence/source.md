# ETAPA 12.2 - SSEM Source Evidence

- Implementation baseline: branch `feat/ssem-sequence-timing-20261223`,
  parent of this closeout at `d94674f5c54cc85fbe5f86536bd2cdbd7dc3d602`.
- Normative decision: gate 12.2.1 closed with documented deviation in
  `scratch/docs/SSEM/ETAPA_12_2_NORMATIVE_BASELINE_DECISION.md`; the
  implementation uses the installed Vanetza 26.02 module (TS 103 301
  V2.1.1, local ASN.1 SHA-256
  `802c6fe528fc9c64fb879d42da9427bf0a1c685f1a755ee2cdc255ede42f3b35`) and
  does not claim V2.3.1 conformance.
- Task commits: 12.2.4 `fd58dcb`, 12.2.5 `ce562bb`, 12.2.6 `58f1dfc`,
  12.2.7 `73e9d07`, 12.2.15 `06d4c13`, 12.2.16 `d94674f`; the earlier
  SSEM baseline (model, UPER codec, RX semantics/replay, SREM/SPATEM
  correlation, PacketContext/logging/analyzer) is present in `main`.

## Implementation paths

- Neutral model, SSP and semantic validation:
  `scratch/vanetza_integration/ssem/types/ssem_message.h`,
  `scratch/vanetza_integration/ssem/types/ssem_request.h`,
  `scratch/vanetza_integration/ssem/security/ssem_ssp_validator.cc`.
- Registry, SREM adapter and lifecycle:
  `scratch/vanetza_integration/ssem/registry/ssem_request_registry.cc`,
  `scratch/vanetza_integration/ssem/adapter/ssem_srem_adapter.cc`,
  `scratch/vanetza_integration/ssem/lifecycle/ssem_timing_policy.h`.
- Controllers: `scratch/vanetza_integration/ssem/controller/ssem_controller.cc`,
  `ssem_synthetic_controller.cc`, `ssem_sumo_controller.cc`, and
  `scratch/vanetza_integration/ssem/source/ssem_sumo_profile.cc`.
- Codec, service, transport, replay and RX:
  `scratch/vanetza_integration/wrappers/vanetza/ssem/vanetza_ssem_codec.cc`,
  `scratch/vanetza_integration/ssem/service/ssem_service.cc`,
  `scratch/vanetza_integration/ssem/transport/ssem_transport_policy.h`,
  `scratch/vanetza_integration/ssem/replay/ssem_replay_protection.cc`,
  `scratch/vanetza_integration/ssem/rx/ssem_rx_pipeline.cc`.
- Logging, metrics and analyzer:
  `scratch/vanetza_integration/ssem/logging/ssem_log_fields.h`,
  `scratch/v2x_analyzer/metrics/ssem.py`, `scratch/v2x_analyzer/report.py`.
- Fixtures and tests: `scratch/test/fixtures/SSEM/*.json`,
  `scratch/test/Green/SSEM/*`, `scratch/test/Red/SSEM/*` — including
  `test_ssem_robustness_matrix.py` for the 12.2.17 negative matrix — and
  the reused security/CRL tests under `scratch/test/Red/Security/`.

## Scope and limits

- Scope: neutral SSEM profile, SREM-backed registry, deterministic
  synthetic TLS controller, read-only SUMO TLS controller with explicit
  lane/signal-group mapping, BTP 2008/AID 637/SSP 01 transport and security,
  RX semantic/freshness/replay pipeline, PacketContext/logging/analyzer,
  synthetic and controlled SUMO E2E harnesses, and the 16-category
  robustness matrix.
- Limits: synthetic/controlled SUMO validation only; no real traffic light
  control, no OTA interoperability and no ETSI certification claim.
