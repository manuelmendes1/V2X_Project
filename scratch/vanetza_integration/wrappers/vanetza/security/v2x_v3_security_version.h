#pragma once

#include <cstdint>

#include <boost/variant/static_visitor.hpp>
#include <vanetza/security/secured_message.hpp>

namespace ns3
{

enum class V2xV3SecuredMessageVersion : std::uint8_t
{
    V2 = 2,
    V3 = 3
};

class V2xV3SecuredMessageVersionVisitor final
    : public boost::static_visitor<V2xV3SecuredMessageVersion>
{
public:
    using result_type = V2xV3SecuredMessageVersion;

    result_type operator()(
        const vanetza::security::v2::SecuredMessage&) const noexcept
    {
        return result_type::V2;
    }

    result_type operator()(
        const vanetza::security::v3::SecuredMessage&) const noexcept
    {
        return result_type::V3;
    }
};

inline V2xV3SecuredMessageVersion
GetV2xV3SecuredMessageVersion(
    const vanetza::security::SecuredMessageView& securedMessage)
{
    V2xV3SecuredMessageVersionVisitor visitor;
    return securedMessage.apply_visitor(visitor);
}

enum class V2xV3SecurityVersionGateResult : std::uint8_t
{
    RejectV2,
    AcceptV3
};

// This is the single policy decision used by both the production dispatcher
// and the behavioral test. The envelope alternative, not the ITS-AID,
// determines whether the version gate is passed.
inline V2xV3SecurityVersionGateResult
EvaluateV2xV3SecurityVersionGate(
    const vanetza::security::SecuredMessageView& securedMessage)
{
    switch (GetV2xV3SecuredMessageVersion(securedMessage))
    {
    case V2xV3SecuredMessageVersion::V2:
        return V2xV3SecurityVersionGateResult::RejectV2;

    case V2xV3SecuredMessageVersion::V3:
        return V2xV3SecurityVersionGateResult::AcceptV3;
    }

    return V2xV3SecurityVersionGateResult::RejectV2;
}

} // namespace ns3
