#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_request.h"
#include "vanetza_integration/ssem/replay/ssem_replay_context.h"

#include <ns3/packet.h>
#include <ns3/ptr.h>

// CpmMessage is defined in the global namespace by cpm_message.h.
struct CpmMessage;

namespace vanetza_integration
{
namespace vam
{
struct VamMessage;
}
}

namespace ns3
{

class VehicleState;
class VanetzaGeoNetAdapter;

struct PacketContext;
struct SremMessage;

/**
 * @brief Runtime integration layer between ns-3 and the Vanetza wrapper.
 *
 * VanetzaRuntime is an orchestration layer.
 *
 * It owns:
 *
 *   - the authoritative VehicleState reference
 *   - PacketContext / RX bridge coordination
 *   - the VanetzaGeoNetAdapter
 *
 * All direct Vanetza protocol/runtime objects are owned by
 * VanetzaGeoNetAdapter.
 */
class VanetzaRuntime
{
public:

    explicit VanetzaRuntime(
        VehicleState& vehicle);

    ~VanetzaRuntime();

    VanetzaRuntime(
        const VanetzaRuntime&) = delete;

    VanetzaRuntime& operator=(
        const VanetzaRuntime&) = delete;

    VanetzaRuntime(
        VanetzaRuntime&&) = delete;

    VanetzaRuntime& operator=(
        VanetzaRuntime&&) = delete;

    bool Initialize();

    void Shutdown();

    bool IsInitialized() const;

    // Retrieve one validated CPM message from the application-facing queue.
    // Returns false when no CPM message is waiting.
    bool TryReceiveCpm(CpmMessage& message);

    // Retrieve one validated VAM message from the application-facing queue.
    // Returns false when no VAM message is waiting.
    bool TryReceiveVam(
        vanetza_integration::vam::VamMessage& message);


    VehicleState& Vehicle();

    bool PrepareTx();

    // Rotate the active DENM credential for this vehicle.
    // Returns false when the runtime is not initialized or when rotation
    // cannot be applied.
    bool RotateDenmCredential();

    void ReceivePacket(
        Ptr<Packet> packet,
        const Address& from);

    bool SendBtpB(
        PacketContext& context,
        const BtpTxRequest& request,
        const std::vector<uint8_t>& payload);

    bool SendBtpB(
        PacketContext& context,
        uint16_t destinationPort,
        const std::vector<uint8_t>& payload);

    // Opt-in SSEM responder: a delivered SREM request is answered with a
    // correlated SSEM status over BTP 2008 / AID 637. Disabled by default
    // so existing scenarios keep their previous behaviour.
    void SetSsemResponderEnabled(bool enabled);
    bool SsemResponderEnabled() const;

private:

    bool RespondWithSsem(const SremMessage& request);

    VehicleState& m_vehicle;

    // Vehicle-originated TX policy; RX is independent.
    bool m_txEnabled = true;

    // SSEM responder policy and its local status sequence.
    bool m_ssemResponderEnabled = false;
    std::uint16_t m_ssemStatusSequence = 0;

    // Per-runtime SSEM replay state (message and intersection levels).
    SsemReplayContext m_ssemReplay;

    bool m_initialized = false;

    std::unique_ptr<VanetzaGeoNetAdapter>
        m_geonet;
};

} // namespace ns3
