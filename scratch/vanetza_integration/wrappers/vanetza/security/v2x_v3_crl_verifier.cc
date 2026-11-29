#include "v2x_v3_crl_verifier.h"

#include <vanetza/common/position_provider.hpp>
#include <vanetza/common/runtime.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/verify_service.hpp>

#include <stdexcept>

namespace ns3
{

V2xV3CrlVerifier::V2xV3CrlVerifier(
    const vanetza::Runtime& runtime,
    vanetza::PositionProvider& position,
    vanetza::security::Backend& backend,
    const vanetza::security::v3::Certificate& root,
    const vanetza::security::v3::Certificate& aa) :
    m_verifier(runtime, backend, position)
{
    if (!m_issuerLookup.insert(aa) || !m_issuerLookup.insert(root))
    {
        throw std::runtime_error("CRL verifier issuer configuration is invalid");
    }

    m_trustStore.insert(root);
    m_certificateValidator.use_runtime(&runtime);
    m_certificateValidator.use_position_provider(&position);
    m_certificateValidator.use_location_checker(&m_locationChecker);
    m_certificateValidator.use_issuer_lookup(&m_issuerLookup);
    m_certificateValidator.use_trust_store(&m_trustStore);
    m_verifier.use_certificate_validator(&m_certificateValidator);
}

vanetza::security::VerifyService&
V2xV3CrlVerifier::verifier()
{
    return m_verifier;
}

} // namespace ns3
