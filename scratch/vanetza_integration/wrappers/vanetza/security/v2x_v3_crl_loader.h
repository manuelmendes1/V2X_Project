#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include <vanetza/common/clock.hpp>
#include <vanetza/security/hashed_id.hpp>
#include <vanetza/security/v3/revocation_lookup.hpp>

namespace vanetza
{
namespace security
{
class VerifyService;
}
}

namespace ns3
{

/**
 * Loads and authenticates one domain-specific ETSI TS 102 941 CRL.
 *
 * The directory contains crl.oer, the complete signed V3 envelope.
 * The returned lookup is independent of the active certificate validator.
 * The caller publishes it only after Load() returns successfully.
 */
class V2xV3CrlLoader final
{
public:
    static std::unique_ptr<vanetza::security::v3::RevocationMemoryLookup>
    Load(
        const std::filesystem::path& directory,
        const std::string& owner,
        const vanetza::security::HashedId8& expectedRoot,
        vanetza::security::VerifyService& verifier,
        vanetza::Clock::time_point now);
};

} // namespace ns3
