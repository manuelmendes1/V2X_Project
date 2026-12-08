#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_sign_service.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_verify_service.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/sign_service.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/verify_service.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <boost/variant/get.hpp>

#include <cstdint>
#include <iostream>
#include <string>
#include <utility>

namespace
{

using vanetza::ItsAid;
using vanetza::security::SecuredMessage;
using vanetza::security::SecuredMessageView;
using vanetza::security::SignConfirm;
using vanetza::security::SignConfirmError;
using vanetza::security::SignRequest;
using vanetza::security::VerificationReport;
using vanetza::security::VerifyConfirm;
using vanetza::security::VerifyRequest;

constexpr ItsAid kSpatemAid = 137;
constexpr ItsAid kCamAid = 36;

SignRequest
MakeSignRequest(ItsAid aid, const std::string& payloadText)
{
    SignRequest request{};
    request.its_aid = aid;
    request.permissions = vanetza::ByteBuffer{0x01, 0x80};

    request.plain_message[vanetza::OsiLayer::Application] =
        vanetza::ByteBuffer(
            payloadText.begin(),
            payloadText.end());
    return request;
}

VerifyConfirm
VerifyEnvelope(
    vanetza::security::VerifyService& verifier,
    const SecuredMessage& envelope,
    ns3::PacketContext& context)
{
    const SecuredMessageView view{envelope};
    const VerifyRequest request{view};

    ns3::RxBridgeContext::Scope scope(&context);
    return verifier.verify(request);
}

bool
CheckVerifyResult(
    const char* label,
    const VerifyConfirm& confirm,
    const ns3::PacketContext& context,
    ItsAid expectedAid,
    VerificationReport expectedReport)
{
    const bool expectedSuccess =
        expectedReport == VerificationReport::Success;

    const bool reportCorrect =
        confirm.report == expectedReport;

    // StraightVerifyService does not guarantee confirm.its_aid on
    // cryptographic failure paths such as False_Signature and
    // Invalid_Certificate. Do not assert an unspecified field there.
    // PacketContext.verifiedItsAid records the AID extracted from the
    // original request and is authoritative for those failure paths.
    // Successful verification and the SPATEM service-level AID guard
    // explicitly populate confirm.its_aid.
    const bool confirmAidIsDefined =
        expectedReport == VerificationReport::Success ||
        expectedReport == VerificationReport::Configuration_Problem;

    const bool aidCorrect =
        !confirmAidIsDefined ||
        confirm.its_aid == expectedAid;

    const bool contextCorrect =
        context.verificationPerformed &&
        context.verificationSucceeded == expectedSuccess &&
        context.verificationReport ==
            static_cast<std::uint32_t>(expectedReport) &&
        context.verifiedItsAid ==
            static_cast<std::uint32_t>(expectedAid);

    const bool success =
        reportCorrect && aidCorrect && contextCorrect;

    std::cout
        << label
        << " AID=" << expectedAid
        << " REPORT=" << static_cast<std::uint32_t>(confirm.report)
        << " EXPECTED_REPORT="
        << static_cast<std::uint32_t>(expectedReport)
        << " CONFIRM_AID=";

    if (confirmAidIsDefined)
    {
        std::cout << confirm.its_aid;
    }
    else
    {
        std::cout << "NOT_ASSERTED";
    }

    std::cout
        << " CONTEXT_PERFORMED="
        << (context.verificationPerformed ? 1 : 0)
        << " CONTEXT_SUCCESS="
        << (context.verificationSucceeded ? 1 : 0)
        << " CONTEXT_REPORT=" << context.verificationReport
        << " CONTEXT_AID=" << context.verifiedItsAid
        << " RESULT=" << (success ? "PASS" : "FAIL")
        << '\n';

    return success;
}

bool
CheckWrongAidSign(const SignConfirm& confirm)
{
    const bool success =
        !confirm.secured_message &&
        confirm.error == SignConfirmError::No_Certificate;

    std::cout
        << "SPATEM_SIGN_WRONG_AID"
        << " ERROR=" << static_cast<unsigned>(confirm.error)
        << " HAS_ENVELOPE=" << (confirm.secured_message ? 1 : 0)
        << " RESULT=" << (success ? "PASS" : "FAIL")
        << '\n';

    return success;
}

} // namespace

