#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <netinet/in.h>

#include "vanetza_integration/context/vehicle_state.h"
#include "vanetza_integration/denm/scenario/denm_scenario_event_source.h"
#include "vanetza_integration/sumo_adapter/sumo_person_datagram.h"
#include "vanetza_integration/sumo_adapter/sumo_vehicle_datagram.h"
#include "vanetza_integration/sumo_adapter/sumo_traffic_light_parser.h"

class SumoAdapter{

public:

    using VehicleUpdateCallback = std::function<void(const ns3::VehicleState&)>;
    using VehicleRemoveCallback = std::function<void(const ns3::SumoVehicleRemoveDatagram&)>;
    using PersonUpdateCallback = std::function<void(const ns3::SumoPersonDatagram&)>;
    using DenmEventCallback = std::function<void(const ns3::DenmScenarioEvent&)>;
    using TrafficLightUpdateCallback =
        std::function<void(const ns3::SumoTrafficLightState&)>;
    using TrafficLightStepCompleteCallback =
        std::function<void(const ns3::SumoTrafficLightStepComplete&)>;
    using StepCompleteCallback = std::function<void(std::uint64_t)>;

    // =====================================================
    // Lifecycle
    // =====================================================

    static bool Init(int localPort, const std::string& sumoIp,int sumoPort);

    static void Close();

    // =====================================================
    // Runtime
    // =====================================================

    static void Poll();

    static void SendToSumo(const ns3::VehicleState& vehicle);

    static void SetVehicleUpdateCallback(VehicleUpdateCallback callback);
    static void SetVehicleRemoveCallback(VehicleRemoveCallback callback);
    static void SetPersonUpdateCallback(PersonUpdateCallback callback);
    static void SetDenmEventCallback(DenmEventCallback callback);
    static void SetTrafficLightUpdateCallback(
        TrafficLightUpdateCallback callback);
    static void SetTrafficLightStepCompleteCallback(
        TrafficLightStepCompleteCallback callback);
    static void SetStepCompleteCallback(StepCompleteCallback callback);

private:

    struct IngressCounters
    {
        std::uint64_t datagramsReceived{0};
        std::uint64_t zeroLengthDatagrams{0};

        std::uint64_t wouldBlock{0};
        std::uint64_t interrupted{0};
        std::uint64_t receiveErrors{0};
        int lastReceiveErrorNumber{0};

        std::uint64_t truncatedDatagrams{0};
        std::uint64_t controlTruncatedDatagrams{0};
        std::uint64_t senderRejected{0};

        std::uint64_t rxQueueOverflowSamples{0};
        std::uint64_t kernelQueueDrops{0};

        std::uint64_t sumoStepEndParsed{0};
        std::uint64_t sumoStepEndRejected{0};

        std::uint64_t tlsMarkerParsed{0};
        std::uint64_t tlsMarkerRejected{0};

        std::uint64_t tlsStateParsed{0};
        std::uint64_t tlsStateRejected{0};

        std::uint64_t denmParsed{0};
        std::uint64_t denmRejected{0};

        std::uint64_t personParsed{0};
        std::uint64_t personRejected{0};

        std::uint64_t vehicleRemovalParsed{0};
        std::uint64_t vehicleRemovalRejected{0};

        std::uint64_t vehicleParsed{0};
        std::uint64_t vehicleRejected{0};
    };

    static IngressCounters m_ingressCounters;

    static bool m_rxQueueOverflowEnabled;
    static bool m_hasRxQueueOverflowCounter;
    static bool m_ingressSummaryEmitted;

    static std::uint32_t m_lastRxQueueOverflowCounter;


    // =====================================================
    // Callback
    // =====================================================

    static int m_socketFd;

    static sockaddr_in m_localAddr;

    static sockaddr_in m_sumoAddr;

    static VehicleUpdateCallback m_vehicleCallback;
    static VehicleRemoveCallback m_vehicleRemoveCallback;
    static PersonUpdateCallback m_personCallback;
    static DenmEventCallback m_denmEventCallback;
    static TrafficLightUpdateCallback m_trafficLightCallback;
    static TrafficLightStepCompleteCallback m_trafficLightStepCompleteCallback;
    static StepCompleteCallback m_stepCompleteCallback;


};
