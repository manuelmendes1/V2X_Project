#include "vanetza_integration/srem/lifecycle/srem_request_manager.h"

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <iostream>
#include <string>

using namespace ns3;

namespace
{

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}


bool ParseU16(const char* text, std::uint16_t& value)
{
    if (text == nullptr || *text == '\0')
    {
        return false;
    }

    char* end = nullptr;
    const unsigned long parsed = std::strtoul(text, &end, 10);

    if (end == text || *end != '\0' ||
        parsed > std::numeric_limits<std::uint16_t>::max())
    {
        return false;
    }

    value = static_cast<std::uint16_t>(parsed);
    return true;
}

SremRequestCommand MakeCommand()
{
    SremRequestCommand command{};
    command.requestorStationId = 1001;
    command.role = 10;
    command.intent.intersection.region = 1;
    command.intent.intersection.id = 42;
    command.intent.requestType = SremRequestType::PriorityRequest;
    command.intent.inbound = {2};
    command.intent.outbound = SremLaneAccess{10};
    command.intent.durationMs = 8000;
    command.timestamp = {100, 1000};
    return command;
}

bool CreateRequest(
    SremRequestManager& manager,
    SremMessage& message)
{
    const auto decision = manager.Submit(MakeCommand());

    if (decision.action != SremGenerationDecision::Action::Send ||
        !decision.message)
    {
        return false;
    }

    message = *decision.message;
    return true;
}

SremStatusView MakeStatus(
    const SremMessage& message,
    std::uint16_t status)
{
    const auto& package = message.requests->front();

    SremStatusView view{};
    view.region = package.intersection.region;
    view.intersectionId = package.intersection.id;
    view.requesterStationId = message.requestor.stationId;
    view.requestId = package.requestId;
    view.requestSequence = *message.sequenceNumber;
    view.role = message.requestor.role;
    view.inbound = package.inbound;
    view.outbound = package.outbound;
    view.durationMs = package.durationMs;
    view.status = status;
    view.timestamp = message.timestamp;
    view.statusSequence = 1;
    return view;
}

bool TestStatus(
    std::uint16_t status,
    bool expectedMatched,
    bool expectedTerminal,
    const std::string& expectedReason,
    const char* label)
{
    SremRequestManager manager;
    SremMessage message{};

    if (!CreateRequest(manager, message))
    {
        return Check(false, "STATUS_TEST_REQUEST_CREATION");
    }

    const auto view = MakeStatus(message, status);
    const auto result = manager.OnStatus(view);

    return Check(
        result.matched == expectedMatched &&
        result.terminal == expectedTerminal &&
        result.reason == expectedReason,
        label);
}

bool TestStatusSemantics(
    std::uint16_t processingStatus,
    std::uint16_t grantedStatus,
    std::uint16_t rejectedStatus)
{
    bool passed = true;

    passed = TestStatus(
        1, true, false, "requested",
        "SSEM_REQUESTED_REMAINS_PENDING") && passed;

    passed = TestStatus(
        processingStatus, true, false, "processing",
        "SSEM_PROCESSING_IS_NOT_GRANTED") && passed;

    passed = TestStatus(
        3, true, false, "watch_other_traffic",
        "SSEM_WATCH_OTHER_TRAFFIC_REMAINS_PENDING") && passed;

    passed = TestStatus(
        grantedStatus, true, false, "granted",
        "SSEM_GRANTED_IS_ACCEPTED") && passed;

    passed = TestStatus(
        rejectedStatus, true, true, "rejected",
        "SSEM_REJECTED_IS_TERMINAL") && passed;

    passed = TestStatus(
        6, true, true, "max_presence",
        "SSEM_MAX_PRESENCE_IS_TERMINAL") && passed;

    passed = TestStatus(
        7, true, true, "reservice_locked",
        "SSEM_RESERVICE_LOCKED_IS_TERMINAL") && passed;

    return passed;
}

bool TestCorrelationIdentity()
{
    SremRequestManager manager;
    SremMessage message{};

    if (!CreateRequest(manager, message))
    {
        return Check(false, "IDENTITY_TEST_REQUEST_CREATION");
    }

    bool passed = true;

    auto view = MakeStatus(message, 2);
    view.requesterStationId++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OTHER_REQUESTOR_MUST_NOT_MATCH") && passed;

    view = MakeStatus(message, 2);
    view.region = 2;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OTHER_REGION_MUST_NOT_MATCH") && passed;

    view = MakeStatus(message, 2);
    view.intersectionId++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OTHER_INTERSECTION_MUST_NOT_MATCH") && passed;

    view = MakeStatus(message, 2);
    view.requestId++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OTHER_REQUEST_ID_MUST_NOT_MATCH") && passed;

    view = MakeStatus(message, 2);
    view.requestSequence++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OTHER_REQUEST_SEQUENCE_MUST_NOT_MATCH") && passed;

    return passed;
}

