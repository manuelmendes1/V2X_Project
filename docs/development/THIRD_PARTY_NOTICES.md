# Third-party notices and distribution gate

Status: distribution blocked until the project owner selects a license and completes legal review.

| Component | Role | Observed source | License / IPR status |
|---|---|---|---|
| ns-3.47 | Simulator core | External workspace | Upstream license must be preserved |
| Vanetza | BTP, GeoNet, DCC, security | `$HOME/opt/vanetza-cpm-gcc11` | LGPLv3 / LGPL-3.0-or-later; verify exact build |
| Crypto++ | Cryptography | `/usr/local/lib/libcryptopp.so` | Verify license and version from installed package |
| GeographicLib | Geodetic transforms | `$HOME/opt/geographiclib-gcc11` | Verify license and version from installed package |
| OpenSSL | TLS and cryptographic primitives | System library | Preserve OpenSSL license and notices |
| SUMO | Mobility and TraCI | External installation | Preserve SUMO license and notices |
| ETSI ASN.1 specifications and generated code | Message schemas | Project and Vanetza trees | IPR notice is separate from software license |
| vanetza-nap | Optional interoperability reference | `https://github.com/nap-it/vanetza-nap` | LGPLv3 software; ASN.1 IPR separate; not linked into Phase 0 |
| V2X test PKI issuer | Test-only V3 credential and CRL generation | `scratch/test/support/v3_pki_issuer` | Project test utility adapted from the locally audited standard issuer; Vanetza/OpenSSL licenses remain applicable |

Release gate: record exact versions, commit/tag, source URL, installed hash, license text, and notice location for every component before distribution.
