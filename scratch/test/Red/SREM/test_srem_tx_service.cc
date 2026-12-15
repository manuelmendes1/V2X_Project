#include "vanetza_integration/srem/service/srem_service.h"
#include "vanetza_integration/srem/transport/srem_transport_policy.h"
#include "vanetza_integration/context/tx_bridge/tx_bridge_context.h"
#include "vanetza_integration/context/tx_bridge/tx_completion.h"

#include <cstdint>
#include <concepts>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace
{

bool Check(bool condition, const char* name)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';
    return condition;
}

ns3::SremMessage MakeValidMessage()
{
    ns3::SremMessage message;
    message.timestamp.minuteOfYear = 12345;
    message.timestamp.dSecond = 678;
    message.sequenceNumber = static_cast<std::uint8_t>(7);

    message.requestor.stationId = 0x70000001U;
    message.requestor.role = 2;
    message.requestor.vehicleType = 5;
    message.requestor.name = "pedestrian-1";
    message.requestor.routeName = "crossing-route";

    ns3::SremRequestPackage request;
    request.intersection.id = 321;
    request.requestId = 42;
    request.requestType =
        ns3::SremRequestType::PriorityRequest;
    request.inbound.lane = 3;
    request.outbound = ns3::SremLaneAccess{7};

    ns3::SremUtcTime arrival;
    arrival.minuteOfYear = 12346;
    arrival.dSecond = 12;
    request.estimatedArrival = arrival;
    request.durationMs = 1500;

    message.requests =
        std::vector<ns3::SremRequestPackage>{request};

    return message;
}

std::shared_ptr<ns3::PacketContext> MakeContext()
{
    auto context = std::make_shared<ns3::PacketContext>();
    context->packetId = 81;
    context->senderNodeId = 7;
    context->senderStationId = 0x70000001U;
    context->timestamp = 123456;
    return context;
}


template <typename Gateway>
concept HasAsyncGatewayCallback =
    std::is_constructible_v<
        Gateway,
        std::function<bool(
            ns3::PacketContext&,
            const ns3::BtpTxRequest&,
            const std::vector<std::uint8_t>&,
            std::shared_ptr<ns3::TxCompletion>)>>;

template <typename Gateway>
concept HasAsyncGatewaySubmit = requires(
    const Gateway& gateway,
    ns3::PacketContext& context,
    const std::vector<std::uint8_t>& payload,
    std::shared_ptr<ns3::TxCompletion> completion)
{
    { gateway.Submit(context, payload, completion) } -> std::same_as<bool>;
};

template <typename Service, typename Gateway>
concept HasCompletionServiceSend = requires(
    const std::shared_ptr<ns3::PacketContext>& context,
    const ns3::SremMessage& message,
    const Gateway& gateway,
    std::shared_ptr<ns3::TxCompletion> completion)
{
    {
        Service::Send(
            context,
            message,
            gateway,
            std::string{},
            completion)
    } -> std::same_as<bool>;
};

