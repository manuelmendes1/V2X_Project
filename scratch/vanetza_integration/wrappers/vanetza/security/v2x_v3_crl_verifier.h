#pragma once

#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/certificate.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/trust_store.hpp>

namespace vanetza
{
class Backend;
class PositionProvider;
class Runtime;
namespace security
{
class VerifyService;
}
}

namespace ns3
{

class V2xV3CrlVerifier final
{
public:
    V2xV3CrlVerifier(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        vanetza::security::Backend& backend,
        const vanetza::security::v3::Certificate& root,
        const vanetza::security::v3::Certificate& aa);

    vanetza::security::VerifyService& verifier();

private:
    vanetza::security::v3::IssuerMemoryLookup m_issuerLookup;
    vanetza::security::v3::TrustStore m_trustStore;
    vanetza::security::v3::DefaultLocationChecker m_locationChecker;
    vanetza::security::v3::DefaultCertificateValidator m_certificateValidator;
    vanetza::security::StraightVerifyService m_verifier;
};

} // namespace ns3
