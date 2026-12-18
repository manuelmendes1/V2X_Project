#include "sumo_adapter.h"

#include <charconv>
#include <cstdint>
#include <system_error>

#include "sumo_parser.h"
#include "vanetza_integration/denm/scenario/sumo_denm_event_parser.h"
#include "sumo_serializer.h"
#include "sumo_socket.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/core/v2x_log.h"

#include <netinet/in.h>

#include <string>
#include <utility>

// ============================================================================
// Static members
// ============================================================================

int SumoAdapter::m_socketFd = -1;

sockaddr_in SumoAdapter::m_localAddr{};

sockaddr_in SumoAdapter::m_sumoAddr{};

SumoAdapter::VehicleUpdateCallback
SumoAdapter::m_vehicleCallback = nullptr;

SumoAdapter::VehicleRemoveCallback
SumoAdapter::m_vehicleRemoveCallback = nullptr;

SumoAdapter::PersonUpdateCallback
SumoAdapter::m_personCallback = nullptr;

SumoAdapter::DenmEventCallback
SumoAdapter::m_denmEventCallback = nullptr;

SumoAdapter::TrafficLightUpdateCallback
SumoAdapter::m_trafficLightCallback = nullptr;

SumoAdapter::TrafficLightStepCompleteCallback
SumoAdapter::m_trafficLightStepCompleteCallback = nullptr;

SumoAdapter::StepCompleteCallback
SumoAdapter::m_stepCompleteCallback;

SumoAdapter::IngressCounters SumoAdapter::m_ingressCounters{};

bool SumoAdapter::m_rxQueueOverflowEnabled = false;
bool SumoAdapter::m_hasRxQueueOverflowCounter = false;
bool SumoAdapter::m_ingressSummaryEmitted = false;

std::uint32_t SumoAdapter::m_lastRxQueueOverflowCounter = 0;


// ============================================================================
// Init
// ============================================================================

bool
SumoAdapter::Init(
    int localPort,
    const std::string& sumoIp,
    int sumoPort)
{
    m_ingressCounters = {};
    m_rxQueueOverflowEnabled = false;
    m_hasRxQueueOverflowCounter = false;
    m_lastRxQueueOverflowCounter = 0;
    m_ingressSummaryEmitted = false;

    return SumoSocket::Init(
        m_socketFd,
        m_localAddr,
        m_sumoAddr,
        localPort,
        sumoIp,
        sumoPort,
        &m_rxQueueOverflowEnabled);
}

// ============================================================================
// Poll
// ============================================================================

