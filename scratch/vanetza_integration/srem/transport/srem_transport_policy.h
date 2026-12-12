#pragma once

#include <cstdint>

#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_request.h"

namespace ns3
{

constexpr std::uint16_t kSremBtpPort = 2007;
constexpr std::uint32_t kSremItsAid = 140;

inline BtpTxRequest MakeSremBtpRequest()
{
    BtpTxRequest request{};
    request.destinationPort = kSremBtpPort;
    request.destinationPortInfo = 0;
    request.transport = BtpTransportType::SHB;
    request.communicationProfile = BtpCommunicationProfile::ITS_G5;
    request.itsAid = kSremItsAid;
    request.trafficClass = 0;
    request.destinationArea.reset();
    return request;
}

} // namespace ns3
