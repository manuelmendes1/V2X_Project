#include "sumo_traffic_light_parser.h"

#include <system_error>

#include <string_view>

#include <charconv>

#include <array>

#include <algorithm>

#include <cmath>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace ns3 {

namespace {

bool
ParseUnsigned(
    const std::string& token,
    uint32_t& value)
{
    if (token.empty()) {
        return false;
    }

    errno = 0;

    char* end = nullptr;

    const unsigned long parsed =
        std::strtoul(token.c_str(), &end, 10);

    if (errno != 0 ||
        end == token.c_str() ||
        *end != '\0' ||
        parsed > std::numeric_limits<uint32_t>::max()) {
        return false;
    }

    value = static_cast<uint32_t>(parsed);
    return true;
}

bool
ParseSigned(
    const std::string& token,
    int32_t& value)
{
    if (token.empty()) {
        return false;
    }

    errno = 0;

    char* end = nullptr;

    const long parsed =
        std::strtol(token.c_str(), &end, 10);

    if (errno != 0 ||
        end == token.c_str() ||
        *end != '\0' ||
        parsed < std::numeric_limits<int32_t>::min() ||
        parsed > std::numeric_limits<int32_t>::max()) {
        return false;
    }

    value = static_cast<int32_t>(parsed);
    return true;
}

bool
ParseNonNegativeDouble(
    const std::string& token,
    double& value)
{
    if (token.empty()) {
        return false;
    }

    errno = 0;

    char* end = nullptr;

    const double parsed =
        std::strtod(token.c_str(), &end);

    if (errno != 0 ||
        end == token.c_str() ||
        *end != '\0' ||
        !std::isfinite(parsed) ||
        parsed < 0.0) {
        return false;
    }

    value = parsed;
    return true;
}

bool
IsValidRawState(const std::string& token)
{
    if (token.size() != 1) {
        return false;
    }

    const unsigned char c =
        static_cast<unsigned char>(token[0]);

    return !std::isspace(c);
}

} // namespace

std::unique_ptr<SumoTrafficLightState>
SumoTrafficLightParser::Parse(const std::string& message)
{
    std::stringstream ss(message);
    std::string token;

    auto state =
        std::make_unique<SumoTrafficLightState>();

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (token != "SUMO_TLS") {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (token.empty()) {
        return nullptr;
    }

    state->trafficLightId = token;

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseUnsigned(token, state->linkIndex)) {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!IsValidRawState(token)) {
        return nullptr;
    }

    state->rawState = token[0];

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseUnsigned(token, state->phaseIndex)) {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseNonNegativeDouble(token, state->phaseDuration)) {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseNonNegativeDouble(token, state->nextSwitch)) {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseSigned(token, state->programId)) {
        return nullptr;
    }

    if (!std::getline(ss, token, ',')) {
        return nullptr;
    }

    if (!ParseNonNegativeDouble(token, state->simulationTime)) {
        return nullptr;
    }

    // A valid record contains exactly the 9 fields of the contract.
    if (std::getline(ss, token, ',')) {
        return nullptr;
    }

    return state;
}


std::unique_ptr<SumoTrafficLightStepComplete>
SumoTrafficLightParser::ParseStepComplete(
    const std::string& message)
{
    // The marker has exactly four CSV fields. Counting delimiters also
    // rejects trailing commas and extra fields.
    if (std::count(message.begin(), message.end(), ',') != 3)
    {
        return nullptr;
    }

    std::array<std::string_view, 4> fields{};
    std::size_t offset = 0;

    for (std::size_t index = 0; index < 3; ++index)
    {
        const auto comma = message.find(',', offset);
        if (comma == std::string::npos)
        {
            return nullptr;
        }

        fields[index] = std::string_view(message).substr(
            offset, comma - offset);
        offset = comma + 1;
    }

    fields[3] = std::string_view(message).substr(offset);

    if (fields[0] != "SUMO_TLS_STEP_END" ||
        fields[1].empty() ||
        fields[2].empty() ||
        fields[3].empty())
    {
        return nullptr;
    }

    std::uint64_t timestampUs = 0;
    const auto timestampResult = std::from_chars(
        fields[2].data(),
        fields[2].data() + fields[2].size(),
        timestampUs);

    if (timestampResult.ec != std::errc{} ||
        timestampResult.ptr != fields[2].data() + fields[2].size())
    {
        return nullptr;
    }

    std::uint32_t expectedLinkCount = 0;
    const auto countResult = std::from_chars(
        fields[3].data(),
        fields[3].data() + fields[3].size(),
        expectedLinkCount);

    if (countResult.ec != std::errc{} ||
        countResult.ptr != fields[3].data() + fields[3].size() ||
        expectedLinkCount == 0 ||
        expectedLinkCount > 256)
    {
        return nullptr;
    }

    auto result = std::make_unique<SumoTrafficLightStepComplete>();
    result->trafficLightId = std::string(fields[1]);
    result->timestampUs = timestampUs;
    result->expectedLinkCount = expectedLinkCount;

    return result;
}

} // namespace ns3
