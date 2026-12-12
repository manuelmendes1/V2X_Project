#include "vanetza_integration/vam/service/vam_service.h"

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/vam/codec/vam_uper_encoder.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_metadata.h"

#include "ns3/simulator.h"

#include <iomanip>
#include <optional>
#include <sstream>
#include <string>

namespace ns3
{
namespace
{

std::string PayloadFingerprint(
    const std::vector<std::uint8_t>& bytes)
{
    std::uint64_t hash = 14695981039346656037ULL;

    for (const std::uint8_t byte : bytes)
    {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }

    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}

const char* VbsStateName(
    vanetza_integration::vru::role::VbsState state)
{
    using VbsState = vanetza_integration::vru::role::VbsState;

    switch (state)
    {
        case VbsState::Idle:
            return "idle";
        case VbsState::ActiveStandalone:
            return "active_standalone";
        case VbsState::ActiveClusterLeader:
            return "active_cluster_leader";
        case VbsState::Passive:
            return "passive";
    }

    return "unknown";
}

std::string ClusterInformationSummary(
    const std::optional<
        vanetza_integration::vam::VamClusterInformation>& information)
{
    if (!information.has_value())
    {
        return {};
    }

    std::ostringstream out;
    out << " cluster_info_id=";

    if (information->clusterId.has_value())
    {
        out << static_cast<unsigned>(information->clusterId->value);
    }
    else
    {
        out << "unavailable";
    }

    out << " cluster_cardinality="
        << static_cast<unsigned>(
               information->clusterCardinalitySize);

    if (information->boundingBox.has_value())
    {
        out << " cluster_radius_m="
            << information->boundingBox->radiusMeters;

        if (information->boundingBox->heightMeters.has_value())
        {
            out << " cluster_height_m="
                << *information->boundingBox->heightMeters;
        }
    }

    if (information->profiles.has_value())
    {
        out << " cluster_profiles=";
        bool first = true;

        for (const auto profile : *information->profiles)
        {
            if (!first)
            {
                out << ',';
            }

            out << static_cast<unsigned>(profile);
            first = false;
        }
    }

    return out.str();
}

std::string ClusterOperationSummary(
    const std::optional<
        vanetza_integration::vam::VamClusterOperation>& operation)
{
    if (!operation.has_value())
    {
        return {};
    }

    std::ostringstream out;

    out << " cluster_join_id=";

    if (operation->clusterJoinInfo.has_value())
    {
        out << static_cast<unsigned>(
            operation->clusterJoinInfo->clusterId.value);
    }
    else
    {
        out << "none";
    }

    out << " cluster_leave_id=";

    if (operation->clusterLeaveInfo.has_value())
    {
        out << static_cast<unsigned>(
                   operation->clusterLeaveInfo->clusterId.value)
            << " cluster_leave_reason="
            << static_cast<unsigned>(
                   operation->clusterLeaveInfo->clusterLeaveReason);
    }
    else
    {
        out << "none";
    }

    out << " cluster_breakup_reason=";

    if (operation->clusterBreakupInfo.has_value())
    {
        out << static_cast<unsigned>(
            operation->clusterBreakupInfo->clusterBreakupReason);
    }
    else
    {
        out << "none";
    }

    out << " cluster_id_change=";

    if (operation->clusterIdChangeTimeInfo.has_value())
    {
        out << "1 cluster_id_change_time_ms=";

        if (operation->clusterIdChangeTimeInfo->duration.has_value())
        {
            out << operation->clusterIdChangeTimeInfo->duration->count();
        }
        else
        {
            out << "unavailable";
        }
    }
    else
    {
        out << "0 cluster_id_change_time_ms=none";
    }

    return out.str();
}

std::string InputSummary(
    const vanetza_integration::vam::VamInput& input)
{
    std::ostringstream out;

    out << "station=" << input.originatingStation.stationId.value
        << " generation_time_its_us="
        << input.generationTimeIts.count()
        << " vbs=" << VbsStateName(input.vruRole.vbs)
        << " reference_latitude_deg=";

    if (input.referencePosition.latitudeDeg.has_value())
    {
        out << *input.referencePosition.latitudeDeg;
    }
    else
    {
        out << "unavailable";
    }

    out << " reference_longitude_deg=";

    if (input.referencePosition.longitudeDeg.has_value())
    {
        out << *input.referencePosition.longitudeDeg;
    }
    else
    {
        out << "unavailable";
    }

    out << ClusterInformationSummary(input.clusterInformation);
    out << ClusterOperationSummary(input.clusterOperation);

    return out.str();
}

} // namespace

bool
VamService::Send(
    const std::shared_ptr<PacketContext>& context,
    const vanetza_integration::vam::VamInput& input,
    bool includeLowFrequencyContainer,
    const VamTransportGateway& gateway,
    uint8_t trafficClass,
    std::shared_ptr<TxCompletion> completion)
{
    using namespace vanetza_integration::vam;

    if (!context)
    {
        return false;
    }

    PacketContext& ctx = *context;

    const BtpTxRequest txRequest =
        MakeVamBtpRequest(trafficClass);
    SetPacketContextTxBtpMetadata(ctx, txRequest);

    ctx.payload.Clear();
    ctx.AdvancePipeline(PipelineStage::GENERATE);

    if (input.originatingStation.stationId.value == 0 ||
        ctx.senderStationId == 0 ||
        input.originatingStation.stationId.value !=
            ctx.senderStationId)
    {
        ctx.MarkFailure();
        ctx.reason = "vam_sender_station_id_mismatch";

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "VAM",
            "VAM_GENERATE_FAIL",
            ctx.reason + " " + InputSummary(input));

        if (completion)
        {
            completion->Complete({
                TxCompletionStatus::Failure,
                Simulator::Now().GetMicroSeconds(),
                ctx.reason});
        }

        return false;
    }

