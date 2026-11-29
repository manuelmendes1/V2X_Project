#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include <vanetza/common/clock.hpp>
#include <vanetza/security/hashed_id.hpp>
#include <vanetza/security/v3/basic_elements.hpp>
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

struct V2xV3CrlSnapshot
{
    std::unique_ptr<vanetza::security::v3::RevocationMemoryLookup> lookup;
    vanetza::security::v3::Time32 nextUpdate;
};

/**
 * Loads and authenticates one domain-specific ETSI TS 102 941 CRL.
 *
 * The directory contains crl.oer, the complete signed V3 envelope.
 * The returned lookup is independent of the active certificate validator.
 * The caller publishes it only after LoadSnapshot() returns successfully.
 *
 * Supported policy: a Root-signed HashedId8 CRL that revokes the domain AA.
 * Leaf AT ticket revocation and linkage-value CRLs are outside the current
 * Vanetza certificate-policy scope; their semantics are not interpreted or
 * enforced by this loader.
 */
class V2xV3CrlLoader final
{
public:
    static V2xV3CrlSnapshot LoadSnapshot(
        const std::filesystem::path& directory,
        const std::string& owner,
        const vanetza::security::HashedId8& expectedRoot,
        vanetza::security::VerifyService& verifier,
        vanetza::Clock::time_point now);
};

} // namespace ns3
