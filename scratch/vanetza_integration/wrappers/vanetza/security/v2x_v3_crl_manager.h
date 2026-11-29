#pragma once

#include <filesystem>
#include <memory>
#include <string>

#include <vanetza/common/clock.hpp>
#include <vanetza/security/hashed_id.hpp>
#include <vanetza/security/v3/revocation_lookup.hpp>

namespace vanetza
{
class Runtime;
namespace security
{
class VerifyService;
}
}

namespace ns3
{

class V2xV3CrlManager final :
    public vanetza::security::v3::RevocationLookup
{
public:
    V2xV3CrlManager(
        const std::filesystem::path& directory,
        const std::string& owner,
        const vanetza::security::HashedId8& expectedRoot,
        vanetza::security::VerifyService& verifier,
        const vanetza::Runtime& runtime,
        bool enableScheduling = true);

    ~V2xV3CrlManager() override;

    V2xV3CrlManager(const V2xV3CrlManager&) = delete;
    V2xV3CrlManager& operator=(const V2xV3CrlManager&) = delete;

    bool EnsureValid(
        vanetza::Clock::time_point now,
        std::string& error);

    bool Refresh(
        vanetza::Clock::time_point now,
        std::string& error);

    bool is_revoked(
        const vanetza::security::HashedId8& issuer,
        const vanetza::security::HashedId8& certificate) const override;

private:
    struct State;
    std::shared_ptr<State> m_state;
};

} // namespace ns3