int
main(int argc, char** argv)
{
    if (argc != 4)
    {
        std::cerr
            << "Usage: test_spatem_v3_sign_verify_runtime "
            << "<pki-dir> <empty-crl-dir> <revoking-crl-dir>\n";
        return 2;
    }

    try
    {
        const std::string pkiDirectory = argv[1];
        const std::string crlDirectory = argv[2];
        const std::string revokedCrlDirectory = argv[3];

        // Fixed UTC instant inside the validity interval of the existing
        // SPATEM test ticket. Use the same production UTC-to-ITS parser
        // as SpatemRsuRuntime.
        vanetza::Clock::time_point itsStartTime{};
        std::string parseError;

        if (!ItsStartTimeParser::ParseUtc(
                "2026-11-26T14:00:00",
                itsStartTime,
                parseError))
        {
            std::cerr
                << "ITS_TIME_PARSE=FAIL reason="
                << parseError << '\n';
            return 3;
        }

        vanetza::ManualRuntime runtime{itsStartTime};

        // Deterministic synthetic position for this isolated cryptographic
        // test. It is not a claim about a deployed RSU location.
        vanetza::PositionFix fix{};
        fix.timestamp = runtime.now();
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

        if (!static_cast<bool>(fix.confidence))
        {
            std::cerr << "SPATEM_TEST_POSITION=FAIL confidence invalid\n";
            return 4;
        }

        std::cout
            << "SPATEM_TEST_CLOCK=READY"
            << " POSITION=synthetic"
            << " TIMESTAMP_MATCH="
            << (fix.timestamp == runtime.now() ? 1 : 0)
            << '\n';

        // Production signer and the production dispatcher share the same
        // Runtime, PositionProvider and independently configured SPATEM PKI.
        ns3::SpatemV3SignService signer(
            runtime,
            position,
            9001,
            pkiDirectory);

        ns3::SpatemV3VerifyService directSpatemVerifier(
            runtime,
            position,
            pkiDirectory,
            crlDirectory);

        ns3::SpatemV3VerifyService revokedSpatemVerifier(
            runtime,
            position,
            pkiDirectory,
            revokedCrlDirectory);

        ns3::V2xV3VerifyService dispatcher(
            runtime,
            position,
            "",
            pkiDirectory,
            "",
            "",
            "",
            crlDirectory,
            "",
            ""
        );

        bool success = true;

        // The SPATEM signer must refuse an AID outside its profile.
        const auto wrongAidSign =
            signer.sign(MakeSignRequest(kCamAid, "WRONG-AID"));

        success &= CheckWrongAidSign(wrongAidSign);

        // Sign a deterministic application payload using the real V3
        // signer and the existing SPATEM test credentials.
        constexpr const char* kPayload =
            "SPATEM-V3-RUNTIME-HARNESS";

        auto signConfirm =
            signer.sign(MakeSignRequest(kSpatemAid, kPayload));

        if (!signConfirm.secured_message)
        {
            std::cerr
                << "SPATEM_SIGN_VALID=FAIL"
                << " ERROR="
                << static_cast<unsigned>(signConfirm.error)
                << '\n';
            return 5;
        }

        SecuredMessage signedEnvelope{
            *signConfirm.secured_message
        };

        const auto* signedV3 =
            boost::get<vanetza::security::v3::SecuredMessage>(
                &signedEnvelope);

        const bool signedEnvelopeCorrect =
            signedV3 != nullptr &&
            signedV3->protocol_version() == 3 &&
            signedV3->is_signed() &&
            signedV3->its_aid() == kSpatemAid;

        std::cout
            << "SPATEM_SIGN_VALID"
            << " AID=" << vanetza::security::get_its_aid(signedEnvelope)
            << " PROTOCOL_VERSION="
            << (signedV3 != nullptr
                    ? static_cast<unsigned>(signedV3->protocol_version())
                    : 0U)
            << " IS_SIGNED="
            << (signedV3 != nullptr && signedV3->is_signed() ? 1 : 0)
            << " RESULT="
            << (signedEnvelopeCorrect ? "PASS" : "FAIL")
            << '\n';

        success &= signedEnvelopeCorrect;

        if (!signedEnvelopeCorrect)
        {
            std::cerr << "SPATEM_SIGNED_ENVELOPE_INVALID=1\n";
            return 6;
        }

        // Positive cryptographic verification through the common,
        // production V2/V3 dispatcher.
        ns3::PacketContext validContext{};
        const auto validConfirm =
            VerifyEnvelope(
                dispatcher,
                signedEnvelope,
                validContext);

        success &= CheckVerifyResult(
            "SPATEM_VERIFY_VALID",
            validConfirm,
            validContext,
            kSpatemAid,
            VerificationReport::Success);

        // Verify the exact same signed envelope with a separately
        // initialized production verifier whose authenticated CRL revokes
        // the issuing AA. The expected failure is certificate revocation,
        // not signature corruption or an AID policy rejection.
        ns3::PacketContext revokedContext{};
        const auto revokedConfirm =
            VerifyEnvelope(
                revokedSpatemVerifier,
                signedEnvelope,
                revokedContext);

        success &= CheckVerifyResult(
            "SPATEM_VERIFY_REVOKED_AA",
            revokedConfirm,
            revokedContext,
            kSpatemAid,
            VerificationReport::Invalid_Certificate);

        // Tamper only with the application payload. Preserve the original
        // signature and all other security-header fields.
        SecuredMessage tamperedEnvelope{signedEnvelope};

        auto* tamperedV3 =
            boost::get<vanetza::security::v3::SecuredMessage>(
                &tamperedEnvelope);

        if (tamperedV3 == nullptr)
        {
            std::cerr << "SPATEM_TAMPER_SETUP=FAIL no V3 envelope\n";
            return 7;
        }

        const std::string alteredText =
            "SPATEM-V3-RUNTIME-TAMPERED";

        const vanetza::ByteBuffer alteredPayload(
            alteredText.begin(),
            alteredText.end());

        tamperedV3->set_payload(alteredPayload);

        ns3::PacketContext tamperedContext{};
        const auto tamperedConfirm =
            VerifyEnvelope(
                dispatcher,
                tamperedEnvelope,
                tamperedContext);

        success &= CheckVerifyResult(
            "SPATEM_VERIFY_TAMPERED",
            tamperedConfirm,
            tamperedContext,
            kSpatemAid,
            VerificationReport::False_Signature);

        // Change the signed AID and call the SPATEM verifier directly.
        // Its service-level guard must reject the wrong AID before any
        // cryptographic verification attempt.
        SecuredMessage wrongAidEnvelope{signedEnvelope};

        auto* wrongAidV3 =
            boost::get<vanetza::security::v3::SecuredMessage>(
                &wrongAidEnvelope);

        if (wrongAidV3 == nullptr)
        {
            std::cerr << "SPATEM_WRONG_AID_SETUP=FAIL no V3 envelope\n";
            return 8;
        }

        wrongAidV3->set_its_aid(kCamAid);

        ns3::PacketContext wrongAidContext{};
        const auto wrongAidConfirm =
            VerifyEnvelope(
                directSpatemVerifier,
                wrongAidEnvelope,
                wrongAidContext);

        success &= CheckVerifyResult(
            "SPATEM_VERIFY_WRONG_AID",
            wrongAidConfirm,
            wrongAidContext,
            kCamAid,
            VerificationReport::Configuration_Problem);

        if (!success)
        {
            std::cerr << "SPATEM_RUNTIME_CRYPTOGRAPHIC=FAIL\n";
            return 1;
        }

        std::cout << "SPATEM_RUNTIME_CRYPTOGRAPHIC=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "SPATEM_RUNTIME_EXCEPTION="
            << error.what() << '\n';
        return 10;
    }
    catch (...)
    {
        std::cerr << "SPATEM_RUNTIME_EXCEPTION=unknown\n";
        return 11;
    }
}
