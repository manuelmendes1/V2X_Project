#include "vanetza_integration/cpm/emitter/cpm_rsu_position_provider.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/context/its_time/its_time_converter.h"

#include <chrono>
#include <stdexcept>

#include <ns3/simulator.h>

#include <vanetza/common/clock.hpp>
#include <vanetza/units/angle.hpp>

namespace ns3
{

CpmRsuPositionProvider::CpmRsuPositionProvider(
    double latitudeDeg,
    double longitudeDeg)
    : m_latitudeDeg(latitudeDeg),
      m_longitudeDeg(longitudeDeg)
{
}

const vanetza::PositionFix&
CpmRsuPositionProvider::position_fix()
{
    const auto nowUs = Simulator::Now().GetMicroSeconds();
    ItsTimestamp timestamp{};
    std::string error;
    if (!SimulationContext::itsEpoch.has_value() || nowUs < 0 ||
        !ItsTimeConverter::Resolve(
            *SimulationContext::itsEpoch, nowUs, timestamp, error))
    {
        throw std::runtime_error("Cannot resolve CPM position timestamp: " + error);
    }
    m_fix.timestamp = vanetza::Clock::time_point{
        std::chrono::microseconds(timestamp.microsecondsIts)};

    m_fix.latitude =
        vanetza::units::GeoAngle::from_value(m_latitudeDeg);

    m_fix.longitude =
        vanetza::units::GeoAngle::from_value(m_longitudeDeg);

    m_fix.confidence = vanetza::PositionConfidence();

    return m_fix;
}

} // namespace ns3
