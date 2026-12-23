#include "vanetza_integration/ssem/consistency/ssem_spatem_consistency.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

void Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';

    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }
}

ns3::SremMessage MakeRequest()
{
    ns3::SremMessage request{};
    request.timestamp = {10000, 30000};
    request.sequenceNumber = 5;
    request.requestor.stationId = 4711;
    request.requestor.role = 10;

    ns3::SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = 7;
    package.requestType = ns3::SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = ns3::SremLaneAccess{10};
    package.estimatedArrival = ns3::SremUtcTime{10010, 5000};
    package.durationMs = 8000;

    request.requests = std::vector<ns3::SremRequestPackage>{package};
    return request;
}

ns3::SremRequestPackage MakeRequestPackage(std::uint8_t requestId)
{
    ns3::SremRequestPackage package{};
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = requestId;
    package.requestType = ns3::SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = ns3::SremLaneAccess{10};
    package.durationMs = 8000;
    return package;
}

ns3::SsemStatusPackage MakeResponsePackage(
    const ns3::SremMessage& request,
    const ns3::SremRequestPackage& requestPackage,
    ns3::SsemResponseStatus status = ns3::SsemResponseStatus::Granted)
{
    ns3::SsemStatusPackage package{};

    ns3::SsemRequester requester{};
    requester.stationId = request.requestor.stationId;
    requester.requestId = requestPackage.requestId;
    requester.sequenceNumber =
        static_cast<std::uint8_t>(*request.sequenceNumber);
    requester.role = request.requestor.role;
    package.requester = requester;

    package.inbound.lane = requestPackage.inbound.lane;
    if (requestPackage.outbound)
    {
        package.outbound =
            ns3::SsemLaneAccess{requestPackage.outbound->lane};
    }
    if (requestPackage.durationMs)
    {
        package.durationMs =
            static_cast<std::uint16_t>(*requestPackage.durationMs - 3000U);
    }
    package.status = status;
    return package;
}

ns3::SsemMessage MakeResponse(
    const ns3::SremMessage& request,
    const ns3::SremRequestPackage& requestPackage,
    ns3::SsemResponseStatus status = ns3::SsemResponseStatus::Granted)
{
    ns3::SsemMessage response{};
    response.stationId = 9002;
    response.timestamp = {10000, 30000};
    response.sequenceNumber = 1;

    ns3::SsemStatus ssemStatus{};
    ssemStatus.sequenceNumber = 1;
    ssemStatus.intersection.region =
        requestPackage.intersection.region;
    ssemStatus.intersection.id = requestPackage.intersection.id;
    ssemStatus.packages.push_back(
        MakeResponsePackage(request, requestPackage, status));

    response.statuses.push_back(ssemStatus);
    return response;
}

ns3::SremMessage MakeCancellation(
    const ns3::SremMessage& request,
    const ns3::SremRequestPackage& requestPackage)
{
    ns3::SremMessage cancellation = request;
    cancellation.sequenceNumber = static_cast<std::uint8_t>(
        (*request.sequenceNumber + 1U) & 0x7FU);

    ns3::SremRequestPackage package = requestPackage;
    package.requestType = ns3::SremRequestType::PriorityCancellation;
    cancellation.requests =
        std::vector<ns3::SremRequestPackage>{package};
    return cancellation;
}

bool RemainingStatusesStayInEnum(const ns3::SsemMessage& response)
{
    for (const auto& status : response.statuses)
    {
        for (const auto& package : status.packages)
        {
            const auto value =
                static_cast<std::uint8_t>(package.status);
            if (value > 7)
            {
                return false;
            }
        }
    }

    return true;
}

