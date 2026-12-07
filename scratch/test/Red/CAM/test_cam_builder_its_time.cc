#include "vanetza_integration/cam/builder/cam_builder.h"
#include "vanetza_integration/cam/service/cam_service.h"
#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/wrappers/vanetza/cam/vanetza_cam_codec.h"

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
    vehicle.mobility.geodeticPosition = ns3::VehicleGeodeticPosition{-9.1393, 38.7223};
    vehicle.mobility.speed = 10.0;
    vehicle.mobility.heading = 90.0;

    ns3::CamGenerationContext generated;
    ns3::Simulator::Schedule(ns3::MilliSeconds(1234), [&]()
    {
        const auto built = ns3::CamBuilder::Build(vehicle);
        if (built)
        {
            generated = *built;
        }
    });
    ns3::Simulator::Run();

    const auto expectedMs =
        SimulationContext::itsEpoch->time_since_epoch().count() / 1000 + 1234;
    const auto encoded = VanetzaCamCodec::Encode(generated.camInput);
    VanetzaCamDecodeResult decoded{};
    if (encoded.success)
    {
        decoded = VanetzaCamCodec::Decode(encoded.bytes, 0);
    }

    const auto rawPayload =
        CamService::GenerateRawPayload(generated, "CAM_SINGLE_SIGNATURE_TEST");

    const bool singleSignature =
        encoded.success &&
        rawPayload == encoded.bytes &&
        generated.packetContext != nullptr &&
        generated.packetContext->payload.bytes == encoded.bytes &&
        generated.packetContext->payload.signatureSize == 0;

    const bool ok = generated.packetContext != nullptr &&
        generated.packetContext->itsTimestampMs == expectedMs &&
        generated.camInput.generationDeltaTime == expectedMs % 65536 &&
        encoded.success && decoded.success &&
        decoded.message.generationDeltaTime == expectedMs % 65536 &&
        singleSignature;

    std::cout << (singleSignature ? "CAM_SINGLE_SIGNATURE=PASS\n"
                                  : "CAM_SINGLE_SIGNATURE=FAIL\n");
    std::cout << (ok ? "CAM_BUILDER_ITS_TIME=PASS\n"
                      : "CAM_BUILDER_ITS_TIME=FAIL\n");
    return ok ? 0 : 1;
}
