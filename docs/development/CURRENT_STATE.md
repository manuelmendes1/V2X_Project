# V2X current state

Updated: 2026-12-13.
Main baseline reviewed: `8031a93` (merge PR #57).
Working branch: `fix/ci-handler-count-and-site-review-20261213`.
Protocol inventory: `scratch/docs/RELEASE2/ETAPA_12_IMPLEMENTACAO_POR_PROTOCOLO.md`.

## Implemented

- Modular CAM, DENM, SPATEM, CPM, VAM and SREM evaluation/encoding components,
  with BTP-B and native GeoNetworking over the ns-3 802.11p link.
- VAM VRU Basic Service: role/VBS state machine, generation management and
  async scheduler, cluster lifecycle, PoTi, V3 security, production TX/RX and
  analyzer metrics. Closeout: `docs/etapa11-vam/ETAPA_11_VAM_CLOSEOUT_v2.md`.
- SREM baseline: request manager, replay, RX pipeline, SSP validation,
  synthetic source, BTP port 2007 / AID 140, Vanetza ASN.1 UPER codec and
  analyzer metrics, per-AID V3 signing authorization and a dedicated AID 140
  verifier profile. SREM↔SSEM correlation, role/sequence/lane checks and
  SPATEM consistency are implemented; the state is recorded in
  `scratch/docs/SREM/`.
- SSEM baseline: ASN.1 UPER codec, BTP 2008 / AID 637 transport policy and
  analyzer metrics, with the approved V2.1.1/26.02 baseline deviation
  recorded in `scratch/docs/SSEM/ETAPA_12_2_NORMATIVE_BASELINE_DECISION.md`.
- Shared checked ITS clock, absolute TX timestamps and RX freshness before
  replay/delivery.
- Domain-scoped Vehicle, SPATEM, CPM, VAM and SREM V3 security profiles with
  strict AID/version gates and canonical PKI path validation.
- Trusted `HashedId8 → stationId` registry and certificate-to-station binding
  for CAM, DENM, SPATEM and CPM; VAM verification uses AID 638 and VAM SSP.
- Root-signed AID 622 CRLs with authenticated snapshots, atomic lazy/scheduled
  refresh, and fail-closed `Configuration_Problem` verdicts. Failure paths no
  longer report `CertificateValidity::valid()`.
- `certificates/VAM/` documented credential layout with public hashes and no
  private keys; temporary PKI stays outside Git.
- Self-hosted CI runs from disposable workspace; fork PRs no longer execute
  on the self-hosted runner. ADR-004 records the native GeoNetworking bearer.

## Current gate evidence

- Suites on this branch: Red **455**, Green **90**, All **545**, 0 failures,
  0 errors (evidence: `runtime-20261216-vehicle-rx-only/`); focused contract
  for explicit VRU count passes.
- Congestion sweep: 2 VRUs → 6 VAM TX / 2 RX; 4 VRUs → 12 VAM TX / 12 RX,
  payload 34–42 B, analyzer PASS in both (`runtime-20261214-vam-congestion/`).
- Analyzer: **27/27** tests, including VAM, SREM and SSEM metrics.
- SREM UPER round-trip harness: 20 semantic checks plus truncated-payload
  rejection (`test_srem_uper_codec.py`); V3 signer authorization is covered
  by `test_srem_v3_signer_contract.py`.
- SSEM UPER round-trip harness: semantic fields plus truncated-payload
  rejection (`test_ssem_uper_codec.py`).
- SREM lifecycle: asynchronous completion, cancellation hold, retry and
  terminal TX-failure paths are covered by the new Red tests.
- AID 637 V3 security: `vehicle-ssem` issuer profile, signing authorization
  and a dedicated verifier profile with SSP publication after verification.
- SSEM signed runtime harness: AID 637 V3 sign/verify, SSP `0x01`, UPER
  decode and correlation to the originating SREM request (`granted`).
- SREM local TX retry runtime with completion and Access adapter shutdown
  before release.
- SSEM production RX boundary on BTP port 2008 with fail-closed decode and
  a status consumer; codec linked into the production object library.
- Build: `ns3.47-v2x_sumo-default` SHA-256 `79deeaab...`; `ninja -n` clean.
- SREM RX freshness (`kSremFreshnessPolicy{5000,1000}`), hardened replay
  keys/fingerprints and runtime shutdown without late physical TX.
- Vehicle RX-only policy: `--vehicleRxOnly` disables all vehicle-originated
  TX (signer replaced by a rejecting service, beaconing off, Application
  TX gates closed) while RX and verification remain available.
- Build: `ns3.47-v2x_sumo-default` SHA-256 `558d47cb...`; `ninja -n` clean.
- SUMO ingress: datagrams are accepted only from the configured peer address
  and oversized datagrams are detected with `MSG_TRUNC` and rejected.
- VAM E2E with explicit generation context: 4 TX, 2 RX, 2 deliveries,
  cluster 7 and `exit_criteria_all_pass=true`.
- CAM position scale is `kCamPositionScale = 1e7` (1/10 microdegree) in
  `scratch/vanetza_integration/cam/cam_constants.h`; notes saying `1e6` are
  wrong.

## Not yet demonstrated

- External ETSI/ITS-G5 interoperability or certification.
- A production ns-3 scenario that originates SSEM; the BTP 2008 receive
  boundary now exists in `VanetzaRuntime` (decode + consumer delivery),
  and the signed runtime harness proves security, decode and correlation,
  but no production station emits SSEM over the channel yet.
- Eight other Release-2 protocol plans listed as PROPOSED with open
  normative gates: MAPEM, IVIM, RTCMEM, POIM, IMZM, MIM, MVM and PIM.
- VAM pseudonym rotation with multiple tickets, digest-only signer
  identifiers, peer-observation/LDM inputs to generation, and a wall-clock
  measurement of `T_AssembleVAM`.
- Production PKI/HSM operation, MQTT, NAP and the external application.

## Branch protection

`main` is now protected with required status checks `static-contracts`,
`full-v2x` and `Problem-specific RED/GREEN and regression gates`; strict mode
is enabled and force pushes/deletions are blocked. Fork PRs do not run the
self-hosted `full-v2x` job.

## Documentation rule

Historical logs and reports are evidence only for their dated snapshot. Every
campaign must record HEAD, diff, binary, fixtures, credential scope, launcher
and hashes. Local commits require explicit confirmation; push, PR and merge
require separate authorization.
