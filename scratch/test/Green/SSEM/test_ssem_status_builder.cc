#include <cstdint>
#include <iostream>
#include <string>

#include "vanetza_integration/ssem/correlation/srem_ssem_status_builder.h"

namespace
{
unsigned passed = 0;
unsigned failed = 0;

void Check(const char* name, bool result)
{
    std::cout << (result ? "[PASS] " : "[FAIL] ") << name << '\n';
    result ? ++passed : ++failed;
}

ns3::SremMessage MakeRequest()
{
    ns3::SremMessage request;
    request.timestamp = {10000, 30000};
    request.sequenceNumber = 5;
    request.requestor.stationId = 4711;
    request.requestor.role = 10;

    ns3::SremRequestPackage package;
    package.intersection.region = 1;
    package.intersection.id = 42;
    package.requestId = 7;
    package.requestType = ns3::SremRequestType::PriorityRequest;
    package.inbound.lane = 2;
    package.outbound = ns3::SremLaneAccess{10};
    package.estimatedArrival = ns3::SremUtcTime{10010, 5000};
    package.durationMs = 5000;
    request.requests = {package};
    return request;
}

bool CheckGrantedCorrelation()
{
    ns3::SsemMessage answer;
    std::string error;

    if (!ns3::SremSsemStatusBuilder::BuildGranted(
            MakeRequest(), 1, 2, answer, error) ||
        !error.empty())
    {
        return false;
    }

    if (answer.stationId != 1 ||
        !answer.sequenceNumber ||
        *answer.sequenceNumber != 2 ||
        answer.timestamp.minuteOfYear != 10000 ||
        answer.statuses.size() != 1)
    {
        return false;
    }

    const auto& status = answer.statuses[0];
    if (status.sequenceNumber != 2 ||
        status.intersection.id != 42 ||
        !status.intersection.region ||
        *status.intersection.region != 1 ||
        status.packages.size() != 1)
    {
        return false;
    }

    const auto& package = status.packages[0];
    return package.status == ns3::SsemResponseStatus::Granted &&
           package.requester &&
           package.requester->stationId == 4711 &&
           package.requester->requestId == 7 &&
           package.requester->sequenceNumber == 5 &&
           package.requester->role == 10 &&
           package.inbound.lane == 2 &&
           package.outbound && package.outbound->lane == 10 &&
           package.estimatedArrival &&
           package.estimatedArrival->minuteOfYear == 10010 &&
           package.durationMs && *package.durationMs == 5000;
}

bool CheckMultipleRequests()
{
    auto request = MakeRequest();
    auto second = *request.requests->begin();
    second.requestId = 8;
    second.inbound.lane = 3;
    request.requests->push_back(second);

    ns3::SsemMessage answer;
    std::string error;
    if (!ns3::SremSsemStatusBuilder::BuildGranted(
            request, 1, 3, answer, error))
    {
        return false;
    }

    return answer.statuses.size() == 2 &&
           answer.statuses[0].packages[0].requester->requestId == 7 &&
           answer.statuses[1].packages[0].requester->requestId == 8 &&
           answer.statuses[0].sequenceNumber == 3 &&
           answer.statuses[1].sequenceNumber == 3;
}

bool CheckRejectsInvalidInputs()
{
    ns3::SsemMessage answer;
    std::string error;

    if (ns3::SremSsemStatusBuilder::BuildGranted(
            ns3::SremMessage{}, 1, 1, answer, error))
    {
        return false;
    }

    if (ns3::SremSsemStatusBuilder::BuildGranted(
            MakeRequest(), 0, 1, answer, error))
    {
        return false;
    }

    if (ns3::SremSsemStatusBuilder::BuildGranted(
            MakeRequest(), 1, 128, answer, error))
    {
        return false;
    }

    ns3::SremSsemStatusRequest spec;
    spec.responderStationId = 1;
    spec.status = ns3::SsemResponseStatus::Unknown;
    if (ns3::SremSsemStatusBuilder::Build(
            MakeRequest(), spec, answer, error))
    {
        return false;
    }

    spec.status = ns3::SsemResponseStatus::Rejected;
    spec.durationMs = 0;
    if (!ns3::SremSsemStatusBuilder::Build(
            MakeRequest(), spec, answer, error))
    {
        return false;
    }

    return answer.statuses[0].packages[0].status ==
           ns3::SsemResponseStatus::Rejected;
}

bool CheckOutputUnchangedOnFailure()
{
    ns3::SsemMessage answer;
    answer.stationId = 999;
    answer.statuses.resize(1);

    std::string error;
    ns3::SremSsemStatusBuilder::BuildGranted(
        ns3::SremMessage{}, 1, 1, answer, error);

    return answer.stationId == 999 && answer.statuses.size() == 1;
}

bool CheckStatusOverride()
{
    ns3::SremSsemStatusRequest spec;
    spec.responderStationId = 1;
    spec.statusSequence = 9;
    spec.status = ns3::SsemResponseStatus::Processing;

    ns3::SsemMessage answer;
    std::string error;
    if (!ns3::SremSsemStatusBuilder::Build(
            MakeRequest(), spec, answer, error))
    {
        return false;
    }

    return answer.statuses[0].packages[0].status ==
           ns3::SsemResponseStatus::Processing;
}

} // namespace

int main()
{
    Check("granted_preserves_correlation_key", CheckGrantedCorrelation());
    Check("multiple_requests_produce_multiple_statuses",
          CheckMultipleRequests());
    Check("invalid_inputs_rejected", CheckRejectsInvalidInputs());
    Check("output_unchanged_on_failure", CheckOutputUnchangedOnFailure());
    Check("status_override_respected", CheckStatusOverride());

    std::cout << "SSEM_STATUS_BUILDER_CASES=" << passed + failed << '\n';
    std::cout << "SSEM_STATUS_BUILDER_PASSED=" << passed << '\n';
    std::cout << "SSEM_STATUS_BUILDER_FAILED=" << failed << '\n';
    std::cout << "SSEM_STATUS_BUILDER_TESTS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';
    return failed == 0 ? 0 : 1;
}
