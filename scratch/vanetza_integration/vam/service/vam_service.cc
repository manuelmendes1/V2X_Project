#include "vanetza_integration/vam/service/vam_service.h"

#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/core/v2x_log.h"
#include "vanetza_integration/vam/codec/vam_uper_encoder.h"
#include "vanetza_integration/vam/transport/vam_transport_policy.h"
#include "vanetza_integration/wrappers/vanetza/btp/btp_tx_metadata.h"

#include "ns3/simulator.h"

#include <iomanip>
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

std::string InputSummary(
    const vanetza_integration::vam::VamInput& input)
{
    std::ostringstream out;

    out << "station=" << input.originatingStation.stationId.value
        << " generation_time_its_us="
        << input.generationTimeIts.count()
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