void
SumoAdapter::Poll()
{
    if (m_socketFd < 0)
    {
        return;
    }

    char buffer[512];

    while (true)
    {
        sockaddr_in sender{};
        socklen_t senderLen = sizeof(sender);

        const SumoReceiveResult receive =
            SumoSocket::Receive(
                m_socketFd,
                buffer,
                sizeof(buffer) - 1,
                sender,
                senderLen);

        if (receive.status == SumoReceiveStatus::WouldBlock)
        {
            ++m_ingressCounters.wouldBlock;
            break;
        }

        if (receive.status == SumoReceiveStatus::Interrupted)
        {
            ++m_ingressCounters.interrupted;
            continue;
        }

        if (receive.status == SumoReceiveStatus::Error)
        {
            ++m_ingressCounters.receiveErrors;
            m_ingressCounters.lastReceiveErrorNumber =
                receive.errorNumber;
            break;
        }

        if (receive.status != SumoReceiveStatus::Datagram)
        {
            ++m_ingressCounters.receiveErrors;
            break;
        }

        ++m_ingressCounters.datagramsReceived;

        if (receive.controlTruncated)
        {
            ++m_ingressCounters.controlTruncatedDatagrams;
        }

        if (receive.hasRxQueueOverflow)
        {
            ++m_ingressCounters.rxQueueOverflowSamples;

            if (!m_hasRxQueueOverflowCounter)
            {
                m_ingressCounters.kernelQueueDrops +=
                    receive.rxQueueOverflow;

                m_hasRxQueueOverflowCounter = true;
            }
            else
            {
                const std::uint32_t delta =
                    receive.rxQueueOverflow
                    - m_lastRxQueueOverflowCounter;

                m_ingressCounters.kernelQueueDrops += delta;
            }

            m_lastRxQueueOverflowCounter =
                receive.rxQueueOverflow;
        }

        const ssize_t bytes = receive.bytes;

        if (!SumoSocket::IsAllowedSender(sender, m_sumoAddr))
        {
            ++m_ingressCounters.senderRejected;

            V2XWriteLog(
                SimulationContext::simulationStep,
                V2XLogLevel::ERROR,
                "SUMO",
                "SENDER_REJECTED",
                "-",
                0,
                0,
                -1,
                "datagram from unconfigured SUMO peer");

            continue;
        }

        if (receive.datagramTruncated ||
            static_cast<std::size_t>(bytes) > sizeof(buffer) - 1)
        {
            ++m_ingressCounters.truncatedDatagrams;

            V2XWriteLog(
                SimulationContext::simulationStep,
                V2XLogLevel::ERROR,
                "SUMO",
                "DATAGRAM_TRUNCATED",
                "-",
                0,
                0,
                -1,
                "datagram larger than ingress buffer");

            continue;
        }

        if (bytes == 0)
        {
            ++m_ingressCounters.zeroLengthDatagrams;
            continue;
        }

        buffer[static_cast<std::size_t>(bytes)] = '\0';

        const std::string message(
            buffer,
            static_cast<std::size_t>(bytes));

        constexpr char stepPrefix[] = "SUMO_STEP_END,";

        if (message.rfind(stepPrefix, 0) == 0)
        {
            const std::string timestampText =
                message.substr(sizeof(stepPrefix) - 1);

            if (timestampText.empty())
            {
                ++m_ingressCounters.sumoStepEndRejected;
                continue;
            }

            std::uint64_t timestampUs = 0;

            const auto parsed = std::from_chars(
                timestampText.data(),
                timestampText.data() + timestampText.size(),
                timestampUs);

            if (parsed.ec != std::errc{} ||
                parsed.ptr != timestampText.data() + timestampText.size())
            {
                ++m_ingressCounters.sumoStepEndRejected;
                continue;
            }

            ++m_ingressCounters.sumoStepEndParsed;

            if (m_stepCompleteCallback)
            {
                m_stepCompleteCallback(timestampUs);
            }

            continue;
        }

        if (message.rfind("SUMO_TLS_STEP_END,", 0) == 0)
        {
            const auto marker =
                ns3::SumoTrafficLightParser::ParseStepComplete(message);

            if (!marker)
            {
                ++m_ingressCounters.tlsMarkerRejected;
                continue;
            }

            ++m_ingressCounters.tlsMarkerParsed;

            if (m_trafficLightStepCompleteCallback)
            {
                m_trafficLightStepCompleteCallback(*marker);
            }

            continue;
        }

        if (message.rfind("SUMO_TLS,", 0) == 0)
        {
            const auto trafficLight =
                ns3::SumoTrafficLightParser::Parse(message);

            if (!trafficLight)
            {
                ++m_ingressCounters.tlsStateRejected;
                continue;
            }

            ++m_ingressCounters.tlsStateParsed;

            if (m_trafficLightCallback)
            {
                m_trafficLightCallback(*trafficLight);
            }

            continue;
        }

        if (message.rfind("DENM_EVENT,", 0) == 0 ||
            message.rfind("DENM_SCENARIO_EVENT,", 0) == 0)
        {
            const auto event =
                ns3::SumoDenmEventParser::Parse(message);

            if (!event)
            {
                ++m_ingressCounters.denmRejected;
                continue;
            }

            ++m_ingressCounters.denmParsed;

            if (m_denmEventCallback)
            {
                m_denmEventCallback(*event);
            }

            continue;
        }

        if (message.rfind("SUMO_PERSON,", 0) == 0)
        {
            const auto person =
                ns3::ParseSumoPersonDatagram(message);

            if (!person)
            {
                ++m_ingressCounters.personRejected;
                continue;
            }

            ++m_ingressCounters.personParsed;

            if (m_personCallback)
            {
                m_personCallback(*person);
            }

            continue;
        }

        if (message.rfind("SUMO_VEHICLE,REMOVE,", 0) == 0)
        {
            const auto removal =
                ns3::ParseSumoVehicleRemoveDatagram(message);

            if (!removal)
            {
                ++m_ingressCounters.vehicleRemovalRejected;
                continue;
            }

            ++m_ingressCounters.vehicleRemovalParsed;

            if (m_vehicleRemoveCallback)
            {
                m_vehicleRemoveCallback(*removal);
            }

            continue;
        }

        auto vehicle = ns3::SumoParser::Parse(buffer);

        if (!vehicle)
        {
            ++m_ingressCounters.vehicleRejected;
            continue;
        }

        ++m_ingressCounters.vehicleParsed;

        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::DEBUG,
            "SUMO",
            "RX_VEHICLE_STATE",
            vehicle->identity.vehId,
            vehicle->identity.nodeId,
            vehicle->identity.stationId,
            -1,
            "pos=("
                + std::to_string(vehicle->mobility.position.x)
                + ","
                + std::to_string(vehicle->mobility.position.y)
                + ") speed="
                + std::to_string(vehicle->mobility.speed)
                + " sumo_sim_time_us="
                + (vehicle->sumoSimulationTimeUs.has_value()
                    ? std::to_string(*vehicle->sumoSimulationTimeUs)
                    : std::string("UNAVAILABLE")));

        if (m_vehicleCallback)
        {
            m_vehicleCallback(*vehicle);
        }
    }
}

