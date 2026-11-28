#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

#include <vanetza/security/hashed_id.hpp>

namespace ns3
{

struct PacketContext;

class V2xV3IdentityRegistry final
{
public:
    static V2xV3IdentityRegistry& Instance() noexcept;

    bool Register(
        const vanetza::security::HashedId8& certificateId,
        std::uint32_t stationId,
        std::string& error);

    std::optional<std::uint32_t> FindStationId(
        const vanetza::security::HashedId8& certificateId) const;

    bool Validate(
        const PacketContext& context,
        std::uint32_t expectedStationId,
        std::string& error) const;

    void Clear() noexcept;

private:
    V2xV3IdentityRegistry() = default;

    std::unordered_map<std::string, std::uint32_t> m_stationByCertificateId;
};

} // namespace ns3
