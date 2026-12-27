#include "vanetza_integration/ssem/source/ssem_sumo_profile.h"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <utility>

namespace ns3
{
namespace
{

struct JsonValue
{
    enum class Type
    {
        Null,
        Boolean,
        Number,
        String,
        Array,
        Object
    };

    Type type{Type::Null};
    bool boolean{false};
    std::int64_t number{0};
    std::string string;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;

    const JsonValue* Find(const std::string& key) const
    {
        if (type != Type::Object)
        {
            return nullptr;
        }
        const auto found = object.find(key);
        return found == object.end() ? nullptr : &found->second;
    }
};

class JsonParser
{
public:
    explicit JsonParser(const std::string& input)
        : m_input(input)
    {
    }

    bool Parse(JsonValue& output)
    {
        SkipWhitespace();
        if (!ParseValue(output, 0))
        {
            return false;
        }
        SkipWhitespace();
        if (m_position != m_input.size())
        {
            return Fail("trailing_json_data");
        }
        return true;
    }

    const std::string& Error() const noexcept
    {
        return m_error;
    }

private:
    static constexpr int kMaximumDepth = 64;

    bool Fail(const std::string& error)
    {
        if (m_error.empty())
        {
            m_error = error;
        }
        return false;
    }

    void SkipWhitespace()
    {
        while (m_position < m_input.size() &&
               (m_input[m_position] == ' ' ||
                m_input[m_position] == '\t' ||
                m_input[m_position] == '\n' ||
                m_input[m_position] == '\r'))
        {
            ++m_position;
        }
    }

    bool ParseValue(JsonValue& output, int depth)
    {
        if (depth > kMaximumDepth)
        {
            return Fail("json_nesting_too_deep");
        }
        SkipWhitespace();
        if (m_position >= m_input.size())
        {
            return Fail("unexpected_json_end");
        }

        const char current = m_input[m_position];
        if (current == '{')
        {
            return ParseObject(output, depth + 1);
        }
        if (current == '[')
        {
            return ParseArray(output, depth + 1);
        }
        if (current == '"')
        {
            output = JsonValue{};
            output.type = JsonValue::Type::String;
            return ParseString(output.string);
        }
        if (current == 't' && MatchLiteral("true"))
        {
            output = JsonValue{};
            output.type = JsonValue::Type::Boolean;
            output.boolean = true;
            return true;
        }
        if (current == 'f' && MatchLiteral("false"))
        {
            output = JsonValue{};
            output.type = JsonValue::Type::Boolean;
            output.boolean = false;
            return true;
        }
        if (current == 'n' && MatchLiteral("null"))
        {
            output = JsonValue{};
            output.type = JsonValue::Type::Null;
            return true;
        }
        if (current == '-' || (current >= '0' && current <= '9'))
        {
            return ParseNumber(output);
        }
        return Fail("invalid_json_value");
    }

    bool MatchLiteral(const char* literal)
    {
        const std::size_t length = std::char_traits<char>::length(literal);
        if (m_input.compare(m_position, length, literal) != 0)
        {
            return false;
        }
        m_position += length;
        return true;
    }

    bool ParseString(std::string& output)
    {
        if (m_position >= m_input.size() || m_input[m_position] != '"')
        {
            return Fail("expected_json_string");
        }
        ++m_position;
        output.clear();

        while (m_position < m_input.size())
        {
            const char current = m_input[m_position++];
            if (current == '"')
            {
                return true;
            }
            if (current == '\\')
            {
                if (m_position >= m_input.size())
                {
                    return Fail("unterminated_json_escape");
                }
                const char escaped = m_input[m_position++];
                switch (escaped)
                {
                    case '"':
                    case '\\':
                    case '/':
                        output += escaped;
                        break;
                    case 'b':
                        output += '\b';
                        break;
                    case 'f':
                        output += '\f';
                        break;
                    case 'n':
                        output += '\n';
                        break;
                    case 'r':
                        output += '\r';
                        break;
                    case 't':
                        output += '\t';
                        break;
                    default:
                        return Fail("unsupported_json_escape");
                }
            }
            else
            {
                output += current;
            }
        }
        return Fail("unterminated_json_string");
    }