void TestStatusSemantics()
{
    const auto request = MakeRequest();
    const auto& package = request.requests->front();

    struct Expected
    {
        ns3::SsemResponseStatus status;
        bool matched;
        bool terminal;
        const char* reason;
        const char* label;
    };

    const Expected cases[] = {
        {ns3::SsemResponseStatus::Requested,
         true, false, "requested", "SSEM_REQUESTED_ACCEPTED"},
        {ns3::SsemResponseStatus::Processing,
         true, false, "processing", "SSEM_PROCESSING_ACCEPTED"},
        {ns3::SsemResponseStatus::WatchOtherTraffic,
         true, false, "watch_other_traffic",
         "SSEM_WATCH_OTHER_TRAFFIC_ACCEPTED"},
        {ns3::SsemResponseStatus::Granted,
         true, false, "granted", "SSEM_GRANTED_ACCEPTED"},
        {ns3::SsemResponseStatus::Rejected,
         true, true, "rejected", "SSEM_REJECTED_TERMINAL"},
        {ns3::SsemResponseStatus::MaxPresence,
         true, true, "max_presence", "SSEM_MAX_PRESENCE_TERMINAL"},
        {ns3::SsemResponseStatus::ReserviceLocked,
         true, true, "reservice_locked",
         "SSEM_RESERVICE_LOCKED_TERMINAL"},
        {ns3::SsemResponseStatus::Unknown,
         false, false, "unknown_status", "SSEM_UNKNOWN_STATUS_REJECTED"},
        {static_cast<ns3::SsemResponseStatus>(8),
         false, false, "unsupported_ssem_status",
         "SSEM_EXTENSION_STATUS_REJECTED"},
    };

    for (const auto& expected : cases)
    {
        const auto response = MakeResponse(
            request, package, expected.status);
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);

        Check(
            expected.label,
            result.matched == expected.matched &&
            result.terminal == expected.terminal &&
            result.reason == expected.reason);
    }

    const auto processing = ns3::SsemCorrelation::Evaluate(
        request,
        package,
        MakeResponse(
            request,
            package,
            ns3::SsemResponseStatus::Processing));

    Check(
        "SSEM_PROCESSING_IS_NOT_GRANTED",
        processing.matched &&
        processing.reason != "granted" &&
        !processing.terminal);
}

void TestExactIdentityKey()
{
    const auto request = MakeRequest();
    const auto& package = request.requests->front();

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].intersection.id = 43;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OTHER_INTERSECTION_ID_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].intersection.region = 2;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OTHER_REGION_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].requester->stationId = 4712;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OTHER_REQUESTOR_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].requester->requestId = 8;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OTHER_REQUEST_ID_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].requester->sequenceNumber = 6;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OTHER_REQUEST_SEQUENCE_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        const auto otherPackage = MakeRequestPackage(8);
        const auto response = MakeResponse(
            request,
            otherPackage,
            ns3::SsemResponseStatus::Granted);
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_RESPONSE_FOR_ANOTHER_REQUEST_REJECTED",
            !result.matched && result.reason == "unknown_request");
    }

    {
        auto response = MakeResponse(
            request,
            package,
            ns3::SsemResponseStatus::Processing);
        const auto otherPackage = MakeRequestPackage(8);
        response.statuses[0].packages.insert(
            response.statuses[0].packages.begin(),
            MakeResponsePackage(
                request,
                otherPackage,
                ns3::SsemResponseStatus::Rejected));

        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_MATCHES_ONLY_EXACT_REQUEST_AMONG_PACKAGES",
            result.matched &&
            !result.terminal &&
            result.reason == "processing");
    }
}

void TestCoherenceChecks()
{
    const auto request = MakeRequest();
    const auto& package = request.requests->front();

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].requester->role.reset();
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_ROLE_MISSING_REJECTED",
            !result.matched && result.reason == "role_missing");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].requester->role = 11;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_ROLE_MISMATCH_REJECTED",
            !result.matched && result.reason == "role_mismatch");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].inbound.lane = 3;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_INBOUND_LANE_MISMATCH_REJECTED",
            !result.matched && result.reason == "inbound_lane_mismatch");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].outbound.reset();
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OUTBOUND_LANE_MISSING_REJECTED",
            !result.matched && result.reason == "outbound_lane_mismatch");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].outbound =
            ns3::SsemLaneAccess{11};
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_OUTBOUND_LANE_MISMATCH_REJECTED",
            !result.matched && result.reason == "outbound_lane_mismatch");
    }

    {
        auto requestWithoutOutbound = request;
        requestWithoutOutbound.requests->front().outbound.reset();
        auto response = MakeResponse(
            requestWithoutOutbound,
            requestWithoutOutbound.requests->front());
        response.statuses[0].packages[0].outbound =
            ns3::SsemLaneAccess{10};
        const auto result = ns3::SsemCorrelation::Evaluate(
            requestWithoutOutbound,
            requestWithoutOutbound.requests->front(),
            response);
        Check(
            "SSEM_UNEXPECTED_OUTBOUND_LANE_REJECTED",
            !result.matched && result.reason == "outbound_lane_mismatch");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].durationMs = 8001;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_LONGER_DURATION_REJECTED",
            !result.matched &&
            result.reason == "response_duration_exceeds_requested");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].durationMs = 7999;
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_SHORTER_DURATION_ACCEPTED",
            result.matched && result.reason == "granted");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages[0].durationMs.reset();
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_MISSING_RESPONSE_DURATION_ACCEPTED",
            result.matched && result.reason == "granted");
    }
}

