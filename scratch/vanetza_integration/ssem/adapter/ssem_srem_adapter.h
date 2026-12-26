#pragma once

#include "vanetza_integration/srem/types/srem_message.h"
#include "vanetza_integration/ssem/registry/ssem_request_registry.h"

namespace ns3
{

// Converts a cryptographically verified SREM message into neutral registry
// commands. Validation duplicates the SREM RX boundary so a test path cannot
// bypass security, AID, SSP, identity, timestamp or request-list checks.
class SsemSremAdapter final : public ISremRequestConsumer
{
public:
    explicit SsemSremAdapter(SsemRequestRegistry& registry);

    SsemRegistryVerdict Submit(
        const SremMessage& request,
        const SremReceiveMetadata& metadata);

    bool OnSrem(
        const SremMessage& message,
        const SremReceiveMetadata& metadata) override;

private:
    SsemRequestRegistry& m_registry;
};

} // namespace ns3