    bool ParseNumber(JsonValue& output)
    {
        const std::size_t start = m_position;
        if (m_input[m_position] == '-')
        {
            ++m_position;
        }
        if (m_position >= m_input.size() ||
            m_input[m_position] < '0' || m_input[m_position] > '9')
        {
            return Fail("invalid_json_number");
        }
        while (m_position < m_input.size() &&
               m_input[m_position] >= '0' &&
               m_input[m_position] <= '9')
        {
            ++m_position;
        }
        if (m_position < m_input.size() &&
            (m_input[m_position] == '.' ||
             m_input[m_position] == 'e' ||
             m_input[m_position] == 'E'))
        {
            return Fail("non_integer_json_number");
        }

        try
        {
            const std::string text =
                m_input.substr(start, m_position - start);
            std::size_t consumed = 0;
            const long long value = std::stoll(text, &consumed, 10);
            if (consumed != text.size())
            {
                return Fail("invalid_json_number");
            }
            output = JsonValue{};
            output.type = JsonValue::Type::Number;
            output.number = static_cast<std::int64_t>(value);
            return true;
        }
        catch (...)
        {
            return Fail("invalid_json_number");
        }
    }

    bool ParseArray(JsonValue& output, int depth)
    {
        output = JsonValue{};
        output.type = JsonValue::Type::Array;
        ++m_position; // '['
        SkipWhitespace();
        if (m_position < m_input.size() && m_input[m_position] == ']')
        {
            ++m_position;
            return true;
        }

        while (true)
        {
            JsonValue element;
            if (!ParseValue(element, depth))
            {
                return false;
            }
            output.array.push_back(std::move(element));
            SkipWhitespace();
            if (m_position >= m_input.size())
            {
                return Fail("unterminated_json_array");
            }
            if (m_input[m_position] == ',')
            {
                ++m_position;
                continue;
            }
            if (m_input[m_position] == ']')
            {
                ++m_position;
                return true;
            }
            return Fail("invalid_json_array_separator");
        }
    }

    bool ParseObject(JsonValue& output, int depth)
    {
        output = JsonValue{};
        output.type = JsonValue::Type::Object;
        ++m_position; // '{'
        SkipWhitespace();
        if (m_position < m_input.size() && m_input[m_position] == '}')
        {
            ++m_position;
            return true;
        }

        while (true)
        {
            SkipWhitespace();
            std::string key;
            if (!ParseString(key))
            {
                return false;
            }
            SkipWhitespace();
            if (m_position >= m_input.size() || m_input[m_position] != ':')
            {
                return Fail("expected_json_colon");
            }
            ++m_position;

            JsonValue value;
            if (!ParseValue(value, depth))
            {
                return false;
            }
            if (!output.object.emplace(std::move(key), std::move(value)).second)
            {
                return Fail("duplicate_json_key");
            }

            SkipWhitespace();
            if (m_position >= m_input.size())
            {
                return Fail("unterminated_json_object");
            }
            if (m_input[m_position] == ',')
            {
                ++m_position;
                continue;
            }
            if (m_input[m_position] == '}')
            {
                ++m_position;
                return true;
            }
            return Fail("invalid_json_object_separator");
        }
    }

