# V2X current state

Updated: 2026-11-29.
Main baseline: `8e061910929c8888a692d84101d426bafb8e9cc4`.
Integration branch: `integration/v2x-f2c-pki-crl`.
Local F2C commits: `1266d8a` (continuous PKI-backed CRL validation) and `7286da1` (automatic identity/PKI E2E without external fixtures).

## Implemented on the integration branch

- Modular CAM, DENM, SPATEM, CPM and VAM evaluation/encoding components, with BTP-B and GeoNetworking over the ns-3 access bridge.
- Shared checked ITS clock, absolute TX timestamps and RX freshness before replay/delivery.
- Domain-scoped Vehicle, SPATEM and CPM V3 sign/verify services with strict AID/version gates and canonical PKI path validation.
- Trusted `HashedId8 → stationId` registry and certificate-to-station binding for CAM, DENM, SPATEM and CPM. DENM binding uses the GeoNetworking origin MID rather than the immediate sender.
- Ephemeral V3 issuer profiles for Vehicle CAM-only, Vehicle DENM-only, Vehicle dual-AID, SPATEM RSU and CPM RSU, with exact AID/SSP validation, immutable publication, credential maps and manifests.
- Root-signed AID 622 CRLs with `thisUpdate`/`nextUpdate`, empty or AA-revoking entries, authenticated snapshots and atomic lazy/scheduled refresh.
- Dedicated CRL verifier without revocation lookup, preventing recursion between CRL authentication and the application validator.
- Fail-closed behavior for missing, expired or invalid CRLs, including `Configuration_Problem` and `PacketContext.reason = "crl_unavailable"`.
- Automatic four-AID E2E matrix covering valid binding, missing ID, unregistered ID, ticket A/endpoint B, revoked AA and expired CRL. The seven external PKI skips were removed only after the matrix passed.

## Current gate evidence

- Suite All: **431 tests, 0 failures, 0 errors, no skips**.
- Identity/PKI E2E matrix: **24/24 cases** across AIDs 36, 37, 137 and 639.
- Analyzer: **11/11 tests**.
- Build: `v2x_test_pki_issuer` and `ns3.47-v2x_sumo-default` clean; Ninja reports no pending work.
- Security and diff checks: `secrun scan` clean and `git diff --check` clean.
- Independent review: complete branch diff checked read-only for identity spoofing, registry poisoning, CRL recursion/lifetime, fixture secrecy, path safety and test bypasses; no critical or important findings.
- The isolated self-hosted CI for main run `46194987976` passed on baseline `8e06191`. The two local F2C commits have not been pushed, so they have not run in remote CI.

## Not yet demonstrated

- External ETSI/ITS-G5 interoperability and production PKI/HSM operation.
- Leaf AT/RSU or linkage-value CRL policies; the current policy revokes the domain AA only.
- Operational VAM TX/RX with AID 638.
- Terminal TX completion semantics for every service.
- MQTT, NAP and the external application integration, which remain outside the current simulator-critical path.

## Documentation rule

Historical logs and reports are evidence only for their dated snapshot. Every campaign must record HEAD, diff, binary, fixtures, credential scope, launcher and hashes. Local commits require explicit confirmation; push, PR and merge require separate authorization.
