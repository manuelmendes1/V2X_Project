# SPATEM ETSI Security V3 — Offline Cryptographic Verification

This harness independently verifies the first SecuredMessage V3 captured
from the SPATEM RSU transmission run.

It uses the installed Vanetza security implementation, OpenSSL backend,
DefaultCertificateValidator, Root trust anchor and AA issuer certificate.

The captured network frame includes a 4-byte GeoNetworking Basic Header.
The remaining 350 bytes are decoded as an ETSI V3 SecuredMessage.

Acceptance checks:
- Complete OER deserialization.
- ITS-AID 137.
- Original message returns VerificationReport::Success.
- A one-bit mutation remains decodable but returns
  VerificationReport::False_Signature.

The test is offline verification of a captured TX frame. It does not
demonstrate reception or application delivery by a second node.

## Rebuild

Set REPO_PATH to the ns-3 worktree and VANETZA_PREFIX to the installed
Vanetza prefix, then run:

    cmake -S . -B build -G Ninja \
      -DCMAKE_CXX_COMPILER=/usr/bin/g++-11 \
      -DCMAKE_BUILD_TYPE=Release \
      -DREPO_PATH="$REPO_PATH" \
      -DCMAKE_PREFIX_PATH="$VANETZA_PREFIX"

    cmake --build build --parallel 2

Run the executable with the SPATEM PKI runtime directory and captured
spatem_first_secured_frame.bin as its two arguments.

The source uses the ITS start time and simulation offset from the
2026-11-25 09:26:03 transmission run.