bool TestCoherence()
{
    SremRequestManager manager;
    SremMessage message{};

    if (!CreateRequest(manager, message))
    {
        return Check(false, "COHERENCE_TEST_REQUEST_CREATION");
    }

    bool passed = true;

    auto view = MakeStatus(message, 2);
    view.role = static_cast<std::uint16_t>(*view.role + 1U);
    passed = Check(
        !manager.OnStatus(view).matched,
        "ROLE_MISMATCH_MUST_BE_REJECTED") && passed;

    view = MakeStatus(message, 2);
    view.inbound.lane++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "INBOUND_LANE_MISMATCH_MUST_BE_REJECTED") && passed;

    view = MakeStatus(message, 2);
    view.outbound->lane++;
    passed = Check(
        !manager.OnStatus(view).matched,
        "OUTBOUND_LANE_MISMATCH_MUST_BE_REJECTED") && passed;

    return passed;
}

bool TestDurationCoherence(
    std::uint16_t grantedStatus,
    std::uint16_t grantedDurationMs)
{
    bool passed = true;

    {
        SremRequestManager manager;
        SremMessage message{};

        if (!CreateRequest(manager, message))
        {
            return Check(false, "SHORTER_DURATION_REQUEST_CREATION");
        }

        const auto requestedDuration =
            message.requests->front().durationMs;

        if (!requestedDuration.has_value() ||
            grantedDurationMs >= *requestedDuration)
        {
            return Check(
                false,
                "FIXTURE_GRANTED_DURATION_MUST_BE_SHORTER");
        }

        auto view = MakeStatus(message, grantedStatus);
        view.durationMs = grantedDurationMs;

        const auto result = manager.OnStatus(view);

        passed = Check(
            result.matched &&
            !result.terminal &&
            result.reason == "granted",
            "SHORTER_GRANTED_DURATION_ACCEPTED") && passed;
    }

    {
        SremRequestManager manager;
        SremMessage message{};

        if (!CreateRequest(manager, message))
        {
            return Check(false, "LONGER_DURATION_REQUEST_CREATION");
        }

        const auto requestedDuration =
            message.requests->front().durationMs;

        if (!requestedDuration.has_value())
        {
            return Check(false, "REQUESTED_DURATION_MUST_EXIST");
        }

        const std::uint32_t excessiveDuration =
            static_cast<std::uint32_t>(*requestedDuration) + 1000U;

        if (excessiveDuration >
            std::numeric_limits<std::uint16_t>::max())
        {
            return Check(false, "EXCESSIVE_DURATION_OUT_OF_RANGE");
        }

        auto view = MakeStatus(message, grantedStatus);
        view.durationMs =
            static_cast<std::uint16_t>(excessiveDuration);

        const auto result = manager.OnStatus(view);

        passed = Check(
            !result.matched &&
            !result.terminal &&
            result.reason == "response_duration_exceeds_requested",
            "LONGER_GRANTED_DURATION_REJECTED") && passed;
    }

    return passed;
}

bool TestUnsupportedStatus()
{
    bool passed = true;

    passed = TestStatus(
        0, false, false, "unknown_status",
        "SSEM_UNKNOWN_STATUS_REJECTED") && passed;

    passed = TestStatus(
        8, false, false, "unsupported_ssem_status",
        "SSEM_EXTENSION_STATUS_REJECTED") && passed;

    return passed;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc != 5)
    {
        std::cout << "SREM_SSEM_CORRELATION=INVALID_ARGS\n";
        return 2;
    }

    std::uint16_t processingStatus = 0;
    std::uint16_t grantedStatus = 0;
    std::uint16_t rejectedStatus = 0;
    std::uint16_t grantedDurationMs = 0;

    if (!ParseU16(argv[1], processingStatus) ||
        !ParseU16(argv[2], grantedStatus) ||
        !ParseU16(argv[3], rejectedStatus) ||
        !ParseU16(argv[4], grantedDurationMs))
    {
        std::cout << "SREM_SSEM_CORRELATION=INVALID_ARGS\n";
        return 2;
    }

    bool passed = true;

    passed = TestStatusSemantics(
        processingStatus, grantedStatus, rejectedStatus) && passed;
    passed = TestCorrelationIdentity() && passed;
    passed = TestCoherence() && passed;
    passed = TestDurationCoherence(
        grantedStatus, grantedDurationMs) && passed;
    passed = TestUnsupportedStatus() && passed;

    if (!passed)
    {
        std::cout << "SREM_SSEM_CORRELATION=FAIL\n";
        return 1;
    }

    std::cout << "SREM_SSEM_CORRELATION=PASS\n";
    return 0;
}
