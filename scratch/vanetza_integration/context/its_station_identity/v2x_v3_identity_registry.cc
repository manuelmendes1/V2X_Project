#include "v2x_v3_identity_registry.h"

#include "vanetza_integration/context/packet/packet_context.h"

#include <string_view>

namespace ns3
{
namespace
{

std::string CertificateIdHex(
    const vanetza::security::HashedId8& certificateId)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string output(certificateId.size() * 2, '0');

    for (std::size_t index = 0; index < certificateId.size(); ++index)
    {
        output[index * 2] = digits[certificateId[index] >> 4];
        output[index * 2 + 1] = digits[certificateId[index] & 0x0fU];
    }

    return output;
}

bool IsCanonicalCertificateId(std::string_view value)
{
    if (value.size() != 16)
    {
        return false;
    }

    for (const char character : value)
    {
        if (!((character >= '0' && character <= '9') ||
              (character >= 'a' && character <= 'f')))
        {
            return false;
        }
    }

    return true;
}

bool Reject(std::string& error, const char* reason)
{
    error = reason;
    return false;
}

} // namespace

V2xV3IdentityRegistry&
V2xV3IdentityRegistry::Instance() noexcept
{
    static V2xV3IdentityRegistry registry;
    return registry;
}

bool
V2xV3IdentityRegistry::Register(
    const vanetza::security::HashedId8& certificateId,
    std::uint32_t stationId,
    std::string& error)
{
    if (stationId == 0)
    {
        return Reject(error, "Certificate identity stationId must not be zero");
    }

    const auto key = CertificateIdHex(certificateId);
    const auto found = m_stationByCertificateId.find(key);

    if (found != m_stationByCertificateId.end())
    {
        if (found->second == stationId)
        {
            error.clear();
            return true;
        }

        return Reject(error, "Certificate identity is already assigned to another station");
    }

    m_stationByCertificateId.emplace(key, stationId);
    error.clear();
    return true;
}

std::optional<std::uint32_t>
V2xV3IdentityRegistry::FindStationId(
    const vanetza::security::HashedId8& certificateId) const
{
    const auto found = m_stationByCertificateId.find(
        CertificateIdHex(certificateId));

    if (found == m_stationByCertificateId.end())
    {
        return std::nullopt;
    }

    return found->second;
}

bool
V2xV3IdentityRegistry::Validate(
    const PacketContext& context,
    std::uint32_t expectedStationId,
    std::string& error) const
{
    if (context.verifiedCertificateIdHex.empty())
    {
        return Reject(error, "Verified certificate identity is missing");
    }

    if (!IsCanonicalCertificateId(context.verifiedCertificateIdHex))
    {
        return Reject(error, "Verified certificate identity is malformed");
    }

    const auto found = m_stationByCertificateId.find(
        context.verifiedCertificateIdHex);

    if (found == m_stationByCertificateId.end())
    {
        return Reject(error, "Verified certificate identity is unregistered");
    }

    if (found->second != expectedStationId)
    {
        return Reject(error, "Verified certificate identity mismatch");
    }

    error.clear();
    return true;
}

void
V2xV3IdentityRegistry::Clear() noexcept
{
    m_stationByCertificateId.clear();
}

} // namespace ns3
