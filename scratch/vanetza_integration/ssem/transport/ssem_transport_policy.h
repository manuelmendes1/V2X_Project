#pragma once

#include <cstdint>

#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_request.h"

namespace ns3
{

constexpr std::uint16_t kSsemBtpPort = 2008;
constexpr std::uint32_t kSsemItsAid = 637;

inline BtpTxRequest MakeSsemBtpRequest()
{
    BtpTxRequest request{};
    request.destinationPort = kSsemBtpPort;
    request.destinationPortInfo = 0;
    request.transport = BtpTransportType::SHB;
    request.communicationProfile = BtpCommunicationProfile::ITS_G5;
    request.itsAid = kSsemItsAid;
    request.trafficClass = 0;
    request.destinationArea.reset();
    return request;
}

} // namespace ns3
