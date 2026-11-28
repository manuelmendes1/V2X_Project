#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_certificate_id.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>

int main()
{
    vanetza::security::HashedId8 id{
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0xff};
    bool ok = V2xV3CertificateId::ToHex(id) == "00010203040506ff";

    vanetza::security::HashedId8 parsed{};
    ok &= V2xV3CertificateId::FromHex("00010203040506ff", parsed);
    ok &= parsed == id;
    ok &= !V2xV3CertificateId::FromHex("00010203040506FF", parsed);
    ok &= !V2xV3CertificateId::FromHex("abc", parsed);
    ok &= !V2xV3CertificateId::FromHex("gggggggggggggggg", parsed);

    std::cout << (ok ? "V2X_V3_CERTIFICATE_ID=PASS\n"
                      : "V2X_V3_CERTIFICATE_ID=FAIL\n");
    return ok ? 0 : 1;
}
