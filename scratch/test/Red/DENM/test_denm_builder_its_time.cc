#include "vanetza_integration/denm/builder/denm_builder.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/wrappers/vanetza/denm/vanetza_denm_codec.h"

#include <ns3/simulator.h>

#include <iostream>
#include <string>

int main()
{
    std::string error;
    if (!SimulationContext::ConfigureItsTime("2026-10-22T10:00:00", error))
    {
        std::cerr << error << '\n';
        return 1;
    }

    ns3::VehicleState vehicle;
    vehicle.identity.vehId = "veh0";
    vehicle.identity.nodeId = 1;
    vehicle.identity.stationId = 9001;

    auto lifecycleResult = ns3::DenmLifecycleResult{};
    lifecycleResult.action = DenmManagementAction::NEW;
    lifecycleResult.actionId.originatingStationId = 9001;
    lifecycleResult.actionId.sequenceNumber = 1;

    ns3::DenmTriggerRequest trigger{};
    trigger.vehicleId = "veh0";
    trigger.eventId = "time-test";
    trigger.geodeticPosition = Wgs84Position{38.7223, -9.1393};
    trigger.causeCode = 2;
    trigger.relevanceDistanceMeters = 100.0;
    trigger.validityDurationMs = 5000;
    trigger.triggerTimestampUs = 500000;

    ns3::DenmGenerationContext generated;
    ns3::Simulator::Schedule(ns3::MilliSeconds(2000), [&]()
    {
        generated = ns3::DenmBuilder::Build(vehicle, trigger, lifecycleResult);
    });

    auto futureTrigger = trigger;
    futureTrigger.triggerTimestampUs = 3500000;
    ns3::DenmGenerationContext futureGenerated;
    ns3::Simulator::Schedule(ns3::MilliSeconds(3000), [&]()
    {
        futureGenerated = ns3::DenmBuilder::Build(
            vehicle, futureTrigger, lifecycleResult);
    });

    auto invalidValidityTrigger = trigger;
    invalidValidityTrigger.eventId = "validity-out-of-range";
    invalidValidityTrigger.validityDurationMs = 86401ULL * 1000ULL;
    ns3::DenmGenerationContext invalidValidityGenerated;
    ns3::Simulator::Schedule(ns3::MilliSeconds(2500), [&]()
    {
        invalidValidityGenerated = ns3::DenmBuilder::Build(
            vehicle, invalidValidityTrigger, lifecycleResult);
    });
    ns3::Simulator::Run();

    const auto epochMs =
        SimulationContext::itsEpoch->time_since_epoch().count() / 1000;
    const auto encoded = VanetzaDenmCodec::Encode(generated.denmInput);
    VanetzaDenmDecodeResult decoded{};
    if (encoded.success)
    {
        decoded = VanetzaDenmCodec::Decode(encoded.bytes);
    }

    const bool ok = generated.packetContext != nullptr &&
        generated.packetContext->itsTimestampMs == epochMs + 2000 &&
        generated.denmInput.detectionTimeItsMs == epochMs + 500 &&
        generated.denmInput.referenceTimeItsMs == epochMs + 2000 &&
        generated.denmInput.validityDurationMs == 5000 &&
        encoded.success && decoded.success &&
        decoded.message.detectionTimeItsMs == epochMs + 500 &&
        decoded.message.referenceTimeItsMs == epochMs + 2000 &&
        decoded.message.validityDurationMs == 5000 &&
        futureGenerated.packetContext != nullptr &&
        futureGenerated.packetContext->reason == "denm_detection_after_reference" &&
        futureGenerated.denmInput.actionId.sequenceNumber == 0 &&
        invalidValidityGenerated.packetContext != nullptr &&
        invalidValidityGenerated.packetContext->reason ==
            "denm_validity_duration_out_of_range" &&
        invalidValidityGenerated.denmInput.actionId.sequenceNumber == 0;

    std::cout << (ok ? "DENM_BUILDER_ITS_TIME=PASS\n"
                      : "DENM_BUILDER_ITS_TIME=FAIL\n");
    return ok ? 0 : 1;
}
