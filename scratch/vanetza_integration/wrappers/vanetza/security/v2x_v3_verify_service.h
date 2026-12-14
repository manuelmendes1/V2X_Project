#pragma once

#include <memory>
#include <string>

#include <vanetza/security/verify_service.hpp>

namespace vanetza
{
class PositionProvider;
class Runtime;
}

namespace ns3
{

class V2xV3VerifyService final : public vanetza::security::VerifyService
{
public:
    V2xV3VerifyService(
        const vanetza::Runtime& runtime,
        vanetza::PositionProvider& position,
        const std::string& vehiclePkiRunDirectory,
        const std::string& spatemPkiDirectory,
        const std::string& cpmPkiDirectory,
        const std::string& vamPkiDirectory,
        const std::string& vehicleRevocationDirectory,
        const std::string& spatemRevocationDirectory,
        const std::string& cpmRevocationDirectory,
        const std::string& vamRevocationDirectory);

    ~V2xV3VerifyService() override;

    V2xV3VerifyService(const V2xV3VerifyService&) = delete;
    V2xV3VerifyService& operator=(const V2xV3VerifyService&) = delete;

    vanetza::security::VerifyConfirm verify(
        const vanetza::security::VerifyRequest& request) override;

private:
    // Domain-scoped CRL paths; consumed by the domain verifier loaders.
    std::string m_vehicleRevocationDirectory;
    std::string m_spatemRevocationDirectory;
    std::string m_cpmRevocationDirectory;
    std::string m_vamRevocationDirectory;

    std::unique_ptr<vanetza::security::VerifyService> m_vehicleVerifier;
    std::unique_ptr<vanetza::security::VerifyService> m_vamVerifier;
    std::unique_ptr<vanetza::security::VerifyService> m_sremVerifier;
    std::unique_ptr<vanetza::security::VerifyService> m_ssemVerifier;
    std::unique_ptr<vanetza::security::VerifyService> m_spatemVerifier;
    std::unique_ptr<vanetza::security::VerifyService> m_cpmVerifier;
};

} // namespace ns3
