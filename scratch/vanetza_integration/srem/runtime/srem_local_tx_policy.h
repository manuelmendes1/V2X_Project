#pragma once

#include <chrono>
#include <cstdint>

namespace ns3
{

// Local transport attempts are independent of protocol-level SREM retries.
// maxAttempts includes the initial attempt.
struct SremLocalTxPolicy
{
    std::uint32_t maxAttempts{1};
    std::chrono::microseconds retryDelay{0};
};

} // namespace ns3
