#include "vanetza_integration/wrappers/vanetza/security/denm_v3_verify_service.h"
#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"

#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/verify_service.hpp>

#include <cstdint>
#include <iostream>
#include <string>
#include <utility>

namespace
{

bool
CheckUnavailableProfile(
    ns3::DenmV3VerifyService& verifier,
    vanetza::ItsAid aid)
{
    using namespace vanetza::security;

    auto message = v3::SecuredMessage::with_signed_data();
    message.set_its_aid(aid);

    SecuredMessage envelope{std::move(message)};
    SecuredMessageView view{envelope};
    VerifyRequest request{view};

    ns3::PacketContext context{};

    const auto confirm = [&]() {
        ns3::RxBridgeContext::Scope scope(&context);
        return verifier.verify(request);
    }();

    const auto expectedReport =
        VerificationReport::Configuration_Problem;

    const auto expectedNumericReport =
        static_cast<std::uint32_t>(expectedReport);

    const bool reportCorrect =
        confirm.report == expectedReport;

    const bool aidCorrect =
        confirm.its_aid == aid;

    const bool contextCorrect =
        context.verificationPerformed &&
        !context.verificationSucceeded &&
        context.verificationReport == expectedNumericReport &&
        context.verifiedItsAid == static_cast<std::uint32_t>(aid);

    const bool success =
        reportCorrect && aidCorrect && contextCorrect;

    std::cout
        << "AID=" << aid
        << " REPORT="
        << (reportCorrect ? "CONFIGURATION_PROBLEM" : "UNEXPECTED")
        << " AID_MATCH=" << (aidCorrect ? 1 : 0)
        << " CONTEXT_PERFORMED="
        << (context.verificationPerformed ? 1 : 0)
        << " CONTEXT_SUCCESS="
        << (context.verificationSucceeded ? 1 : 0)
        << " CONTEXT_REPORT="
        << context.verificationReport
        << " CONTEXT_AID="
        << context.verifiedItsAid
        << " RESULT=" << (success ? "PASS" : "FAIL")
        << '\n';

    return success;
}


bool
CheckStaleVerificationStateCleared(
    ns3::DenmV3VerifyService& verifier,
    vanetza::ItsAid aid,
    const char* label)
{
    using namespace vanetza::security;

    auto message = v3::SecuredMessage::with_signed_data();
    message.set_its_aid(aid);

    SecuredMessage envelope{std::move(message)};
    SecuredMessageView view{envelope};
    VerifyRequest request{view};

    ns3::PacketContext context{};
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verificationReport = 0;
    context.verifiedItsAid = 140;
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    context.verifiedSsp = {3, 0xC0, 0, 0, 0, 0, 0};

    const auto confirm = [&]() {
        ns3::RxBridgeContext::Scope scope(&context);
        return verifier.verify(request);
    }();

    const bool failureReported =
        confirm.report == VerificationReport::Configuration_Problem &&
        confirm.its_aid == aid &&
        context.verificationPerformed &&
        !context.verificationSucceeded;

    const bool sspCleared = context.verifiedSsp.empty();
    const bool certificateCleared =
        context.verifiedCertificateIdHex.empty();

    const std::string prefix{label};

    const auto report = [](const std::string& name, bool passed) {
        std::cout << (passed ? "PASS " : "FAIL ")
                  << name << '\n';
    };

    report(prefix + "_FAILURE_REPORTED", failureReported);
    report(prefix + "_STALE_SSP_CLEARED", sspCleared);
    report(prefix + "_STALE_CERTIFICATE_CLEARED", certificateCleared);

    return failureReported && sspCleared && certificateCleared;
}

} // namespace

int
main()
{
    vanetza::ManualRuntime runtime;
    vanetza::StoredPositionProvider position;

    // Direct construction intentionally has no vehicle PKI directory.
    ns3::DenmV3VerifyService verifier(
        runtime,
        position,
        "",
        "",
        ns3::DenmV3VerifyProfile::Vehicle);

    const bool cam = CheckUnavailableProfile(verifier, 36);
    const bool denm = CheckUnavailableProfile(verifier, 37);
    const bool vam = CheckUnavailableProfile(verifier, 638);

    if (!cam || !denm || !vam)
    {
        std::cerr << "DENM_V3_VERIFY_NO_PKI=FAIL\n";
        return 1;
    }

    std::cout << "DENM_V3_VERIFY_NO_PKI=PASS\n";

    // SREM must not retain authenticated permissions or certificate
    // identity from an earlier packet when the current verification fails.
    ns3::DenmV3VerifyService sremVerifier(
        runtime,
        position,
        "",
        "",
        ns3::DenmV3VerifyProfile::Srem);

    const bool sremNoPki = CheckStaleVerificationStateCleared(
        sremVerifier, 140, "SREM_NO_PKI");

    const bool sremWrongAid = CheckStaleVerificationStateCleared(
        sremVerifier, 37, "SREM_WRONG_AID");

    if (!sremNoPki || !sremWrongAid)
    {
        std::cout << "SREM_V3_VERIFY_CONTEXT_RESET=FAIL\n";
        return 1;
    }

    std::cout << "SREM_V3_VERIFY_CONTEXT_RESET=PASS\n";
    return 0;
}
