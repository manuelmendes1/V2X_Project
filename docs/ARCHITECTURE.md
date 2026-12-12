# V2X Project Architecture

## Overview

The repository integrates **ns-3.47**, **Vanetza**, **SUMO**, and ETSI V2X facilities. A simulation application synchronizes mobility from SUMO, exchanges ETSI messages through Vanetza and ns-3, and produces packet logs for analysis and validation.

```mermaid
flowchart LR
    subgraph External[External Dependencies]
        SUMO[SUMO Mobility]
        NS3[ns-3.47]
        VAN[Vanetza]
        OSSL[OpenSSL]
    end

    subgraph Build[Build and Entry Points]
        CMAKE[scratch/CMakeLists.txt]
        SIM[scratch/v2x/v2x_sumo.cc]
        CMAKE --> SIM
    end

    subgraph Integration[V2X Integration Layer]
        ADAPT[SUMO Adapter]
        CORE[Core and Context]
        RT[Vanetza Runtime]

        MSG[CAM / DENM / CPM / SPATEM / VAM / VRU]
        SEC[Security and Signing]
        RX[Reception and Decoding]

        CORE --> RT
        RT --> MSG
        RT --> SEC
        RT --> RX
        ADAPT --> CORE
    end

    subgraph Pipeline[Packet Pipelines]
        TX[GENERATE -> ENCODE -> SIGN -> BTP_TX -> GEONET_TX -> ACCESS_TX -> SEND -> TX_COMPLETE]
        RXPIPE[RAW_RX -> ACCESS_RX -> GEONET_RX -> BTP_RX -> VERIFY -> DECODE -> REPLAY -> RECEPTION -> DELIVER]
    end

    subgraph Validation[Validation and Output]
        TESTS[scratch/test<br/>Green / Red suites]
        ANALYZER[scratch/v2x_analyzer]
        LOGS[PacketContext Logs and Evidence]
        TESTS --> LOGS
        ANALYZER --> LOGS
    end

    SUMO -->|vehicle state| ADAPT
    SIM --> ADAPT
    SIM --> CORE

    NS3 -->|access and DCC| RT
    VAN -->|BTP / GeoNetworking| RT
    OSSL -->|signing and verification| SEC

    MSG --> TX
    SEC --> TX
    TX -->|transmit| NS3

    NS3 -->|receive| RXPIPE
    RXPIPE --> RX
    RX --> ANALYZER

    TX --> LOGS
    RXPIPE --> LOGS
    TESTS -->|run| SIM
```

## Major Components

- **Simulation entry point:** `scratch/v2x/v2x_sumo.cc` coordinates the SUMO-based scenario and ns-3 simulation.
- **Vanetza integration:** `scratch/vanetza_integration/` contains CAM, DENM, CPM, SPATEM, VAM, and VRU handling, plus runtime, security, context, reception, and SUMO adapters.
- **Message processing:** CAM, DENM, SPATEM, CPM and VAM have generation, encoding, BTP/GeoNetworking, security and reception pipelines in the production executable. VAM also drives role/VBS state, cluster lifecycle and asynchronous transaction completion; see `docs/etapa11-vam/ETAPA_11_VAM_CLOSEOUT_v2.md` for the validated scope and limitations.
- **ITS time:** `--itsStartTime` is parsed once into `SimulationContext::itsEpoch`. `ItsTimeConverter` resolves overflow-checked ITS timestamps for TX and RX. CAM, DENM, SPATEM and CPM enforce freshness after decode and before replay/delivery.
- **V3 identity:** domain signers register the effective certificate `HashedId8` with the station ID. Verifiers propagate `VerifyConfirm.certificate_id` into `PacketContext.verifiedCertificateIdHex`; CAM, DENM, SPATEM and CPM bind it to the resolved station or GeoNetworking origin before decode, replay or delivery.
- **PKI fixtures:** `scratch/test/support/v3_pki_issuer` generates temporary Root→AA→AT credentials for Vehicle CAM-only, Vehicle DENM-only, Vehicle dual-AID, SPATEM RSU and CPM RSU profiles. `temporary_pki` publishes immutable runs with credential maps, manifests and CRLs, then removes all private material after each test.
- **Continuous CRL:** each domain authenticates a Root-signed AID 622 CRL through a dedicated verifier without revocation lookup. The CRL manager keeps an atomic `nextUpdate` snapshot, refreshes lazily and on an ns-3 schedule, retains the previous snapshot after failed authentication and fails closed when no valid CRL is available.
- **SUMO synchronization:** the SUMO adapter supplies vehicle state and scenario mobility to the simulation.
- **Analyzer:** `scratch/v2x_analyzer/` parses V2X logs and computes validation metrics and reports.
- **Tests:** `scratch/test/` contains positive and negative CAM, DENM, SPATEM, CPM, VAM, security and SUMO contracts. The complete All suite and runtime evidence are tracked separately from static wiring tests.
- **Evidence:** runtime logs and collected evidence support functional validation.

