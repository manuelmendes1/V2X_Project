#include "vanetza_integration/context/simulation_context/simulation_context.h"

#include <iostream>
#include <string>

int main()
{
    std::string error;
    if (!SimulationContext::ConfigureItsTime("2026-10-22T10:00:00", error) ||
        !SimulationContext::itsEpoch.has_value())
    {
        std::cerr << "configure failed: " << error << '\n';
        return 1;
    }

    bool ok = SimulationContext::itsEpoch->time_since_epoch().count() ==
        719748005000000LL;
    const auto previous = *SimulationContext::itsEpoch;

    ok &= !SimulationContext::ConfigureItsTime("invalid", error);
    ok &= SimulationContext::itsEpoch.has_value();
    ok &= *SimulationContext::itsEpoch == previous;

    SimulationContext::ClearItsTime();
    ok &= !SimulationContext::itsEpoch.has_value();
    ok &= SimulationContext::itsStartTime.empty();

    std::cout << (ok ? "SIMULATION_CONTEXT_ITS_TIME=PASS\n"
                      : "SIMULATION_CONTEXT_ITS_TIME=FAIL\n");
    return ok ? 0 : 1;
}
