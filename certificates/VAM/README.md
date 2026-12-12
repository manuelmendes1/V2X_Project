# VAM credential layout

This directory documents the protocol-specific credential organization
required by ETAPA 11, phase 11.8. **No private key, certificate with
operational identity, password or PKCS#12 bundle is versioned here.**

The runtime E2E uses a temporary PKI generated outside the repository
(`/tmp/opencode/vam-e2e-*` in the validated runs). Only paths, counts and
hashes of public inputs are recorded in evidence.

## Profile selected

| Field | Value |
|---|---|
| Credential profile | `vehicle-vam` |
| Security domain | ETSI ITS V3 standard ECC |
| ITS-AID | `638` (VRU Awareness) |
| VAM SSP | `01/FF` range, bitmap `01` |
| BTP destination port | `2018` (Type B) |
| GeoNetworking transport | `SHB`, `SECURED` |
| VRU profile | Profile 1 — Pedestrian (synthetic test identity) |

The normative ASN.1 inputs are pinned in `manifest/vam-profile.sha256`.

## Layout

```text
certificates/VAM/
├── README.md                    # this file
├── manifest/                    # public hashes and profile decisions
├── trust-roots/                 # intended trust anchor location (empty)
├── authorization-authorities/   # intended AA location (empty)
├── enrolment-authorities/       # intended EA location (empty)
├── authorization-tickets/       # intended AT location (empty)
├── vru-profile-1/               # pedestrian profile fixtures (empty)
├── vru-profile-2/               # reserved, no approved use case yet
└── test-fixtures/               # generation commands and limitations
```

Empty directories contain `.gitkeep` only. The existing PKI laboratory was
not moved or duplicated; see `test-fixtures/README.md`.

## Rules

1. Private keys stay outside Git and keep restrictive filesystem modes.
2. A fixture may be versioned only if it is deliberately non-productive.
3. DENM/CAM/CPM credentials are never reused for VAM without checking
   AID 638 and the VAM SSP bitmap.
4. Logs and analyzer output record certificate IDs/hashes, never secrets.
5. Rotation of pseudonyms is handled by the credential provider; stable
   SUMO person IDs and ns-3 node IDs are never used as ITS identities.
