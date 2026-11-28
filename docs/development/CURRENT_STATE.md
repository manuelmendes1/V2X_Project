# V2X current state

Audit date: 2026-11-28.
Baseline main: 116c2c8aedb9c5e3210ff61f47976785d1205ef9.
Integration branch: integration/v2x-f2a-its-clock.

## Implemented in the current working tree

- Modular CAM, DENM, SPATEM, CPM and VAM evaluation/encoding components.
- BTP-B and GeoNetworking envelopes over an explicit UDP broadcast access bridge.
- Domain-scoped Vehicle, SPATEM and CPM V3 sign/verify services.
- Strict AID/version gates, PKI path validation and signed CRL loading.
- Shared checked ITS clock for CAM/DENM/SPATEM/CPM/VAM and RX freshness before replay.
- PacketContext logging, analyzer and Green/Red test harnesses.

## Not yet demonstrated

- Fresh build, full Green/Red suite, PKI runtime and end-to-end simulation for this exact state.
- Binding between verified certificate identity and stationId/MID.
- Continuous CRL validity through nextUpdate.
- Terminal TX completion semantics for every service.
- External ETSI/ITS-G5 interoperability.
- Operational VAM TX/RX with AID 638.
- Freshness behaviour in a full issued-PKI multi-service E2E campaign.

## Documentation rule

Historical logs and reports are evidence for their dated snapshot only. They are not proof of the current working tree. Every campaign must record HEAD, diff, binary, fixtures, credentials, launcher and hashes.
