#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_loader.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_crl_verifier.h"

#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/security/backend_openssl.hpp>
#include <vanetza/security/v3/basic_elements.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/date_time/posix_time/posix_time.hpp>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace v3 = vanetza::security::v3;
namespace sec = vanetza::security;

namespace
{

constexpr std::int64_t kRequiredRemainingSeconds = 660;

void
Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void
ValidateDomain(
    const std::string& label,
    const fs::path& rootPath,
    const fs::path& aaPath,
    const fs::path& crlDirectory,
    vanetza::ManualRuntime& runtime,
    vanetza::StoredPositionProvider& position,
    sec::BackendOpenSsl& backend)
{
    const auto root = v3::load_certificate_from_file(rootPath.string());
    const auto aa = v3::load_certificate_from_file(aaPath.string());

    const auto rootHash = root.calculate_digest();
    Require(
        static_cast<bool>(rootHash),
        label + "_ROOT_DIGEST_UNAVAILABLE");

    ns3::V2xV3CrlVerifier verifier(
        runtime,
        position,
        backend,
        root,
        aa);

    const auto nowTime32 =
        v3::convert_time32(runtime.now());

    const auto snapshot =
        ns3::V2xV3CrlLoader::LoadSnapshot(
            crlDirectory,
            label,
            *rootHash,
            verifier.verifier(),
            runtime.now());

    Require(
        static_cast<bool>(snapshot.lookup),
        label + "_CRL_LOOKUP_MISSING");

    const auto nextUpdate =
        static_cast<std::int64_t>(snapshot.nextUpdate);

    const auto currentTime =
        static_cast<std::int64_t>(nowTime32);

    const auto remainingSeconds = nextUpdate - currentTime;

    Require(
        remainingSeconds > 0,
        label + "_CRL_EXPIRED");

    std::cout
        << label << "_CRL_SIGNATURE_CHAIN=PASS\n"
        << label << "_CRL_THIS_UPDATE=PASS\n"
        << label << "_CRL_NEXT_UPDATE=PASS\n"
        << label << "_CRL_NEXT_UPDATE_TIME32=" << nextUpdate << '\n'
        << label << "_CRL_SECONDS_REMAINING="
        << remainingSeconds << '\n';

    Require(
        remainingSeconds >= kRequiredRemainingSeconds,
        label + "_CRL_VALIDITY_TOO_SHORT");

    std::cout
        << label << "_CRL_VALID_FOR_600_SECONDS=PASS\n";
}

} // namespace

int
main(int argc, char** argv)
{
    if (argc != 7)
    {
        std::cerr
            << "Usage: test_v3_crl_external_runtime "
            << "vehicle-root.cert vehicle-aa.cert vehicle-crl-dir "
            << "spatem-root.cert spatem-aa.cert spatem-crl-dir\n";
        return 2;
    }

    try
    {
        const auto utcNow =
            boost::posix_time::microsec_clock::universal_time();

        const auto itsNow = vanetza::Clock::at(utcNow);
        vanetza::ManualRuntime runtime{itsNow};

        vanetza::PositionFix fix{};
        fix.timestamp = itsNow;
        fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
        fix.confidence.semi_major =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.semi_minor =
            vanetza::units::Length::from_value(1.0);
        fix.confidence.orientation =
            vanetza::units::TrueNorth::from_value(0.0);

        vanetza::StoredPositionProvider position;
        position.position_fix(fix);

        sec::BackendOpenSsl backend;

        std::cout << "CRL_EXTERNAL_VALIDATION_UTC="
                  << boost::posix_time::to_iso_extended_string(utcNow)
                  << "Z\n";

        ValidateDomain(
            "VEHICLE",
            argv[1],
            argv[2],
            argv[3],
            runtime,
            position,
            backend);

        ValidateDomain(
            "SPATEM",
            argv[4],
            argv[5],
            argv[6],
            runtime,
            position,
            backend);

        std::cout << "EXTERNAL_CRL_RUNTIME_ACCEPTANCE=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "EXTERNAL_CRL_RUNTIME_ACCEPTANCE=FAIL ERROR="
            << error.what() << '\n';
        return 1;
    }
}