void TestInvalidAndAmbiguousRequests()
{
    const auto request = MakeRequest();
    const auto& package = request.requests->front();

    {
        auto invalid = request;
        invalid.sequenceNumber.reset();
        const auto response = MakeResponse(request, package);
        const auto result = ns3::SsemCorrelation::Evaluate(
            invalid, package, response);
        Check(
            "SSEM_INVALID_SREM_REQUEST_REJECTED",
            !result.matched && result.reason == "invalid_srem_request");
    }

    {
        auto response = MakeResponse(request, package);
        response.statuses[0].packages.push_back(
            MakeResponsePackage(request, package));
        const auto result = ns3::SsemCorrelation::Evaluate(
            request, package, response);
        Check(
            "SSEM_DUPLICATE_MATCHING_RESPONSE_REJECTED",
            !result.matched && result.reason == "ambiguous_response");
    }
}

void TestCancellationAndSuppression()
{
    const auto requestA = MakeRequest();
    const auto packageA = requestA.requests->front();
    const auto requestB = MakeRequest();
    const auto packageB = MakeRequestPackage(8);
    const auto requestC = MakeRequest();
    auto packageC = MakeRequestPackage(9);
    packageC.intersection.id = 43;

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        response.statuses[0].packages.push_back(
            MakeResponsePackage(
                requestB,
                packageB,
                ns3::SsemResponseStatus::Processing));

        ns3::SsemStatus secondIntersection{};
        secondIntersection.sequenceNumber = 2;
        secondIntersection.intersection.region = 1;
        secondIntersection.intersection.id = 43;
        secondIntersection.packages.push_back(
            MakeResponsePackage(
                requestC,
                packageC,
                ns3::SsemResponseStatus::Requested));
        response.statuses.push_back(secondIntersection);

        const auto cancellationA =
            MakeCancellation(requestA, packageA);
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            response,
            suppressed);

        const bool keptOtherPackage =
            response.statuses.size() == 2 &&
            response.statuses[0].packages.size() == 1 &&
            response.statuses[0].packages[0].requester &&
            response.statuses[0].packages[0].requester->requestId == 8 &&
            response.statuses[0].packages[0].status ==
                ns3::SsemResponseStatus::Processing &&
            response.statuses[1].packages.size() == 1 &&
            response.statuses[1].packages[0].requester &&
            response.statuses[1].packages[0].requester->requestId == 9 &&
            response.statuses[1].packages[0].status ==
                ns3::SsemResponseStatus::Requested;

        Check(
            "SSEM_CANCEL_REMOVES_ONLY_MATCHED_PACKAGE",
            removed &&
            !suppressed &&
            keptOtherPackage &&
            RemainingStatusesStayInEnum(response));

        const auto cancellationB =
            MakeCancellation(requestB, packageB);
        bool suppressedAfterB = false;

        const bool removedB =
            ns3::SsemCorrelation::ApplyCancellation(
                cancellationB,
                cancellationB.requests->front(),
                response,
                suppressedAfterB);

        Check(
            "SSEM_CANCEL_OMITS_INTERSECTION_AFTER_LAST_PACKAGE",
            removedB &&
            !suppressedAfterB &&
            response.statuses.size() == 1 &&
            response.statuses[0].intersection.id == 43 &&
            response.statuses[0].packages.size() == 1);
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        response.statuses[0].packages.push_back(
            MakeResponsePackage(
                requestB,
                packageB,
                ns3::SsemResponseStatus::Processing));

        const auto cancellationA =
            MakeCancellation(requestA, packageA);
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_IN_SAME_INTERSECTION_KEEPS_OTHER_PACKAGE",
            removed &&
            !suppressed &&
            response.statuses.size() == 1 &&
            response.statuses[0].packages.size() == 1 &&
            response.statuses[0].packages[0].requester->requestId == 8 &&
            response.statuses[0].packages[0].status ==
                ns3::SsemResponseStatus::Processing);
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        ns3::SsemStatus otherIntersection{};
        otherIntersection.sequenceNumber = 2;
        otherIntersection.intersection.region = 1;
        otherIntersection.intersection.id = 43;
        otherIntersection.packages.push_back(
            MakeResponsePackage(
                requestC,
                packageC,
                ns3::SsemResponseStatus::Requested));
        response.statuses.push_back(otherIntersection);

        const auto cancellationA =
            MakeCancellation(requestA, packageA);
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_OMITS_EMPTY_INTERSECTION",
            removed &&
            !suppressed &&
            response.statuses.size() == 1 &&
            response.statuses[0].intersection.id == 43 &&
            response.statuses[0].packages.size() == 1);
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        const auto cancellationA =
            MakeCancellation(requestA, packageA);
        bool suppressed = false;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_LAST_PACKAGE_SUPPRESSES_EMPTY_SSEM",
            removed &&
            suppressed &&
            response.statuses.empty() &&
            RemainingStatusesStayInEnum(response));
    }

    {
        ns3::SsemMessage emptyResponse{};
        emptyResponse.stationId = 9002;
        emptyResponse.timestamp = {10000, 30000};
        emptyResponse.sequenceNumber = 1;

        const auto cancellationA =
            MakeCancellation(requestA, packageA);
        bool suppressed = false;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationA,
            cancellationA.requests->front(),
            emptyResponse,
            suppressed);

        Check(
            "SSEM_EMPTY_SSEM_IS_SUPPRESSED",
            !removed && suppressed && emptyResponse.statuses.empty());
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        const auto original = response;

        auto wrongSequence = MakeCancellation(requestA, packageA);
        wrongSequence.sequenceNumber = 7;
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            wrongSequence,
            wrongSequence.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_WRONG_SEQUENCE_DOES_NOT_MUTATE",
            !removed &&
            !suppressed &&
            response.statuses.size() == original.statuses.size() &&
            response.statuses[0].packages.size() == 1);
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        auto wrongType = MakeCancellation(requestA, packageA);
        wrongType.requests->front().requestType =
            ns3::SremRequestType::PriorityRequest;
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            wrongType,
            wrongType.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_REQUIRES_CANCELLATION_REQUEST_TYPE",
            !removed &&
            !suppressed &&
            response.statuses.size() == 1 &&
            response.statuses[0].packages.size() == 1);
    }

    {
        auto response = MakeResponse(
            requestA,
            packageA,
            ns3::SsemResponseStatus::Granted);
        const auto cancellationB =
            MakeCancellation(requestA, packageB);
        bool suppressed = true;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            cancellationB,
            cancellationB.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_OTHER_REQUEST_ID_DOES_NOT_MUTATE",
            !removed &&
            !suppressed &&
            response.statuses.size() == 1 &&
            response.statuses[0].packages.size() == 1);
    }

    {
        auto wrappedRequest = MakeRequest();
        wrappedRequest.sequenceNumber = 127;
        const auto wrappedPackage = wrappedRequest.requests->front();
        auto response = MakeResponse(
            wrappedRequest,
            wrappedPackage,
            ns3::SsemResponseStatus::Granted);

        const auto wrappedCancellation =
            MakeCancellation(wrappedRequest, wrappedPackage);
        bool suppressed = false;

        const bool removed = ns3::SsemCorrelation::ApplyCancellation(
            wrappedCancellation,
            wrappedCancellation.requests->front(),
            response,
            suppressed);

        Check(
            "SSEM_CANCEL_HANDLES_SEQUENCE_WRAP",
            wrappedCancellation.sequenceNumber.has_value() &&
            *wrappedCancellation.sequenceNumber == 0 &&
            removed &&
            suppressed &&
            response.statuses.empty());
    }
}

} // namespace

int main()
{
    static_assert(
        static_cast<std::uint8_t>(
            ns3::SsemResponseStatus::ReserviceLocked) == 7,
        "SSEM response enum must not define a synthetic cancelled value");

    TestStatusSemantics();
    TestExactIdentityKey();
    TestCoherenceChecks();
    TestInvalidAndAmbiguousRequests();
    TestCancellationAndSuppression();

    std::cout << "SSEM_SREM_CORRELATION_CASES="
              << passed + failed << '\n';
    std::cout << "SSEM_SREM_CORRELATION_PASSED=" << passed << '\n';
    std::cout << "SSEM_SREM_CORRELATION_FAILED=" << failed << '\n';
    std::cout << "SSEM_SREM_CORRELATION="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
