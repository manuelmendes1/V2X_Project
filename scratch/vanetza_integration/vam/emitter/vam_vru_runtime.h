#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <vanetza/common/position_provider.hpp>

#include "vanetza_integration/context/packet/packet_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"
#include "vanetza_integration/vam/emitter/vam_vru_emitter_endpoint.h"
#include "vanetza_integration/vam/reception/vam_reception_queue.h"
#include "vanetza_integration/vam/replay/vam_replay_context.h"
#include "vanetza_integration/vam/types/vam_input.h"
#include "vanetza_integration/vam/types/vam_message.h"
#include "vanetza_integration/wrappers/vanetza/btp/vanetza_btp_adapter.h"

#include "ns3/address.h"
#include "ns3/packet.h"
#include "ns3/ptr.h"
#include "ns3/socket.h"

namespace vanetza
{
class ManualRuntime;

namespace geonet
{
struct ManagementInformationBase;
using MIB = ManagementInformationBase;
class Router;
}

namespace security
{
class SecurityEntity;
}
}

namespace ns3
{

class ActiveCredentialProvider;
class CredentialMaterialResolver;
class Ns3AccessAdapter;
class Ns3DccAdapter;
struct VehicleCredential;

// Runs the complete VAM stack for one VAM VRU endpoint:
//
//   scheduler -> VamService (encode, sign, BTP) -> GeoNetworking -> 802.11p
//   router -> security verification -> VamRxPipeline (decode, replay,
//   reception, deliver) -> application queue
//
// Credentials are VAM-only tickets issued by the `vehicle-vam` PKI profile.
class VamVruRuntime
{
public:
    VamVruRuntime(
        VamVruEmitterEndpoint& endpoint,
        std::string credentialId,
        std::string credentialCertFile,
        std::string credentialKeyFile,
        std::string pkiRunDirectory);

    ~VamVruRuntime();

    VamVruRuntime(const VamVruRuntime&) = delete;
    VamVruRuntime& operator=(const VamVruRuntime&) = delete;

    bool Initialize();
    void Shutdown();
    bool IsInitialized() const;

    bool Send(
        const std::shared_ptr<PacketContext>& context,
        const vanetza_integration::vam::VamInput& input,
        bool includeLowFrequencyContainer,
        uint8_t trafficClass,
        std::shared_ptr<TxCompletion> completion = {});

    bool TryReceiveVam(
        vanetza_integration::vam::VamMessage& message);

    void ReceivePacket(
        Ptr<Packet> packet,
        const Address& from);

private:
    void OnSocketReceive(Ptr<Socket> socket);
    void HandleVamIndication(
        const VanetzaBtpAdapter::RxData& rx);

    VamVruEmitterEndpoint& m_endpoint;

    std::string m_credentialId;
    std::string m_credentialCertFile;
    std::string m_credentialKeyFile;
    std::string m_pkiRunDirectory;

    std::unique_ptr<VehicleCredential> m_credential;
    std::unique_ptr<ActiveCredentialProvider> m_credentialProvider;
    std::unique_ptr<CredentialMaterialResolver> m_materialResolver;

    std::unique_ptr<vanetza::ManualRuntime> m_runtime;
    std::unique_ptr<vanetza::security::SecurityEntity> m_securityEntity;
    std::unique_ptr<vanetza::geonet::MIB> m_mib;
    std::unique_ptr<vanetza::geonet::Router> m_router;
    std::unique_ptr<vanetza::PositionProvider> m_position;
    std::unique_ptr<Ns3AccessAdapter> m_access;
    std::unique_ptr<Ns3DccAdapter> m_dccAdapter;
    std::unique_ptr<VanetzaBtpAdapter> m_btpAdapter;

    VamReplayContext m_replay;
    VamReceptionQueue m_reception;

    bool m_initialized = false;
};

} // namespace ns3