template <typename Gateway, typename Service>
bool RunAsyncCompletionContract(const ns3::SremMessage& message)
{
    using namespace ns3;

    bool passed = true;

    constexpr bool hasCallback =
        HasAsyncGatewayCallback<Gateway>;
    constexpr bool hasSubmit =
        HasAsyncGatewaySubmit<Gateway>;
    constexpr bool hasServiceSend =
        HasCompletionServiceSend<Service, Gateway>;

    passed &= Check(
        hasCallback,
        "SREM_ASYNC_GATEWAY_CALLBACK_API");
    passed &= Check(
        hasSubmit,
        "SREM_ASYNC_GATEWAY_SUBMIT_API");
    passed &= Check(
        hasServiceSend,
        "SREM_SERVICE_COMPLETION_API");

    if constexpr (!(hasCallback && hasSubmit && hasServiceSend))
    {
        TxBridgeContext::Pop();
        return false;
    }
    else
    {
        using AsyncSendFunction = std::function<bool(
            PacketContext&,
            const BtpTxRequest&,
            const std::vector<std::uint8_t>&,
            std::shared_ptr<TxCompletion>)>;

        //------------------------------------------------------------------
        // Successful asynchronous submission.
        //------------------------------------------------------------------

        TxBridgeContext::Pop();

        auto context = MakeContext();
        unsigned completionCalls = 0;
        TxCompletionResult terminalResult{};

        auto completion = std::make_shared<TxCompletion>(
            [&](const TxCompletionResult& result)
            {
                ++completionCalls;
                terminalResult = result;
            });

        bool callbackContextMatches = false;
        bool callbackCompletionMatches = false;
        bool callbackBridgeMatches = false;
        bool callbackMetadataValid = false;
        bool callbackDccHandoffMatches = false;
        TxBridgeBinding dccTransferredBinding{};

        Gateway asyncGateway(AsyncSendFunction{
            [&](PacketContext& receivedContext,
                const BtpTxRequest& request,
                const std::vector<std::uint8_t>& payload,
                std::shared_ptr<TxCompletion> receivedCompletion)
            {
                callbackContextMatches =
                    &receivedContext == context.get();
                callbackCompletionMatches =
                    receivedCompletion == completion;

                const TxBridgeBinding binding =
                    TxBridgeContext::CurrentBinding();

                callbackBridgeMatches =
                    binding.context == context &&
                    binding.completion == completion;

                callbackMetadataValid =
                    !payload.empty() &&
                    receivedContext.hasTxBtpMetadata &&
                    receivedContext.txBtpDestinationPort == 2007 &&
                    receivedContext.txItsAid == 140 &&
                    request.destinationPort == 2007 &&
                    request.itsAid == 140;

                // Router -> DCC handoff occurs synchronously within Submit.
                dccTransferredBinding = TxBridgeContext::Take();
                callbackDccHandoffMatches =
                    dccTransferredBinding.context == context &&
                    dccTransferredBinding.completion == completion;

                return true;
            }});

        const bool accepted = Service::Send(
            context,
            message,
            asyncGateway,
            std::string{},
            completion);

        passed &= Check(
            accepted,
            "ASYNC_SUBMISSION_ACCEPTED");
        passed &= Check(
            callbackContextMatches && callbackCompletionMatches,
            "ASYNC_CALLBACK_RECEIVES_TRANSACTION");
        passed &= Check(
            callbackBridgeMatches,
            "ASYNC_BRIDGE_HAS_CONTEXT_AND_COMPLETION");
        passed &= Check(
            callbackMetadataValid,
            "ASYNC_BTP_METADATA_VALID");
        passed &= Check(
            !completion->IsCompleted(),
            "ASYNC_COMPLETION_PENDING_AFTER_ACCEPTANCE");

        const TxBridgeBinding afterHandoff =
            TxBridgeContext::CurrentBinding();

        passed &= Check(
            callbackDccHandoffMatches,
            "ASYNC_DCC_HANDOFF_OCCURRED_DURING_SUBMISSION");

        passed &= Check(
            dccTransferredBinding.context == context &&
                dccTransferredBinding.completion == completion,
            "ASYNC_DCC_RECEIVES_ORIGINAL_TRANSACTION");

        passed &= Check(
            !afterHandoff.context && !afterHandoff.completion,
            "ASYNC_BINDING_CONSUMED_BEFORE_SUBMIT_RETURNS");

        const bool firstCompletion = completion->Complete({
            TxCompletionStatus::Success,
            123,
            "TX_COMPLETE"
        });

        const bool duplicateCompletion = completion->Complete({
            TxCompletionStatus::Failure,
            124,
            "duplicate_result"
        });

        passed &= Check(
            firstCompletion &&
                !duplicateCompletion &&
                completionCalls == 1 &&
                terminalResult.status == TxCompletionStatus::Success &&
                terminalResult.reason == "TX_COMPLETE",
            "ASYNC_COMPLETION_SUCCESS_EXACTLY_ONCE");

        //------------------------------------------------------------------
        // Router reports acceptance but does not hand the binding to DCC.
        //------------------------------------------------------------------

        TxBridgeContext::Pop();

        auto orphanContext = MakeContext();
        unsigned orphanCompletionCalls = 0;
        TxCompletionResult orphanResult{};

        auto orphanCompletion = std::make_shared<TxCompletion>(
            [&](const TxCompletionResult& result)
            {
                ++orphanCompletionCalls;
                orphanResult = result;
            });

        Gateway orphanGateway(AsyncSendFunction{
            [](PacketContext&,
               const BtpTxRequest&,
               const std::vector<std::uint8_t>&,
               std::shared_ptr<TxCompletion>)
            {
                // Deliberately return acceptance without consuming the
                // TxBridgeContext binding.
                return true;
            }});

        const bool orphanAccepted = Service::Send(
            orphanContext,
            message,
            orphanGateway,
            std::string{},
            orphanCompletion);

        passed &= Check(
            !orphanAccepted &&
                orphanContext->pipelineResult == PipelineResult::FAIL &&
                orphanContext->reason ==
                    "router_accepted_without_dcc_handoff",
            "ASYNC_ACCEPT_WITHOUT_DCC_HANDOFF_REJECTED");

        passed &= Check(
            orphanCompletion->IsCompleted() &&
                orphanCompletionCalls == 1 &&
                orphanResult.status == TxCompletionStatus::Failure &&
                orphanResult.reason ==
                    "router_accepted_without_dcc_handoff",
            "ASYNC_ORPHANED_HANDOFF_COMPLETES_FAILURE_ONCE");

        const TxBridgeBinding afterOrphan =
            TxBridgeContext::CurrentBinding();

        passed &= Check(
            !afterOrphan.context && !afterOrphan.completion,
            "ASYNC_ORPHANED_HANDOFF_CLEARS_BRIDGE");

        //------------------------------------------------------------------
        // Synchronous rejection of asynchronous submission.
        //------------------------------------------------------------------

        TxBridgeContext::Pop();

        auto rejectedContext = MakeContext();
        unsigned rejectedCompletionCalls = 0;
        TxCompletionResult rejectedResult{};

        auto rejectedCompletion = std::make_shared<TxCompletion>(
            [&](const TxCompletionResult& result)
            {
                ++rejectedCompletionCalls;
                rejectedResult = result;
            });

        Gateway rejectingGateway(AsyncSendFunction{
            [](PacketContext&,
               const BtpTxRequest&,
               const std::vector<std::uint8_t>&,
               std::shared_ptr<TxCompletion>)
            {
                return false;
            }});

        const bool rejected = Service::Send(
            rejectedContext,
            message,
            rejectingGateway,
            std::string{},
            rejectedCompletion);

        passed &= Check(
            !rejected &&
                rejectedContext->pipelineResult == PipelineResult::FAIL,
            "ASYNC_SUBMISSION_REJECTION_PROPAGATED");
        passed &= Check(
            rejectedCompletion->IsCompleted() &&
                rejectedCompletionCalls == 1 &&
                rejectedResult.status == TxCompletionStatus::Failure,
            "ASYNC_SUBMISSION_REJECTION_COMPLETES_FAILURE");

        const TxBridgeBinding afterRejection =
            TxBridgeContext::CurrentBinding();

        passed &= Check(
            !afterRejection.context && !afterRejection.completion,
            "ASYNC_REJECTION_RELEASES_BRIDGE");

        //------------------------------------------------------------------
        // Encoding failure must resolve a supplied completion.
        //------------------------------------------------------------------

        TxBridgeContext::Pop();

        auto invalidMessage = message;
        invalidMessage.requests =
            std::vector<SremRequestPackage>{};

        auto invalidContext = MakeContext();
        unsigned invalidGatewayCalls = 0;
        unsigned invalidCompletionCalls = 0;
        TxCompletionResult invalidResult{};

        auto invalidCompletion = std::make_shared<TxCompletion>(
            [&](const TxCompletionResult& result)
            {
                ++invalidCompletionCalls;
                invalidResult = result;
            });

        Gateway countingGateway(AsyncSendFunction{
            [&](PacketContext&,
                const BtpTxRequest&,
                const std::vector<std::uint8_t>&,
                std::shared_ptr<TxCompletion>)
            {
                ++invalidGatewayCalls;
                return true;
            }});

        const bool invalidAccepted = Service::Send(
            invalidContext,
            invalidMessage,
            countingGateway,
            std::string{},
            invalidCompletion);

        passed &= Check(
            !invalidAccepted &&
                invalidContext->pipelineResult == PipelineResult::FAIL,
            "ASYNC_ENCODE_FAILURE_PROPAGATED");
        passed &= Check(
            invalidCompletion->IsCompleted() &&
                invalidCompletionCalls == 1 &&
                invalidResult.status == TxCompletionStatus::Failure,
            "ASYNC_ENCODE_FAILURE_COMPLETES_FAILURE");
        passed &= Check(
            invalidGatewayCalls == 0,
            "ASYNC_ENCODE_FAILURE_NOT_DISPATCHED");

        const TxBridgeBinding afterEncodeFailure =
            TxBridgeContext::CurrentBinding();

        passed &= Check(
            !afterEncodeFailure.context &&
                !afterEncodeFailure.completion,
            "ASYNC_ENCODE_FAILURE_NO_BRIDGE_LEAK");

        TxBridgeContext::Pop();
    }

    return passed;
}


} // namespace