// ============================================================================
// Send
// ============================================================================

void
SumoAdapter::SendToSumo(
    const ns3::VehicleState& vehicle)
{
    if (m_socketFd < 0) {
        return;
    }

    SumoSocket::Send(
        m_socketFd,
        m_sumoAddr,
        SumoSerializer::Serialize(vehicle));

    // TODO:
    // Quando a transmissão utilizar PacketContext desde o início
    // da pipeline, este log deverá migrar para a API baseada em
    // PacketContext.
}

// ============================================================================
// Callback
// ============================================================================

void
SumoAdapter::SetDenmEventCallback(
    DenmEventCallback callback)
{
    m_denmEventCallback =
        std::move(callback);
}

void
SumoAdapter::SetVehicleUpdateCallback(
    VehicleUpdateCallback callback)
{
    m_vehicleCallback =
        std::move(callback);
}

void
SumoAdapter::SetVehicleRemoveCallback(VehicleRemoveCallback callback)
{
    m_vehicleRemoveCallback = std::move(callback);
}

void
SumoAdapter::SetPersonUpdateCallback(PersonUpdateCallback callback)
{
    m_personCallback = std::move(callback);
}

void
SumoAdapter::SetTrafficLightUpdateCallback(
    TrafficLightUpdateCallback callback)
{
    m_trafficLightCallback =
        std::move(callback);
}

void
SumoAdapter::SetTrafficLightStepCompleteCallback(
    TrafficLightStepCompleteCallback callback)
{
    m_trafficLightStepCompleteCallback = std::move(callback);
}

void
SumoAdapter::SetStepCompleteCallback(StepCompleteCallback callback)
{
    m_stepCompleteCallback = std::move(callback);
}

// ============================================================================
// Close
// ============================================================================

void
SumoAdapter::Close()
{
    if (m_socketFd >= 0 && !m_ingressSummaryEmitted)
    {
        const auto& c = m_ingressCounters;

        const std::string summary =
            "rx_queue_overflow_enabled="
                + std::to_string(m_rxQueueOverflowEnabled ? 1 : 0)
            + " datagrams_received="
                + std::to_string(c.datagramsReceived)
            + " zero_length_datagrams="
                + std::to_string(c.zeroLengthDatagrams)
            + " would_block="
                + std::to_string(c.wouldBlock)
            + " interrupted="
                + std::to_string(c.interrupted)
            + " receive_errors="
                + std::to_string(c.receiveErrors)
            + " last_receive_errno="
                + std::to_string(c.lastReceiveErrorNumber)
            + " truncated_datagrams="
                + std::to_string(c.truncatedDatagrams)
            + " control_truncated_datagrams="
                + std::to_string(c.controlTruncatedDatagrams)
            + " sender_rejected="
                + std::to_string(c.senderRejected)
            + " rx_queue_overflow_samples="
                + std::to_string(c.rxQueueOverflowSamples)
            + " kernel_queue_drops="
                + std::to_string(c.kernelQueueDrops)
            + " sumo_step_end_parsed="
                + std::to_string(c.sumoStepEndParsed)
            + " sumo_step_end_rejected="
                + std::to_string(c.sumoStepEndRejected)
            + " tls_marker_parsed="
                + std::to_string(c.tlsMarkerParsed)
            + " tls_marker_rejected="
                + std::to_string(c.tlsMarkerRejected)
            + " tls_state_parsed="
                + std::to_string(c.tlsStateParsed)
            + " tls_state_rejected="
                + std::to_string(c.tlsStateRejected)
            + " denm_parsed="
                + std::to_string(c.denmParsed)
            + " denm_rejected="
                + std::to_string(c.denmRejected)
            + " person_parsed="
                + std::to_string(c.personParsed)
            + " person_rejected="
                + std::to_string(c.personRejected)
            + " vehicle_removal_parsed="
                + std::to_string(c.vehicleRemovalParsed)
            + " vehicle_removal_rejected="
                + std::to_string(c.vehicleRemovalRejected)
            + " vehicle_parsed="
                + std::to_string(c.vehicleParsed)
            + " vehicle_rejected="
                + std::to_string(c.vehicleRejected);

        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::INFO,
            "SUMO",
            "INGRESS_SUMMARY",
            "-",
            0,
            0,
            -1,
            summary);

        m_ingressSummaryEmitted = true;
    }

    SumoSocket::Close(m_socketFd);
}