    ctx.MarkSuccess();

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_GENERATE_OK",
        InputSummary(input));

    ctx.AdvancePipeline(PipelineStage::ENCODE);

    VamUperEncodeOptions options{};
    options.includeLowFrequencyContainer = includeLowFrequencyContainer;

    const VamUperEncodeResult encoded =
        VamUperEncoder::Encode(input, options);

    if (!encoded.success ||
        encoded.bytes.empty() ||
        encoded.encodedBits == 0 ||
        encoded.encodedBits > encoded.bytes.size() * 8 ||
        encoded.encodedBits <= (encoded.bytes.size() - 1) * 8)
    {
        ctx.MarkFailure();
        ctx.reason = encoded.error.empty()
            ? "vam_uper_encode_failed"
            : encoded.error;
        ctx.payload.Clear();

        V2XWriteLog(
            ctx,
            V2XLogLevel::ERROR,
            "VAM",
            "VAM_ENCODE_FAIL",
            ctx.reason + " " + InputSummary(input));

        if (completion)
        {
            completion->Complete({
                TxCompletionStatus::Failure,
                Simulator::Now().GetMicroSeconds(),
                ctx.reason});
        }

        return false;
    }

    ctx.payload.bytes = encoded.bytes;
    ctx.payload.type = PayloadType::VAM;
    ctx.MarkSuccess();

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_ENCODE_OK",
        InputSummary(input) +
            " encoded_bits=" + std::to_string(encoded.encodedBits) +
            " encoded_bytes=" + std::to_string(encoded.bytes.size()) +
            " payload_fnv1a64=" + PayloadFingerprint(encoded.bytes));

    ctx.AdvancePipeline(PipelineStage::BTP_TX);

    bool sent = false;

    if (completion)
    {
        // Publish both references before the transport starts. The access
        // layer takes this binding synchronously or when DCC releases the
        // queued frame, and owns terminal completion exactly once.
        TxBridgeScope txBridgeScope(context, completion);

        sent = gateway.Submit(
            ctx,
            txRequest,
            encoded.bytes,
            completion);

        if (!sent)
        {
            // Submit() deliberately does not synthesize a result when it
            // rejects the request, so resolution stays with the caller.
            ctx.MarkFailure();

            if (ctx.reason.empty())
            {
                ctx.reason = "vam_transport_submit_failed";
            }

            completion->Complete({
                TxCompletionStatus::Failure,
                Simulator::Now().GetMicroSeconds(),
                ctx.reason});

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "VAM",
                "VAM_BTP_TX_FAIL",
                ctx.reason + " " + InputSummary(input));

            return false;
        }

        txBridgeScope.Release();
    }
    else
    {
        TxBridgeScope txBridgeScope(context);

        sent = gateway.Send(
            ctx,
            txRequest,
            encoded.bytes);

        if (!sent)
        {
            ctx.MarkFailure();

            if (ctx.reason.empty())
            {
                ctx.reason = "vam_transport_send_failed";
            }

            V2XWriteLog(
                ctx,
                V2XLogLevel::ERROR,
                "VAM",
                "VAM_BTP_TX_FAIL",
                ctx.reason + " " + InputSummary(input));

            return false;
        }

        txBridgeScope.Release();
    }

    V2XWriteLog(
        ctx,
        V2XLogLevel::DEBUG,
        "VAM",
        "VAM_BTP_TX_OK",
        InputSummary(input) +
            " encoded_bytes=" + std::to_string(encoded.bytes.size()));

    return true;
}

} // namespace ns3
