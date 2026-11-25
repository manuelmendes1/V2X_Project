#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/certificate_cache.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/persistence.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/units/angle.hpp>

#include "vanetza_integration/context/its_time/its_start_time_parser.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

using Bytes = std::vector<std::uint8_t>;
using vanetza::security::VerificationReport;

const char* ReportName(VerificationReport report)
{
    switch (report)
    {
    case VerificationReport::Success:
        return "Success";
    case VerificationReport::False_Signature:
        return "False_Signature";
    case VerificationReport::Invalid_Certificate:
        return "Invalid_Certificate";
    case VerificationReport::Revoked_Certificate:
        return "Revoked_Certificate";
    case VerificationReport::Inconsistent_Chain:
        return "Inconsistent_Chain";
    case VerificationReport::Invalid_Timestamp:
        return "Invalid_Timestamp";
    case VerificationReport::Duplicate_Message:
        return "Duplicate_Message";
    case VerificationReport::Invalid_Mobility_Data:
        return "Invalid_Mobility_Data";
    case VerificationReport::Unsigned_Message:
        return "Unsigned_Message";
    case VerificationReport::Signer_Certificate_Not_Found:
        return "Signer_Certificate_Not_Found";
    case VerificationReport::Unsupported_Signer_Identifier_Type:
        return "Unsupported_Signer_Identifier_Type";
    case VerificationReport::Incompatible_Protocol:
        return "Incompatible_Protocol";
    case VerificationReport::Configuration_Problem:
        return "Configuration_Problem";
    }
    return "Unknown";
}

Bytes ReadFile(const std::string& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("cannot open frame file");
    }

    const std::vector<char> raw{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    };

    return Bytes(raw.begin(), raw.end());
}

vanetza::security::v3::SecuredMessage
DecodeFrame(const Bytes& frame)
{
    constexpr std::size_t basicHeaderSize = 4;

    if (frame.size() <= basicHeaderSize)
    {
        throw std::runtime_error("frame too short");
    }

    if (frame[0] != 0x12 ||
        frame[1] != 0x00 ||
        frame[2] != 0x1a ||
        frame[3] != 0x01)
    {
        throw std::runtime_error("unexpected GeoNetworking Basic Header");
    }

    const std::string serialized(
        reinterpret_cast<const char*>(frame.data() + basicHeaderSize),
        frame.size() - basicHeaderSize);

    std::istringstream stream(
        serialized,
        std::ios::in | std::ios::binary);

    vanetza::InputArchive archive(stream);
    vanetza::security::v3::SecuredMessage message;

    const std::size_t consumed =
        vanetza::security::v3::deserialize(archive, message);

    if (consumed == 0 || !archive.is_good())
    {
        throw std::runtime_error("V3 OER deserialization failed");
    }

    if (archive.remaining_bytes() != 0)
    {
        throw std::runtime_error("trailing bytes after V3 SecuredMessage");
    }

    if (consumed != frame.size() - basicHeaderSize)
    {
        throw std::runtime_error("consumed length differs from SecuredMessage length");
    }

    return message;
}

struct VerificationEnvironment
{
    vanetza::Clock::time_point itsStart;
    vanetza::ManualRuntime runtime;
    vanetza::StoredPositionProvider position;

    std::unique_ptr<vanetza::security::Backend> backend;
    vanetza::security::v3::CertificateCache certificateCache;
    vanetza::security::v3::TrustStore trustStore;
    vanetza::security::v3::IssuerMemoryLookup issuerLookup;
    vanetza::security::v3::DefaultLocationChecker locationChecker;
    vanetza::security::v3::DefaultCertificateValidator certificateValidator;
    std::unique_ptr<vanetza::security::StraightVerifyService> verifier;

