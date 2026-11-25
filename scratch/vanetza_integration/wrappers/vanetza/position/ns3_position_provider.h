#pragma once

#include <vanetza/common/clock.hpp>
#include <vanetza/common/position_provider.hpp>

namespace ns3 {

    class VehicleState;

    class Ns3PositionProvider : public vanetza::PositionProvider {

        public:
            explicit Ns3PositionProvider(
               VehicleState& vehicle,
               vanetza::Clock::time_point itsStartTime = {});
            const vanetza::PositionFix& position_fix() override;   // <-- const&

        private:
            VehicleState& m_vehicle;
           vanetza::Clock::time_point m_itsStartTime{};
            vanetza::PositionFix m_fix;   // <-- membro para poder retornar referência
    };

} // namespace ns3