## Temporal contract

- The simulation keeps SUMO logical time, ns-3 elapsed time and absolute ITS time as separate domains.
- `ItsStartTimeParser` converts the configured UTC start to the TAI/ITS epoch; `SimulationContext::ConfigureItsTime` publishes it only after successful parsing.
- `ItsTimeConverter` rejects negative elapsed time, `int64_t` overflow and TimestampIts values outside `0..2^42-1`; sub-millisecond elapsed time is truncated deterministically.
- CAM `generationDeltaTime` is the absolute ITS timestamp modulo 65536. DENM detection uses the trigger elapsed time; DENM reference uses the current generation instant.
- CPM, VAM and the ns-3/SPATEM/CPM position providers use the same converter.
- `PacketContext.itsTimestampMs` is the immutable ITS reception instant. Missing or invalid RX time aborts before routing.
- Freshness is enforced after decode and before replay/delivery with initial project policy: CAM 1000 ms age/1000 ms future skew, DENM 5000/1000 ms, SPATEM 1000/1000 ms and CPM 1000/1000 ms. CAM windows must sum to less than 32768 ms to avoid modular ambiguity.
- SPATEM UTC references are converted back to ITS for the previous/current/next year and the closest instant is selected; year length and leap seconds are handled explicitly. DENM detection time may not follow its reference time.
- These thresholds are project policy, not an ETSI conformance claim; performance calibration remains future work.

## Identity and PKI contract

- The trusted identity source is the certificate digest returned by Vanetza after successful V3 verification, not a station ID claimed by the payload.
- `V2xV3IdentityRegistry` stores `HashedId8 → stationId`. Missing, malformed, unregistered or mismatched identities are rejected with `v3_certificate_identity_*` reasons.
- CAM binds after the V3 security verdict. DENM resolves the GeoNetworking source MID before binding, so a forwarded DENM cannot be attributed to the immediate L2 sender. SPATEM and CPM bind the resolved sender station before decode.
- The test issuer creates ephemeral NIST P-256 credentials with exact AID/SSP policy for CAM, DENM, SPATEM and CPM. Private keys are written only inside mode-0700 temporary runs with mode-0600 files and are never logged or committed.
- The four-AID E2E matrix covers valid binding, missing ID, unregistered ID, ticket A/endpoint B, revoked AA and expired CRL. Negative binding cases stop at VERIFY, before replay state or application delivery can change.

## CRL lifecycle

```mermaid
flowchart LR
    ROOT[Root CA] -->|signs AID 622 CRL| CRL[crl.oer]
    CRL --> DEDICATED[Dedicated CRL verifier]
    DEDICATED -->|authenticated snapshot| MANAGER[Atomic CRL manager]
    MANAGER -->|lazy / scheduled refresh| DEDICATED
    MANAGER --> VALIDATOR[Application certificate validator]
    VALIDATOR -->|valid| PIPELINE[V3 RX pipeline]
    MANAGER -->|missing / expired / invalid| DROP[Configuration_Problem + crl_unavailable]
```

- `V2xV3CrlLoader::LoadSnapshot` authenticates the complete V3 envelope, validates the ETSI TS 102 941 payload and returns the revocation lookup with `nextUpdate`.
- `V2xV3CrlManager` publishes a new `shared_ptr<const snapshot>` only after successful authentication. A failed refresh leaves the previous snapshot intact; `EnsureValid` still rejects an expired snapshot.
- Refresh is lazy on the receive path and scheduled through ns-3 with a `weak_ptr` callback. The application validator uses the manager as its revocation lookup; the CRL verifier itself never attaches that lookup, preventing recursion.

## TX Flow

```mermaid
sequenceDiagram
    participant App as V2X Application
    participant SEC as Security
    participant VAN as Vanetza BTP/GeoNetworking
    participant NS3 as ns-3 Access/DCC

    App->>App: Generate ETSI facility message
    App->>App: Encode
    App->>SEC: Sign
    SEC-->>App: Signed payload
    App->>VAN: BTP_TX
    VAN->>NS3: GEONET_TX / ACCESS_TX
    NS3-->>App: SEND / TX_COMPLETE
```

## RX Flow

```mermaid
sequenceDiagram
    participant NS3 as ns-3 Access/DCC
    participant VAN as Vanetza BTP/GeoNetworking
    participant SEC as Security
    participant APP as V2X Application

    NS3->>VAN: RAW_RX / ACCESS_RX
    VAN->>VAN: GEONET_RX / BTP_RX
    VAN->>SEC: VERIFY + continuous CRL gate
    SEC-->>APP: VerifyConfirm + certificate_id
    APP->>APP: Bind certificate_id to station / GN origin
    APP->>APP: DECODE / REPLAY / RECEPTION
    APP-->>APP: DELIVER
```