    explicit VerificationEnvironment(const std::string& pkiDirectory)
        : itsStart(ParseStartTime()),
          runtime(itsStart)
    {
        const auto root =
            vanetza::security::v3::load_certificate_from_file(
                pkiDirectory + "/spatem-root.cert");

        const auto aa =
            vanetza::security::v3::load_certificate_from_file(
                pkiDirectory + "/spatem-aa.cert");

        if (!issuerLookup.insert(aa) || !issuerLookup.insert(root))
        {
            throw std::runtime_error("failed to load SPATEM issuer chain");
        }

        trustStore.insert(root);

        backend = vanetza::security::create_backend("default");
        if (!backend)
        {
            throw std::runtime_error("Vanetza default security backend unavailable");
        }

        certificateValidator.use_runtime(&runtime);
        certificateValidator.use_position_provider(&position);
        certificateValidator.use_location_checker(&locationChecker);
        certificateValidator.use_issuer_lookup(&issuerLookup);
        certificateValidator.use_trust_store(&trustStore);

        verifier =
            std::make_unique<vanetza::security::StraightVerifyService>(
                runtime,
                *backend,
                position);

        verifier->use_certificate_cache(&certificateCache);
        verifier->use_certificate_validator(&certificateValidator);

        // First SPATEM frame was generated at SIM_TIME=1.300000s.
        runtime.trigger(
            itsStart + std::chrono::microseconds(1'300'000));

        vanetza::PositionFix fix{};
        fix.timestamp = runtime.now();
        fix.latitude = vanetza::units::GeoAngle::from_value(41.4);
        fix.longitude = vanetza::units::GeoAngle::from_value(-8.6);
        fix.confidence = vanetza::PositionConfidence();
        position.position_fix(fix);

        std::cout
            << "RUNTIME_TIME_ADVANCE_US=1300000\n"
            << "POSITION_FIX=41.4,-8.6\n"
            << "TRUST_ANCHOR=spatem-root.cert\n"
            << "ISSUER_CERTIFICATE=spatem-aa.cert\n"
            << "BACKEND_CREATED=YES\n";
    }

private:
    static vanetza::Clock::time_point ParseStartTime()
    {
        vanetza::Clock::time_point output;
        std::string error;

        if (!ItsStartTimeParser::ParseUtc(
                "2026-11-25T09:26:03",
                output,
                error))
        {
            throw std::runtime_error(
                "ITS start time parse failed: " + error);
        }

        return output;
    }
};

} // namespace

int main(int argc, char** argv)
{
    try
    {
        if (argc != 3)
        {
            std::cerr << "usage: verifier <pki-runtime-dir> <frame.bin>\n";
            return 2;
        }

        const std::string pkiDirectory = argv[1];
        const std::string framePath = argv[2];

        auto frame = ReadFile(framePath);

        std::cout
            << "FRAME_SIZE=" << frame.size() << '\n'
            << "BASIC_HEADER="
            << std::hex
            << static_cast<unsigned>(frame[0]) << ' '
            << static_cast<unsigned>(frame[1]) << ' '
            << static_cast<unsigned>(frame[2]) << ' '
            << static_cast<unsigned>(frame[3])
            << std::dec << '\n';

        VerificationEnvironment environment(pkiDirectory);

        auto original = DecodeFrame(frame);
        const auto originalAid = original.its_aid();

        std::cout
            << "OER_DESERIALIZATION=PASS\n"
            << "SECURED_MESSAGE_BYTES=" << (frame.size() - 4) << '\n'
            << "ORIGINAL_ITS_AID=" << originalAid << '\n';

        const auto originalConfirm =
            environment.verifier->verify(original);

        std::cout
            << "ORIGINAL_VERIFY_REPORT="
            << ReportName(originalConfirm.report) << '\n'
            << "ORIGINAL_VERIFY_REPORT_CODE="
            << static_cast<unsigned>(originalConfirm.report) << '\n';

        // Mutate one bit in the final encoded octet. OER must still decode;
        // the verifier must then reject the cryptographic signature.
        Bytes tamperedFrame = frame;
        tamperedFrame.back() ^= 0x01;

        auto tampered = DecodeFrame(tamperedFrame);
        const auto tamperedConfirm =
            environment.verifier->verify(tampered);

        std::cout
            << "TAMPERED_OER_DESERIALIZATION=PASS\n"
            << "TAMPERED_VERIFY_REPORT="
            << ReportName(tamperedConfirm.report) << '\n'
            << "TAMPERED_VERIFY_REPORT_CODE="
            << static_cast<unsigned>(tamperedConfirm.report) << '\n';

        const bool originalPass =
            originalAid == static_cast<vanetza::ItsAid>(137) &&
            originalConfirm.its_aid == static_cast<vanetza::ItsAid>(137) &&
            originalConfirm.report == VerificationReport::Success;

        const bool tamperPass =
            tamperedConfirm.report == VerificationReport::False_Signature;

        std::cout
            << "ORIGINAL_SIGNATURE_ACCEPTED="
            << (originalPass ? "YES" : "NO") << '\n'
            << "TAMPERED_SIGNATURE_REJECTED="
            << (tamperPass ? "YES" : "NO") << '\n';

        if (!originalPass || !tamperPass)
        {
            std::cout << "SPATEM_V3_OFFLINE_CRYPTO_VERIFY=FAIL\n";
            return 1;
        }

        std::cout << "SPATEM_V3_OFFLINE_CRYPTO_VERIFY=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "HARNESS_ERROR=" << error.what() << '\n';
        return 1;
    }
    catch (...)
    {
        std::cerr << "HARNESS_ERROR=unknown exception\n";
        return 1;
    }
}