int main()
{
    using namespace ns3;

    bool passed = true;

    TxBridgeContext::Pop();

    unsigned callbackCalls = 0;
    bool sameContext = false;
    bool metadataAvailableAtGateway = false;
    bool bridgeAvailableAtGateway = false;

    std::optional<BtpTxRequest> capturedRequest;
    std::vector<std::uint8_t> capturedPayload;

    const auto message = MakeValidMessage();
    const auto context = MakeContext();

    SremTransportGateway gateway(
        [&](PacketContext& receivedContext,
            const BtpTxRequest& request,
            const std::vector<std::uint8_t>& payload)
        {
            ++callbackCalls;

            sameContext = &receivedContext == context.get();

            metadataAvailableAtGateway =
                receivedContext.hasTxBtpMetadata &&
                receivedContext.txBtpDestinationPort == 2007 &&
                receivedContext.txItsAid == 140 &&
                receivedContext.txGnUpperProtocol == "BTP_B" &&
                receivedContext.txGnTransportType == "SHB";

            bridgeAvailableAtGateway =
                TxBridgeContext::Current() == context;

            capturedRequest = request;
            capturedPayload = payload;

            return true;
        });

    const bool sent =
        SremService::Send(context, message, gateway);

    passed &= Check(sent, "VALID_SREM_SEND_ACCEPTED");
    passed &= Check(callbackCalls == 1, "GATEWAY_CALLED_ONCE");
    passed &= Check(sameContext, "PACKET_CONTEXT_PRESERVED");

    passed &= Check(
        metadataAvailableAtGateway,
        "TX_BTP_METADATA_AVAILABLE_AT_GATEWAY");

    passed &= Check(
        bridgeAvailableAtGateway,
        "TX_BRIDGE_PUBLISHED_BEFORE_GATEWAY");

    passed &= Check(
        !capturedPayload.empty(),
        "SREM_UPER_PAYLOAD_PRODUCED");

    passed &= Check(
        context->payload.bytes == capturedPayload,
        "PACKET_CONTEXT_CONTAINS_TRANSMITTED_BYTES");

    passed &= Check(
        context->payload.type == PayloadType::SREM,
        "PACKET_PAYLOAD_TYPE_IS_SREM");

    passed &= Check(
        capturedRequest.has_value() &&
            capturedRequest->destinationPort == 2007 &&
            capturedRequest->destinationPortInfo == 0 &&
            capturedRequest->itsAid == 140 &&
            capturedRequest->transport == BtpTransportType::SHB &&
            capturedRequest->communicationProfile ==
                BtpCommunicationProfile::ITS_G5 &&
            capturedRequest->trafficClass == 0 &&
            !capturedRequest->destinationArea.has_value(),
        "SREM_TRANSPORT_POLICY_USED");

    passed &= Check(
        TxBridgeContext::Current() == context,
        "SUCCESSFUL_TX_CONTEXT_RETAINED");

    // The downstream Access path owns the terminal bridge cleanup.
    TxBridgeContext::Pop();

    // Reject a message whose ASN.1 station identity differs from
    // the PacketContext sender identity.
    auto mismatchedContext = MakeContext();
    mismatchedContext->senderStationId = 9002;

    const unsigned callsBeforeMismatch = callbackCalls;

    const bool mismatchSent =
        SremService::Send(
            mismatchedContext,
            message,
            gateway);

    passed &= Check(
        !mismatchSent &&
            mismatchedContext->pipelineResult == PipelineResult::FAIL,
        "SENDER_STATION_ID_MISMATCH_REJECTED");

    passed &= Check(
        callbackCalls == callsBeforeMismatch &&
            TxBridgeContext::Current() == nullptr,
        "IDENTITY_MISMATCH_NOT_DISPATCHED");

    if (TxBridgeContext::Current())
    {
        TxBridgeContext::Pop();
    }

    // Invalid ASN.1 model must fail before transport and must not
    // leave a stale payload in PacketContext.
    auto invalidMessage = message;
    invalidMessage.requests =
        std::vector<SremRequestPackage>{};

    auto invalidContext = MakeContext();
    invalidContext->payload.type = PayloadType::SREM;
    invalidContext->payload.bytes = {0xAA, 0xBB};

    const unsigned callsBeforeInvalid = callbackCalls;

    const bool invalidSent =
        SremService::Send(
            invalidContext,
            invalidMessage,
            gateway);

    passed &= Check(
        !invalidSent &&
            invalidContext->pipelineResult == PipelineResult::FAIL,
        "INVALID_SREM_REJECTED_BY_CODEC");

    passed &= Check(
        callbackCalls == callsBeforeInvalid &&
            invalidContext->payload.bytes.empty() &&
            invalidContext->payload.type == PayloadType::NONE &&
            TxBridgeContext::Current() == nullptr,
        "ENCODE_FAILURE_CLEARS_PAYLOAD_AND_NOT_DISPATCHED");

    // Gateway rejection must propagate failure and release the bridge.
    auto failedTransportContext = MakeContext();

    SremTransportGateway failedGateway(
        [](PacketContext&,
           const BtpTxRequest&,
           const std::vector<std::uint8_t>&)
        {
            return false;
        });

    const bool failedSend =
        SremService::Send(
            failedTransportContext,
            message,
            failedGateway);

    passed &= Check(
        !failedSend &&
            failedTransportContext->pipelineResult ==
                PipelineResult::FAIL,
        "TRANSPORT_FAILURE_PROPAGATED");

    passed &= Check(
        TxBridgeContext::Current() == nullptr,
        "FAILED_TX_CONTEXT_RELEASED");

    const unsigned callsBeforeNull = callbackCalls;

    const bool nullSend =
        SremService::Send(
            nullptr,
            message,
            gateway);

    passed &= Check(
        !nullSend && callbackCalls == callsBeforeNull,
        "NULL_CONTEXT_REJECTED");

    TxBridgeContext::Pop();

    passed &= RunAsyncCompletionContract<
        SremTransportGateway,
        SremService>(message);

    TxBridgeContext::Pop();

    if (!passed)
    {
        std::cout << "SREM_SERVICE=FAIL\n";
        return 1;
    }

    std::cout << "SREM_SERVICE=PASS\n";
    return 0;
}
