#include "vanetza_integration/context/rx_bridge/rx_bridge_context.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_security_profile.h"
#include "vanetza_integration/wrappers/vanetza/security/v2x_v3_verify_service.h"

#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/v2/int_x.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/verify_service.hpp>

#include <cstdint>
#include <iostream>
#include <string>
#include <utility>

namespace
{

using vanetza::ItsAid;
using vanetza::security::SecuredMessage;
using vanetza::security::SecuredMessageView;
using vanetza::security::VerificationReport;
using vanetza::security::VerifyConfirm;
using vanetza::security::VerifyRequest;

bool
CheckContext(
    const ns3::PacketContext& context,
    ItsAid aid,
    VerificationReport expected)
{
    return context.verificationPerformed &&
           !context.verificationSucceeded &&
           context.verificationReport ==
               static_cast<std::uint32_t>(expected) &&
           context.verifiedItsAid ==
               static_cast<std::uint32_t>(aid);
}

bool
CheckResult(
    const std::string& label,
    const VerifyConfirm& confirm,
    const ns3::PacketContext& context,
    ItsAid aid,
    VerificationReport expected)
{
    const bool reportCorrect = confirm.report == expected;
    const bool aidCorrect = confirm.its_aid == aid;
    const bool contextCorrect = CheckContext(context, aid, expected);

    const bool success =
        reportCorrect && aidCorrect && contextCorrect;

    std::cout
        << label
        << " AID=" << aid
        << " REPORT="
        << static_cast<std::uint32_t>(confirm.report)
        << " EXPECTED_REPORT="
        << static_cast<std::uint32_t>(expected)
        << " CONFIRM_AID=" << confirm.its_aid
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
CheckV2(
    ns3::V2xV3VerifyService& dispatcher,
    ItsAid aid,
    VerificationReport expected,
    const std::string& label)
{
    using namespace vanetza::security;

    v2::SecuredMessage message;
    message.header_fields.emplace_back(
        v2::IntX{static_cast<std::uintmax_t>(aid)});

    SecuredMessage envelope{std::move(message)};
    SecuredMessageView view{envelope};
    VerifyRequest request{view};

    ns3::PacketContext context{};

    const VerifyConfirm confirm = [&]() {
        ns3::RxBridgeContext::Scope scope(&context);
        return dispatcher.verify(request);
    }();

    return CheckResult(label, confirm, context, aid, expected);
}

bool
CheckV3(
    ns3::V2xV3VerifyService& dispatcher,
    ItsAid aid,
    VerificationReport expected,
    const std::string& label)
{
    using namespace vanetza::security;

    auto message = v3::SecuredMessage::with_signed_data();
    message.set_its_aid(aid);

    SecuredMessage envelope{std::move(message)};
    SecuredMessageView view{envelope};
    VerifyRequest request{view};

    ns3::PacketContext context{};

    const VerifyConfirm confirm = [&]() {
        ns3::RxBridgeContext::Scope scope(&context);
        return dispatcher.verify(request);
    }();

    return CheckResult(label, confirm, context, aid, expected);
}

bool
CheckProfile(
    std::uint32_t aid,
    ns3::V2xV3SecurityProfile expected,
    const char* label)
{
    const auto actual =
        ns3::ClassifyV2xV3SecurityProfile(aid);

    const bool success = actual == expected;

    std::cout
        << "PROFILE_" << label
        << " AID=" << aid
        << " RESULT=" << (success ? "PASS" : "FAIL")
        << '\n';

    return success;
}

} // namespace

int
main()
{
    using namespace vanetza::security;
    using ns3::V2xV3SecurityProfile;

    vanetza::ManualRuntime runtime;
    vanetza::StoredPositionProvider position;

    // All profile directories are intentionally empty. The production
    // dispatcher must reject every V3 profile without silently downgrading.
    ns3::V2xV3VerifyService dispatcher(
        runtime,
        position,
        "",
        "",
        "",
        "",
        "",
        "",
        "",
        ""
    );

    bool success = true;

    // The version gate must reject V2 before profile dispatch.
    success &= CheckV2(
        dispatcher,
        36,
        VerificationReport::Incompatible_Protocol,
        "V2_CAM");

    success &= CheckV2(
        dispatcher,
        638,
        VerificationReport::Incompatible_Protocol,
        "V2_VAM");

    // Every supported V3 profile is unavailable because its PKI is absent.
    // The dispatcher must report Configuration_Problem, not success.
    success &= CheckV3(
        dispatcher,
        36,
        VerificationReport::Configuration_Problem,
        "V3_CAM_NO_PKI");

    success &= CheckV3(
        dispatcher,
        37,
        VerificationReport::Configuration_Problem,
        "V3_DENM_NO_PKI");

    success &= CheckV3(
        dispatcher,
        137,
        VerificationReport::Configuration_Problem,
        "V3_SPATEM_NO_PKI");

    success &= CheckV3(
        dispatcher,
        639,
        VerificationReport::Configuration_Problem,
        "V3_CPM_NO_PKI");

    // VAM is a configured profile but has no verifier in this test, so it
    // must fail closed with a configuration problem instead of being routed
    // through another AID's verifier.
    success &= CheckV3(
        dispatcher,
        638,
        VerificationReport::Configuration_Problem,
        "V3_VAM_NO_PKI");

    success &= CheckV3(
        dispatcher,
        999,
        VerificationReport::Configuration_Problem,
        "V3_UNKNOWN_UNSUPPORTED");

    success &= CheckProfile(
        36, V2xV3SecurityProfile::VehicleCamDenm, "CAM");

    success &= CheckProfile(
        37, V2xV3SecurityProfile::VehicleCamDenm, "DENM");

    success &= CheckProfile(
        137, V2xV3SecurityProfile::SpatemRsu, "SPATEM");

    success &= CheckProfile(
        639, V2xV3SecurityProfile::CpmRsu, "CPM");

    success &= CheckProfile(
        638, V2xV3SecurityProfile::VamVru, "VAM");

    success &= CheckProfile(
        999, V2xV3SecurityProfile::Unsupported, "UNKNOWN");

    if (!success)
    {
        std::cerr << "V2X_V3_VERIFY_DISPATCH_RUNTIME=FAIL\n";
        return 1;
    }

    std::cout << "V2X_V3_VERIFY_DISPATCH_RUNTIME=PASS\n";
    return 0;
}