    const std::string& m_input;
    std::size_t m_position{0};
    std::string m_error;
};

bool ReadInteger(
    const JsonValue& object,
    const std::string& key,
    std::int64_t minimum,
    std::int64_t maximum,
    std::int64_t& output,
    std::string& error,
    bool required = true)
{
    const JsonValue* value = object.Find(key);
    if (value == nullptr)
    {
        if (required)
        {
            error = "missing_field:" + key;
        }
        return !required;
    }
    if (value->type != JsonValue::Type::Number ||
        value->number < minimum || value->number > maximum)
    {
        error = "invalid_field:" + key;
        return false;
    }
    output = value->number;
    return true;
}

bool ParseLink(
    const std::string& key,
    const JsonValue& value,
    SsemSumoLinkProfile& output,
    std::string& error)
{
    std::int64_t linkIndex = 0;
    try
    {
        std::size_t consumed = 0;
        linkIndex = std::stoll(key, &consumed, 10);
        if (consumed != key.size())
        {
            error = "invalid_link_index_key";
            return false;
        }
    }
    catch (...)
    {
        error = "invalid_link_index_key";
        return false;
    }

    if (linkIndex < 0 || linkIndex > 255)
    {
        error = "invalid_link_index_key";
        return false;
    }
    if (value.type != JsonValue::Type::Object)
    {
        error = "invalid_link_object";
        return false;
    }

    std::int64_t inboundLane = 0;
    if (!ReadInteger(
            value, "inbound_lane", 0, 255, inboundLane, error))
    {
        return false;
    }

    output.linkIndex = static_cast<std::uint8_t>(linkIndex);
    output.inboundLane = static_cast<std::uint8_t>(inboundLane);
    output.outboundLane.reset();
    if (value.Find("outbound_lane") != nullptr &&
        value.Find("outbound_lane")->type != JsonValue::Type::Null)
    {
        std::int64_t outboundLane = 0;
        if (!ReadInteger(
                value, "outbound_lane", 0, 255, outboundLane, error))
        {
            return false;
        }
        output.outboundLane = static_cast<std::uint8_t>(outboundLane);
    }
    return true;
}

bool ParseTrafficLight(
    const std::string& tlsId,
    const JsonValue& value,
    SsemSumoTrafficLightProfile& output,
    std::string& error)
{
    if (value.type != JsonValue::Type::Object)
    {
        error = "invalid_traffic_light_object";
        return false;
    }

    output = SsemSumoTrafficLightProfile{};
    output.tlsId = tlsId;

    std::int64_t intersectionId = 0;
    if (!ReadInteger(
            value, "intersection_id", 0, 65535, intersectionId, error))
    {
        return false;
    }
    output.intersectionId = static_cast<std::uint16_t>(intersectionId);

    if (value.Find("region") != nullptr &&
        value.Find("region")->type != JsonValue::Type::Null)
    {
        std::int64_t region = 0;
        if (!ReadInteger(value, "region", 0, 65535, region, error))
        {
            return false;
        }
        output.region = static_cast<std::uint16_t>(region);
    }

    output.revision.reset();
    if (value.Find("revision") != nullptr &&
        value.Find("revision")->type != JsonValue::Type::Null)
    {
        std::int64_t revision = 0;
        if (!ReadInteger(value, "revision", 0, 255, revision, error))
        {
            return false;
        }
        output.revision = static_cast<std::uint8_t>(revision);
    }

    const JsonValue* links = value.Find("links");
    if (links == nullptr || links->type != JsonValue::Type::Object ||
        links->object.empty())
    {
        error = "missing_or_empty_links";
        return false;
    }
    for (const auto& [key, linkValue] : links->object)
    {
        SsemSumoLinkProfile link;
        if (!ParseLink(key, linkValue, link, error))
        {
            return false;
        }
        for (const auto& [existingIndex, existing] : output.links)
        {
            (void)existingIndex;
            if (existing.inboundLane == link.inboundLane &&
                existing.outboundLane == link.outboundLane)
            {
                error = "duplicate_lane_pair";
                return false;
            }
        }
        if (!output.links.emplace(link.linkIndex, link).second)
        {
            error = "duplicate_link_index";
            return false;
        }
    }

    const JsonValue* lanes = value.Find("lanes");
    if (lanes == nullptr || lanes->type != JsonValue::Type::Object ||
        lanes->object.empty())
    {
        error = "missing_or_empty_lanes";
        return false;
    }
    for (const auto& [key, laneValue] : lanes->object)
    {
        std::int64_t laneNumber = 0;
        try
        {
            std::size_t consumed = 0;
            laneNumber = std::stoll(key, &consumed, 10);
            if (consumed != key.size())
            {
                error = "invalid_lane_key";
                return false;
            }
        }
        catch (...)
        {
            error = "invalid_lane_key";
            return false;
        }
        if (laneNumber < 0 || laneNumber > 255 ||
            laneValue.type != JsonValue::Type::Object)
        {
            error = "invalid_lane_object";
            return false;
        }
        if (laneValue.Find("signal_group") != nullptr)
        {
            error = "lane_signal_group_unsupported";
            return false;
        }

        SsemSumoLaneProfile lane;
        lane.lane = static_cast<std::uint8_t>(laneNumber);
        if (const auto* movement = laneValue.Find("movement"))
        {
            if (movement->type != JsonValue::Type::String ||
                movement->string.empty())
            {
                error = "invalid_lane_movement";
                return false;
            }
            lane.movement = movement->string;
        }
        if (!output.lanes.emplace(lane.lane, lane).second)
        {
            error = "duplicate_lane";
            return false;
        }
    }

    for (const auto& [linkIndex, link] : output.links)
    {
        (void)linkIndex;
        if (output.lanes.find(link.inboundLane) == output.lanes.end())
        {
            error = "link_inbound_lane_unmapped";
            return false;
        }
        if (link.outboundLane.has_value() &&
            output.lanes.find(*link.outboundLane) == output.lanes.end())
        {
            error = "link_outbound_lane_unmapped";
            return false;
        }
    }

    return true;
}

} // namespace

bool
SsemSumoProfile::LoadFromJson(
    const std::string& json,
    SsemSumoProfile& output,
    std::string& error)
{
    output = SsemSumoProfile{};
    error.clear();

    JsonValue root;
    JsonParser parser(json);
    if (!parser.Parse(root))
    {
        error = parser.Error();
        return false;
    }
    if (root.type != JsonValue::Type::Object)
    {
        error = "profile_not_object";
        return false;
    }

    std::int64_t version = 0;
    if (!ReadInteger(root, "profile_version", 0, 255, version, error) ||
        version != 2)
    {
        if (error.empty())
        {
            error = "unsupported_profile_version";
        }
        return false;
    }

    const auto* kind = root.Find("profile_kind");
    if (kind == nullptr || kind->type != JsonValue::Type::String ||
        kind->string.empty())
    {
        error = "missing_profile_kind";
        return false;
    }
    output.profileKind = kind->string;

    const auto* roles = root.Find("roles");
    if (roles == nullptr || roles->type != JsonValue::Type::Array ||
        roles->array.empty())
    {
        error = "missing_or_empty_roles";
        return false;
    }
    for (const auto& roleValue : roles->array)
    {
        if (roleValue.type != JsonValue::Type::Number ||
            roleValue.number < 0 || roleValue.number > 65535)
        {
            error = "invalid_role";
            return false;
        }
        const auto role = static_cast<std::uint16_t>(roleValue.number);
        if (std::find(output.roles.begin(), output.roles.end(), role) !=
            output.roles.end())
        {
            error = "duplicate_role";
            return false;
        }
        output.roles.push_back(role);
    }

    const auto* window = root.Find("service_window_ms");
    if (window == nullptr || window->type != JsonValue::Type::Object)
    {
        error = "missing_service_window";
        return false;
    }
    std::int64_t windowStart = 0;
    std::int64_t windowEnd = 0;
    if (!ReadInteger(
            *window, "start", 0, std::numeric_limits<std::int32_t>::max(),
            windowStart, error) ||
        !ReadInteger(
            *window, "end", 0, std::numeric_limits<std::int32_t>::max(),
            windowEnd, error))
    {
        return false;
    }
    if (windowEnd < windowStart)
    {
        error = "invalid_service_window";
        return false;
    }
    output.serviceWindow = SsemSumoServiceWindow{
        static_cast<std::uint64_t>(windowStart),
        static_cast<std::uint64_t>(windowEnd)};

    const auto* trafficLights = root.Find("traffic_lights");
    if (trafficLights == nullptr ||
        trafficLights->type != JsonValue::Type::Object ||
        trafficLights->object.empty())
    {
        error = "missing_or_empty_traffic_lights";
        return false;
    }
    for (const auto& [tlsId, tlsValue] : trafficLights->object)
    {
        if (tlsId.empty())
        {
            error = "empty_tls_id";
            return false;
        }
        SsemSumoTrafficLightProfile trafficLight;
        if (!ParseTrafficLight(tlsId, tlsValue, trafficLight, error))
        {
            return false;
        }
        if (!output.trafficLights.emplace(tlsId, std::move(trafficLight)).second)
        {
            error = "duplicate_tls_id";
            return false;
        }
    }

    return true;
}

bool
SsemSumoProfile::LoadFromFile(
    const std::string& path,
    SsemSumoProfile& output,
    std::string& error)
{
    std::ifstream stream(path);
    if (!stream.is_open())
    {
        error = "profile_file_unreadable";
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return LoadFromJson(buffer.str(), output, error);
}

bool
SsemSumoProfile::HasRole(std::uint16_t role) const noexcept
{
    return std::find(roles.begin(), roles.end(), role) != roles.end();
}

std::uint8_t
SsemSumoProfile::RolePriorityRank(std::uint16_t role) const noexcept
{
    const auto found = std::find(roles.begin(), roles.end(), role);
    if (found == roles.end())
    {
        return static_cast<std::uint8_t>(
            std::min<std::size_t>(roles.size(), 255U));
    }
    const auto rank = static_cast<std::size_t>(
        std::distance(roles.begin(), found));
    return static_cast<std::uint8_t>(
        std::min<std::size_t>(rank, 255U));
}

const SsemSumoTrafficLightProfile*
SsemSumoProfile::FindTrafficLight(const std::string& tlsId) const noexcept
{
    const auto found = trafficLights.find(tlsId);
    return found == trafficLights.end() ? nullptr : &found->second;
}

const SsemSumoLaneProfile*
SsemSumoProfile::FindLane(
    const SsemSumoTrafficLightProfile& trafficLight,
    std::uint8_t lane) const noexcept
{
    const auto found = trafficLight.lanes.find(lane);
    return found == trafficLight.lanes.end() ? nullptr : &found->second;
}

const SsemSumoLinkProfile*
SsemSumoProfile::FindLink(
    const SsemSumoTrafficLightProfile& trafficLight,
    std::uint8_t linkIndex) const noexcept
{
    const auto found = trafficLight.links.find(linkIndex);
    return found == trafficLight.links.end() ? nullptr : &found->second;
}

} // namespace ns3
