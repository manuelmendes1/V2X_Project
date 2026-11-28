#include "spatem_v3_sign_service.h"
#include "v2x_pki_path_validator.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential.h"
#include "vanetza_integration/context/vehicle_security/vehicle_credential_binding_validator.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"

#include <filesystem>
#include <stdexcept>
#include <utility>

#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_provider.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/persistence.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/sign_header_policy.hpp>
#include <vanetza/security/v3/sign_service.hpp>
#include <vanetza/security/v3/static_certificate_provider.hpp>
#include <vanetza/security/v3/trust_store.hpp>

namespace ns3
{

namespace
{
constexpr vanetza::ItsAid kSpatemItsAid = 137;

} // namespace

struct SpatemV3SignService::Impl
{
    vanetza::ManualRuntime& runtime;
    vanetza::PositionProvider& position;

    std::unique_ptr<vanetza::security::Backend> backend;
    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;
    vanetza::security::v3::DefaultLocationChecker locationChecker;
    vanetza::security::v3::DefaultCertificateValidator certificateValidator;

    std::unique_ptr<
        vanetza::security::v3::StaticCertificateProvider>
        certificateProvider;

    std::unique_ptr<
        vanetza::security::v3::DefaultSignHeaderPolicy>
        signHeaderPolicy;

    std::unique_ptr<
        vanetza::security::v3::StraightSignService>
        signer;

    Impl(
        vanetza::ManualRuntime& rt,
        vanetza::PositionProvider& pos,
        std::uint32_t stationId,
        const std::string& pkiDirectory)
        : runtime(rt),
          position(pos)
    {
        if (pkiDirectory.empty())
        {
            throw std::runtime_error(
                "SPATEM PKI directory is required");
        }

        const auto directory = V2xPkiPathValidator::RequireDirectory(
            std::filesystem::path(pkiDirectory), "SPATEM");

        const auto rootFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-root.cert",
                "SPATEM", "certificate");
        const auto aaFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-aa.cert",
                "SPATEM", "certificate");
        const auto ticketFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-rsu-ticket-000.cert",
                "SPATEM", "certificate");
        const auto privateKeyFile =
            V2xPkiPathValidator::RequireSecureFile(
                directory,
                "spatem-rsu-ticket-000.pem",
                "SPATEM", "private key");

        const auto root =
            vanetza::security::v3::load_certificate_from_file(
                rootFile.path());
        const auto aa =
            vanetza::security::v3::load_certificate_from_file(
                aaFile.path());
        const auto ticket =
            vanetza::security::v3::load_certificate_from_file(
                ticketFile.path());
        const auto privateKey =
            vanetza::security::load_private_key_from_pem_file(
                privateKeyFile.path());

        // Reject an incorrectly paired ticket/key before the signer is
        // initialized. Reuse the existing credential binding validator.
        VehicleCredential signingCredential{};
        signingCredential.certFile = ticketFile.path();
        signingCredential.keyFile = privateKeyFile.path();

        if (!VehicleCredentialBindingValidator::Validate(signingCredential))
        {
            throw std::runtime_error(
                "SPATEM ticket certificate/private key binding validation failed");
        }

        const auto certificateId = ticket.calculate_digest();
        if (!certificateId)
        {
            throw std::runtime_error("SPATEM ticket certificate digest is unavailable");
        }

        std::string registrationError;
        if (!V2xV3IdentityRegistry::Instance().Register(
                *certificateId, stationId, registrationError))
        {
            throw std::runtime_error(
                "SPATEM certificate identity registration failed: " +
                registrationError);
        }

        if (!issuerLookup.insert(aa) ||
            !issuerLookup.insert(root))
        {
            throw std::runtime_error(
                "SPATEM PKI issuer configuration is invalid");
        }

        // The root alone is explicitly trusted; the AA is an issuer,
        // not an independent trust anchor.
        trustStore.insert(root);

        backend =
            vanetza::security::create_backend("default");

        if (!backend)
        {
            throw std::runtime_error(
                "Unable to create SPATEM security backend");
        }

        certificateValidator.use_runtime(&runtime);
        certificateValidator.use_position_provider(&position);
        certificateValidator.use_location_checker(&locationChecker);
        certificateValidator.use_issuer_lookup(&issuerLookup);
        certificateValidator.use_trust_store(&trustStore);

        // Keep the certificate, key and policy alive for the lifetime
        // of StraightSignService.
        certificateProvider =
            std::make_unique<
                vanetza::security::v3::StaticCertificateProvider>(
                    ticket,
                    privateKey);

        signHeaderPolicy =
            std::make_unique<
                vanetza::security::v3::DefaultSignHeaderPolicy>(
                    runtime,
                    position,
                    *certificateProvider);

        // Request the full ticket certificate in the initial transmission.
        // Subsequent certificate distribution/cache behavior is a separate
        // interoperability concern and must be validated independently.
        signHeaderPolicy->request_certificate();

        signer =
            std::make_unique<
                vanetza::security::v3::StraightSignService>(
                    *certificateProvider,
                    *backend,
                    *signHeaderPolicy,
                    certificateValidator);
    }
};

SpatemV3SignService::SpatemV3SignService(
    vanetza::ManualRuntime& runtime,
    vanetza::PositionProvider& position,
    std::uint32_t stationId,
    const std::string& pkiDirectory)
    : m_impl(std::make_unique<Impl>(
          runtime, position, stationId, pkiDirectory))
{
}

SpatemV3SignService::~SpatemV3SignService() = default;

vanetza::security::SignConfirm
SpatemV3SignService::sign(
    vanetza::security::SignRequest&& request)
{
    if (request.its_aid != kSpatemItsAid)
    {
        return vanetza::security::SignConfirm::failure(
            vanetza::security::SignConfirmError::No_Certificate);
    }

    // StraightSignService validates the configured chain and the ticket's
    // permission for SPATEM AID 137 before producing the signed message.
    return m_impl->signer->sign(std::move(request));
}

} // namespace ns3
