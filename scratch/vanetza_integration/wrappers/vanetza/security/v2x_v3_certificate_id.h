#pragma once

#include <string>

#include <vanetza/security/hashed_id.hpp>

class V2xV3CertificateId final
{
public:
    static std::string ToHex(
        const vanetza::security::HashedId8& certificateId);

    static bool FromHex(
        const std::string& value,
        vanetza::security::HashedId8& output);
};
