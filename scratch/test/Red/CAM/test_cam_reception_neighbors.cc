#include "vanetza_integration/cam/reception/cam_reception.h"
#include "vanetza_integration/context/neighbor/neighbor_manager.h"
#include "vanetza_integration/context/vehicle_state.h"

#include <cstdint>
#include <iostream>
#include <map>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "[PASS] " : "[FAIL] ")
              << name << '\n';

    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }

    return condition;
}

CamMessage MakeMessage(
    std::uint32_t stationId,
    double latitude,
    double longitude,
    double speed)
{
    CamMessage message{};
    message.stationId = stationId;
    message.latitude = latitude;
    message.longitude = longitude;
    message.speed = speed;
    message.heading = 90.0;
    message.acceleration = 0.5;
    message.generationDeltaTime = 1234;
    return message;
}

} // namespace

int main()
{
    bool ok = true;

    ns3::PacketContext context{};
    context.simulationStep = 7;

    ns3::VehicleState receiver{};

    ns3::VehicleState senderA{};
    senderA.identity.vehId = "vehA";

    ns3::VehicleState senderB{};
    senderB.identity.vehId = "vehB";

    CamMessage messageA =
        MakeMessage(1001, 38.7223, -9.1393, 10.0);
    CamMessage messageB =
        MakeMessage(1002, 38.7224, -9.1394, 12.0);

    ns3::CamReception::Process(
        context,
        messageA,
        receiver,
        senderA);

    ns3::CamReception::Process(
        context,
        messageB,
        receiver,
        senderB);

    ok &= Check(
        "CAM_RX_NEIGHBORS_TWO_VEHICLES",
        receiver.neighbors.size() == 2);

    const auto foundA =
        receiver.neighbors.find(1001);
    const auto foundB =
        receiver.neighbors.find(1002);

    ok &= Check(
        "CAM_RX_NEIGHBOR_A_RECORDED",
        foundA != receiver.neighbors.end() &&
            foundA->second.stationID == 1001 &&
            foundA->second.x == 38.7223 &&
            foundA->second.y == -9.1393 &&
            foundA->second.speed == 10.0 &&
            foundA->second.heading == 90.0 &&
            foundA->second.lastUpdateStep == 7);

    ok &= Check(
        "CAM_RX_NEIGHBOR_B_RECORDED",
        foundB != receiver.neighbors.end() &&
            foundB->second.stationID == 1002 &&
            foundB->second.x == 38.7224 &&
            foundB->second.y == -9.1394 &&
            foundB->second.speed == 12.0 &&
            foundB->second.lastUpdateStep == 7);

    // A later CAM from an existing neighbour updates the entry instead of
    // creating a duplicate.
    context.simulationStep = 8;
    messageA.speed = 11.0;

    ns3::CamReception::Process(
        context,
        messageA,
        receiver,
        senderA);

    const auto updatedA =
        receiver.neighbors.find(1001);

    ok &= Check(
        "CAM_RX_NEIGHBOR_UPDATED",
        receiver.neighbors.size() == 2 &&
            updatedA != receiver.neighbors.end() &&
            updatedA->second.speed == 11.0 &&
            updatedA->second.lastUpdateStep == 8);

    std::map<std::uint32_t, ns3::NeighborInfo> expiryTable;
    ns3::NeighborInfo expiringNeighbor{};
    expiringNeighbor.stationID = 1003;
    expiringNeighbor.lastUpdateStep = 8;
    expiryTable.emplace(expiringNeighbor.stationID, expiringNeighbor);

    ns3::NeighborManager::PurgeOld(expiryTable, 18, 10);
    const bool retainedAtAgeLimit = expiryTable.contains(1003);

    ns3::NeighborManager::PurgeOld(expiryTable, 19, 10);
    const bool purgedPastAgeLimit = !expiryTable.contains(1003);

    ok &= Check(
        "CAM_RX_NEIGHBOR_RETAINED_AT_MAX_AGE",
        retainedAtAgeLimit);
    ok &= Check(
        "CAM_RX_NEIGHBOR_PURGED_AFTER_MAX_AGE",
        purgedPastAgeLimit);

    std::cout << "CAM_RX_NEIGHBORS_PASSED=" << passed << '\n';
    std::cout << "CAM_RX_NEIGHBORS_FAILED=" << failed << '\n';
    std::cout << "CAM_RX_NEIGHBORS="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
