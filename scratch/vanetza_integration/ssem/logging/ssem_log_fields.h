#pragma once

#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "vanetza_integration/ssem/types/ssem_message.h"

namespace ns3
{

// SSEM protocolVersion in the ITS PDU header (TS 103 301 V2.3.1, 8.3).
constexpr std::uint8_t kSsemProtocolVersion = 2;

inline const char*
SsemResponseStatusName(SsemResponseStatus status) noexcept
{
    switch (status)
    {
        case SsemResponseStatus::Unknown:
            return "unknown";
        case SsemResponseStatus::Requested:
            return "requested";
        case SsemResponseStatus::Processing:
            return "processing";
        case SsemResponseStatus::WatchOtherTraffic:
            return "watch_other_traffic";
        case SsemResponseStatus::Granted:
            return "granted";
        case SsemResponseStatus::Rejected:
            return "rejected";
        case SsemResponseStatus::MaxPresence:
            return "max_presence";
        case SsemResponseStatus::ReserviceLocked:
            return "reservice_locked";
    }

    return "extension";
}

struct SsemLogSummary
{
    std::size_t intersections{0};
    std::size_t responses{0};
    std::size_t extensionStatuses{0};
    std::size_t statusCounts[8]{};
};

inline SsemLogSummary
SummarizeSsemMessage(const SsemMessage& message)
{
    SsemLogSummary summary;
    summary.intersections = message.statuses.size();

    for (const auto& status : message.statuses)
    {
        summary.responses += status.packages.size();

        for (const auto& package : status.packages)
        {
            const auto value =
                static_cast<std::uint8_t>(package.status);

            if (value < 8U)
            {
                ++summary.statusCounts[value];
            }
            else
            {
                ++summary.extensionStatuses;
            }
        }
    }

    return summary;
}

inline std::string
SsemStatusHistogram(const SsemMessage& message)
{
    const SsemLogSummary summary = SummarizeSsemMessage(message);
    std::ostringstream out;
    bool first = true;

    for (std::uint8_t value = 0; value < 8U; ++value)
    {
        if (summary.statusCounts[value] == 0)
        {
            continue;
        }

        if (!first)
        {
            out << ',';
        }
        first = false;

        out << SsemResponseStatusName(
                   static_cast<SsemResponseStatus>(value))
            << ':' << summary.statusCounts[value];
    }

    if (summary.extensionStatuses > 0)
    {
        if (!first)
        {
            out << ',';
        }
        out << "extension:" << summary.extensionStatuses;
    }

    return out.str();
}

inline std::string
SsemStatusSequences(const SsemMessage& message)
{
    std::ostringstream out;

    for (std::size_t index = 0; index < message.statuses.size(); ++index)
    {
        if (index != 0)
        {
            out << ',';
        }

        out << static_cast<unsigned>(
            message.statuses[index].sequenceNumber);
    }

    return out.str();
}

template <typename T>
inline void
AddUniqueSsemLogValue(std::vector<T>& values, T value)
{
    for (const T existing : values)
    {
        if (existing == value)
        {
            return;
        }
    }

    values.push_back(value);
}

inline std::string
SsemMessageLogFields(const SsemMessage& message)
{
    const SsemLogSummary summary = SummarizeSsemMessage(message);
    std::ostringstream out;

    out << "protocol_version="
        << static_cast<unsigned>(kSsemProtocolVersion)
        << " ssm_sequence="
        << static_cast<unsigned>(
               message.sequenceNumber.value_or(0))
        << " intersection_count=" << summary.intersections
        << " response_count=" << summary.responses
        << " status_histogram=" << SsemStatusHistogram(message)
        << " status_sequences=" << SsemStatusSequences(message);

    std::vector<std::uint32_t> stations;
    std::vector<std::uint8_t> requestIds;
    std::vector<std::uint8_t> requestSequences;
    std::size_t requesterPackages = 0;

    for (const auto& status : message.statuses)
    {
        for (const auto& package : status.packages)
        {
            if (!package.requester.has_value())
            {
                continue;
            }

            ++requesterPackages;
            AddUniqueSsemLogValue(
                stations,
                package.requester->stationId);
            AddUniqueSsemLogValue(
                requestIds,
                package.requester->requestId);
            AddUniqueSsemLogValue(
                requestSequences,
                package.requester->sequenceNumber);
        }
    }

    out << " requester_packages=" << requesterPackages;

    if (stations.size() == 1)
    {
        out << " requester_station=" << stations.front();
    }
    else if (stations.size() > 1)
    {
        out << " requester_stations=";
        for (std::size_t index = 0; index < stations.size(); ++index)
        {
            if (index != 0)
            {
                out << ',';
            }
            out << stations[index];
        }
    }
    if (requestIds.size() == 1)
    {
        out << " request_id="
            << static_cast<unsigned>(requestIds.front());
    }
    else if (requestIds.size() > 1)
    {
        out << " request_ids=";
        for (std::size_t index = 0; index < requestIds.size(); ++index)
        {
            if (index != 0)
            {
                out << ',';
            }
            out << static_cast<unsigned>(requestIds[index]);
        }
    }
    if (requestSequences.size() == 1)
    {
        out << " request_sequence="
            << static_cast<unsigned>(requestSequences.front());
    }
    else if (requestSequences.size() > 1)
    {
        out << " request_sequences=";
        for (std::size_t index = 0;
             index < requestSequences.size();
             ++index)
        {
            if (index != 0)
            {
                out << ',';
            }
            out << static_cast<unsigned>(
                requestSequences[index]);
        }
    }

    return out.str();
}

} // namespace ns3
