#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace ns3
{

struct SumoSremRequestDatagram
{
    std::uint64_t timestampUs{0};
    std::string tlsId;
    std::uint32_t linkIndex{0};
    std::uint16_t role{0};
    std::uint8_t requestType{0};
    std::optional<std::uint32_t> etaMinute;
    std::optional<std::uint16_t> etaSecond;
    std::optional<std::uint16_t> durationMs;
};

class SumoSremRequestParser
{
public:
    static std::unique_ptr<SumoSremRequestDatagram>
    Parse(const std::string& message);
};

} // namespace ns3
