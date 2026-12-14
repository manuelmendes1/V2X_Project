#include "vanetza_integration/cpm/codec/cpm_uper_encoder.h"
#include "vanetza_integration/cpm/rx/cpm_rx_pipeline.h"
#include "vanetza_integration/cpm/transport/cpm_transport_policy.h"
#include "vanetza_integration/context/its_station_identity/v2x_v3_identity_registry.h"
#include "vanetza_integration/cpm/types/cpm_input.h"

#include <vanetza/asn1/cpm.hpp>
#include <vanetza/asn1/its/r2/CpmContainerId.h>
#include <vanetza/asn1/its/r2/WrappedCpmContainer.h>
#include <vanetza/asn1/its/r2/PerceivedObjectContainer.h>

#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << name << '\n';

    if (condition) {
        ++passed;
    } else {
        ++failed;
    }

    return condition;
}

CpmInput MakeValidInput()
{
    CpmInput input{};
    input.station.stationId = 9001;
    input.station.origin = CpmRoadSideUnitStationData{};
    input.referenceTimeItsMs = 123456;
    input.referencePosition.latitudeDeg = 41.3852;
    input.referencePosition.longitudeDeg = -8.4328;
    input.knownObjectCount = 7;

    CpmPerceivedObject object{};
    object.objectId = 501;
    object.measurementDeltaTimeMs = -12;
    object.position.xEast.value = 12.0;
    object.position.yNorth.value = -3.5;
    object.objectAgeMs = 400;

    input.perceivedObjects.push_back(object);
    return input;
}

ns3::PacketContext MakeContext()
{
    ns3::PacketContext context{};
    context.senderStationId = 9001;
    context.receiverStationId = 9002;
    context.senderNodeId = 7;
    context.receiverNodeId = 8;
    context.btpDestinationPort = ns3::kCpmBtpPort;
    context.geonet.hasItsAid = true;
    context.geonet.itsAid = ns3::kCpmItsAid;
    return context;
}

// Unit-level security boundary fixture. This injects a successful neutral
// verdict; it does not exercise Vanetza signature verification.
ns3::PacketContext MakeVerifiedContext()
{
    auto context = MakeContext();
    context.verificationPerformed = true;
    context.verificationSucceeded = true;
    context.verificationReport = 0;
    context.verifiedItsAid = ns3::kCpmItsAid;
    context.verifiedCertificateIdHex = "aaaaaaaaaaaaaaaa";
    context.itsTimestampMs = 123456;
    return context;
}


CpmInput MakeTwoObjectInput()
{
    CpmInput input = MakeValidInput();

    CpmPerceivedObject second = input.perceivedObjects.front();
    second.objectId = 502;
    second.position.xEast.value = 18.0;

    input.perceivedObjects.push_back(second);
    input.knownObjectCount = 7;
    return input;
}

std::vector<std::uint8_t> ReencodeWithDuplicateObjectId(
    const std::vector<std::uint8_t>& bytes)
{
    using AsnCpm = vanetza::asn1::r2::Cpm;

    AsnCpm message;
    if (!message.decode(bytes.data(), bytes.size()))
    {
        return {};
    }

    auto* root = message.operator->();
    if (!root)
    {
        return {};
    }

    auto& containers = root->payload.cpmContainers.list;

    for (int index = 0; index < containers.count; ++index)
    {
        auto* wrapped = containers.array[index];

        if (!wrapped ||
            wrapped->containerId !=
                Vanetza_ITS2_CpmContainerId_perceivedObjectContainer ||
            wrapped->containerData.present !=
                Vanetza_ITS2_WrappedCpmContainer__containerData_PR_PerceivedObjectContainer)
        {
            continue;
        }

        auto& objects =
            wrapped->containerData.choice.PerceivedObjectContainer
                .perceivedObjects.list;

        if (objects.count < 2 ||
            !objects.array ||
            !objects.array[0] ||
            !objects.array[1] ||
            !objects.array[0]->objectId ||
            !objects.array[1]->objectId)
        {
            return {};
        }

        // Fixture de receção: preservar o PDU ASN.1, mas duplicar
        // semanticamente o identificador do segundo objeto.
        *objects.array[1]->objectId = *objects.array[0]->objectId;

        const auto reencoded = message.encode();
        return {reencoded.begin(), reencoded.end()};
    }

    return {};
}

} // namespace

int main()
{
    using namespace ns3;

    vanetza::security::HashedId8 certificateId{};
    certificateId.fill(0xaa);
    std::string registrationError;
    auto& identityRegistry = V2xV3IdentityRegistry::Instance();
    identityRegistry.Clear();
    if (!identityRegistry.Register(certificateId, 9001, registrationError))
    {
        return 2;
    }
    vanetza::security::HashedId8 mismatchedCertificateId{};
    mismatchedCertificateId.fill(0xbb);
    if (!identityRegistry.Register(
            mismatchedCertificateId, 9003, registrationError))
    {
        return 2;
    }

    const auto encoded = CpmUperEncoder::Encode(MakeValidInput());

    if (!Check(
            "VALID_CPM_FIXTURE_ENCODED",
            encoded.success && !encoded.bytes.empty())) {
        std::cout << "CPM_RX_PIPELINE=FAIL\n";
        return 1;
    }

    // Construir um PDU válido no nível ASN.1, mas com objectId duplicado.
    const auto twoObjectEncoded =
        CpmUperEncoder::Encode(MakeTwoObjectInput());

    Check(
        "TWO_DISTINCT_OBJECTS_FOR_DUPLICATE_FIXTURE_ENCODED",
        twoObjectEncoded.success && !twoObjectEncoded.bytes.empty());

    const auto duplicateObjectPayload =
        twoObjectEncoded.success
            ? ReencodeWithDuplicateObjectId(twoObjectEncoded.bytes)
            : std::vector<std::uint8_t>{};

    Check(
        "DUPLICATE_OBJECT_ID_FIXTURE_CREATED",
        !duplicateObjectPayload.empty() &&
            duplicateObjectPayload != twoObjectEncoded.bytes);

    if (!duplicateObjectPayload.empty())
    {
        PacketContext duplicateObjectContext = MakeVerifiedContext();
        CpmReplayContext duplicateObjectReplay{};
        CpmReceptionQueue duplicateObjectQueue{};
        CpmMessage duplicateObjectMessage{};

        const bool duplicateObjectResult = CpmRxPipeline::Process(
            duplicateObjectContext,
            duplicateObjectPayload,
            duplicateObjectMessage,
            987654322,
            duplicateObjectReplay,
            duplicateObjectQueue);

        Check(
            "DUPLICATE_OBJECT_ID_REJECTED_BEFORE_DELIVERY",
            !duplicateObjectResult &&
                duplicateObjectContext.pipelineStage == PipelineStage::DECODE &&
                duplicateObjectContext.pipelineResult == PipelineResult::FAIL &&
                duplicateObjectContext.reason ==
                    "cpm_object_id_missing_or_duplicate");

        Check(
            "DUPLICATE_OBJECT_ID_NOT_ENQUEUED",
            duplicateObjectQueue.Size() == 0 &&
                duplicateObjectContext.pipelineStage != PipelineStage::DELIVER);
    }

    // Etapa 10.10 RED: a mensagem CPM não pode ser entregue
    // quando não existe resultado de verificação criptográfica.
    PacketContext unverifiedContext = MakeContext();
    CpmReplayContext unverifiedReplay{};
    CpmReceptionQueue unverifiedQueue{};
    CpmMessage unverifiedMessage{};

    const bool unverifiedResult = CpmRxPipeline::Process(
        unverifiedContext,
        encoded.bytes,
        unverifiedMessage,
        987654320,
        unverifiedReplay,
        unverifiedQueue);

    Check("UNVERIFIED_CPM_REJECTED", !unverifiedResult);
    Check(
        "UNVERIFIED_CPM_STOPS_AT_VERIFY",
        !unverifiedResult &&
            unverifiedContext.pipelineStage == PipelineStage::VERIFY &&
            unverifiedContext.pipelineResult == PipelineResult::DROP);
    Check(
        "UNVERIFIED_CPM_NOT_ENQUEUED",
        unverifiedQueue.Size() == 0);

    PacketContext failedVerificationContext = MakeContext();
    failedVerificationContext.verificationPerformed = true;
    failedVerificationContext.verificationSucceeded = false;
    failedVerificationContext.verificationReport = 1;
    failedVerificationContext.verifiedItsAid = kCpmItsAid;

    CpmReplayContext failedVerificationReplay{};
    CpmReceptionQueue failedVerificationQueue{};
    CpmMessage failedVerificationMessage{};

    const bool failedVerificationResult = CpmRxPipeline::Process(
        failedVerificationContext,
        encoded.bytes,
        failedVerificationMessage,
        987654320,
        failedVerificationReplay,
        failedVerificationQueue);

    Check(
        "FAILED_VERIFICATION_CPM_REJECTED",
        !failedVerificationResult);
    Check(
        "FAILED_VERIFICATION_STOPS_AT_VERIFY",
        !failedVerificationResult &&
            failedVerificationContext.pipelineStage == PipelineStage::VERIFY &&
            failedVerificationContext.pipelineResult == PipelineResult::DROP &&
            failedVerificationContext.reason ==
                "cpm_cryptographic_verification_failed");
    Check(
        "FAILED_VERIFICATION_NOT_ENQUEUED",
        failedVerificationQueue.Size() == 0);

    PacketContext wrongVerifiedAidContext = MakeContext();
    wrongVerifiedAidContext.verificationPerformed = true;
    wrongVerifiedAidContext.verificationSucceeded = true;
    wrongVerifiedAidContext.verifiedItsAid = 37;

    CpmReplayContext wrongVerifiedAidReplay{};
    CpmReceptionQueue wrongVerifiedAidQueue{};
    CpmMessage wrongVerifiedAidMessage{};

    const bool wrongVerifiedAidResult = CpmRxPipeline::Process(
        wrongVerifiedAidContext,
        encoded.bytes,
        wrongVerifiedAidMessage,
        987654320,
        wrongVerifiedAidReplay,
        wrongVerifiedAidQueue);

    Check(
        "WRONG_VERIFIED_AID_CPM_REJECTED",
        !wrongVerifiedAidResult);
    Check(
        "WRONG_VERIFIED_AID_STOPS_AT_VERIFY",
        !wrongVerifiedAidResult &&
            wrongVerifiedAidContext.pipelineStage == PipelineStage::VERIFY &&
            wrongVerifiedAidContext.pipelineResult == PipelineResult::DROP &&
            wrongVerifiedAidContext.reason ==
                "cpm_verified_its_aid_mismatch");
    Check(
        "WRONG_VERIFIED_AID_NOT_ENQUEUED",
        wrongVerifiedAidQueue.Size() == 0);

    CpmReplayContext replay{};
    CpmReceptionQueue receptionQueue{};
    PacketContext context = MakeVerifiedContext();
    CpmMessage delivered{};

    const bool result = CpmRxPipeline::Process(
        context,
        encoded.bytes,
        delivered,
        987654321,
        replay,
        receptionQueue);

    Check("VALID_CPM_DELIVERED", result);
    Check(
        "DELIVER_STAGE_REACHED",
        result && context.pipelineStage == PipelineStage::DELIVER);
    Check(
        "DELIVER_RESULT_OK",
        result && context.pipelineResult == PipelineResult::OK);
    Check(
        "NEUTRAL_STATION_ID_PRESERVED",
        result && delivered.station.stationId == 9001);
    Check(
        "NEUTRAL_OBJECT_COUNT_PRESERVED",
        result && delivered.knownObjectCount == 7 &&
            delivered.perceivedObjects.size() == 1);
    Check(
        "NEUTRAL_OBJECT_SEMANTICS_PRESERVED",
        result && delivered.perceivedObjects.front().objectId == 501 &&
            delivered.perceivedObjects.front().measurementDeltaTimeMs == -12);
    Check(
        "LOCAL_RECEPTION_METADATA_PRESERVED",
        result && delivered.receivedAtUnixMs == 987654321);
    Check(
        "PAYLOAD_TYPE_SET_TO_CPM",
        context.payload.type == PayloadType::CPM);
    Check(
        "APPLICATION_QUEUE_CONTAINS_DELIVERED_CPM",
        receptionQueue.Size() == 1);

    auto maximumAgeInput = MakeValidInput();
    maximumAgeInput.referenceTimeItsMs = 122456;
    const auto maximumAgeEncoded = CpmUperEncoder::Encode(maximumAgeInput);
    PacketContext maximumAgeContext = MakeVerifiedContext();
    CpmReplayContext maximumAgeReplay{};
    CpmReceptionQueue maximumAgeQueue{};
    CpmMessage maximumAgeMessage{};
    const bool maximumAgeResult = CpmRxPipeline::Process(
        maximumAgeContext,
        maximumAgeEncoded.bytes,
        maximumAgeMessage,
        987654321,
        maximumAgeReplay,
        maximumAgeQueue);
    Check(
        "CPM_EXACT_MAXIMUM_AGE_ACCEPTED",
        maximumAgeEncoded.success && maximumAgeResult &&
            maximumAgeContext.pipelineStage == PipelineStage::DELIVER &&
            maximumAgeContext.reason.empty() &&
            maximumAgeQueue.Size() == 1);

    auto staleInput = MakeValidInput();
    staleInput.referenceTimeItsMs = 122455;
    const auto staleEncoded = CpmUperEncoder::Encode(staleInput);
    PacketContext staleContext = MakeVerifiedContext();
    CpmReplayContext staleReplay{};
    CpmReceptionQueue staleQueue{};
    CpmMessage staleMessage{};
    const bool staleResult = CpmRxPipeline::Process(
        staleContext, staleEncoded.bytes, staleMessage,
        987654321, staleReplay, staleQueue);
    Check("STALE_CPM_REJECTED", !staleResult);
    Check(
        "STALE_CPM_STOPS_BEFORE_REPLAY",
        staleContext.pipelineStage == PipelineStage::DECODE &&
            staleContext.pipelineResult == PipelineResult::DROP &&
            staleContext.reason == "cpm_stale" &&
            staleReplay.fingerprints.empty() && staleQueue.Size() == 0);

    auto futureInput = MakeValidInput();
    futureInput.referenceTimeItsMs = 124457;
    const auto futureEncoded = CpmUperEncoder::Encode(futureInput);
    PacketContext futureContext = MakeVerifiedContext();
    CpmReplayContext futureReplay{};
    CpmReceptionQueue futureQueue{};
    CpmMessage futureMessage{};
    const bool futureResult = CpmRxPipeline::Process(
        futureContext, futureEncoded.bytes, futureMessage,
        987654321, futureReplay, futureQueue);
    Check("FUTURE_CPM_REJECTED", !futureResult);
    Check(
        "FUTURE_CPM_STOPS_BEFORE_REPLAY",
        futureContext.pipelineStage == PipelineStage::DECODE &&
            futureContext.pipelineResult == PipelineResult::DROP &&
            futureContext.reason == "cpm_future" &&
            futureReplay.fingerprints.empty() && futureQueue.Size() == 0);

    PacketContext identityMismatchContext = MakeVerifiedContext();
    identityMismatchContext.verifiedCertificateIdHex = "bbbbbbbbbbbbbbbb";
    CpmReplayContext identityBindingReplay{};    CpmReceptionQueue identityBindingQueue{};
    CpmMessage identityBindingMessage{};
    const bool identityBindingResult = CpmRxPipeline::Process(
        identityMismatchContext, encoded.bytes, identityBindingMessage,
        987654321, identityBindingReplay, identityBindingQueue);
    Check("CERTIFICATE_IDENTITY_MISMATCH_REJECTED", !identityBindingResult);
    Check(
        "CERTIFICATE_IDENTITY_MISMATCH_STOPS_AT_VERIFY",
        identityMismatchContext.pipelineStage == PipelineStage::VERIFY &&
            identityMismatchContext.pipelineResult == PipelineResult::DROP &&
            identityMismatchContext.reason ==
                "v3_certificate_identity_mismatch" &&
            identityBindingReplay.fingerprints.empty() &&
            identityBindingQueue.Size() == 0);

    PacketContext duplicateContext = MakeVerifiedContext();
    CpmMessage duplicateMessage{};

    const bool duplicateResult = CpmRxPipeline::Process(
        duplicateContext,
        encoded.bytes,
        duplicateMessage,
        987654322,
        replay,
        receptionQueue);

    Check("EXACT_DUPLICATE_REJECTED", !duplicateResult);
    Check(
        "DUPLICATE_DOES_NOT_DELIVER",
        duplicateContext.pipelineStage == PipelineStage::REPLAY &&
            duplicateContext.pipelineResult == PipelineResult::DROP);
    Check(
        "DUPLICATE_REASON_PRESERVED",
        duplicateContext.reason == "cpm_exact_payload_replay_detected");
    Check(
        "DUPLICATE_NOT_ENQUEUED",
        receptionQueue.Size() == 1);

    CpmMessage applicationMessage{};
    Check(
        "APPLICATION_CONSUMER_CAN_POP",
        receptionQueue.TryPop(applicationMessage));
    Check(
        "APPLICATION_MESSAGE_STATION_ID_PRESERVED",
        applicationMessage.station.stationId == 9001);
    Check(
        "APPLICATION_MESSAGE_OBJECTS_PRESERVED",
        applicationMessage.perceivedObjects.size() == 1 &&
            applicationMessage.perceivedObjects.front().objectId == 501);
    Check(
        "APPLICATION_QUEUE_EMPTY_AFTER_POP",
        receptionQueue.Empty());

    // Replay state is time-bounded. A duplicate inside the TTL is
    // suppressed; the same payload after the TTL is accepted again
    // because the freshness gate makes such an old CPM unusable anyway.
    CpmReplayContext ttlReplay{};
    CpmReceptionQueue ttlQueue{};
    CpmMessage ttlFirst{};
    CpmMessage ttlDuplicate{};
    CpmMessage ttlAfterExpiry{};

    constexpr std::int64_t ttlBaseMs = 2000000;

    PacketContext ttlFirstContext = MakeVerifiedContext();
    const bool ttlFirstResult = CpmRxPipeline::Process(
        ttlFirstContext,
        encoded.bytes,
        ttlFirst,
        ttlBaseMs,
        ttlReplay,
        ttlQueue);

    PacketContext ttlDuplicateContext = MakeVerifiedContext();
    const bool ttlDuplicateResult = CpmRxPipeline::Process(
        ttlDuplicateContext,
        encoded.bytes,
        ttlDuplicate,
        ttlBaseMs + CpmReplayContext::kEntryTtlMs - 1,
        ttlReplay,
        ttlQueue);

    PacketContext ttlAfterExpiryContext = MakeVerifiedContext();
    const bool ttlAfterExpiryResult = CpmRxPipeline::Process(
        ttlAfterExpiryContext,
        encoded.bytes,
        ttlAfterExpiry,
        ttlBaseMs + CpmReplayContext::kEntryTtlMs,
        ttlReplay,
        ttlQueue);

    Check("CPM_REPLAY_FIRST_ACCEPTED", ttlFirstResult);
    Check(
        "CPM_REPLAY_INSIDE_TTL_REJECTED",
        !ttlDuplicateResult &&
            ttlDuplicateContext.pipelineStage ==
                PipelineStage::REPLAY &&
            ttlDuplicateContext.reason ==
                "cpm_exact_payload_replay_detected");
    Check(
        "CPM_REPLAY_AFTER_TTL_ACCEPTED",
        ttlAfterExpiryResult &&
            ttlQueue.Size() == 2);

    // The fingerprint cache is capacity-bounded. Inserting one more
    // distinct payload evicts the oldest key and keeps the size fixed.
    CpmReplayContext boundedReplay{};
    bool boundedInserts = true;
    for (std::size_t i = 0;
         i < CpmReplayContext::kMaximumFingerprints;
         ++i)
    {
        const std::vector<std::uint8_t> payload{
            static_cast<std::uint8_t>(i & 0xFFu),
            static_cast<std::uint8_t>((i >> 8) & 0xFFu)};
        boundedInserts =
            boundedReplay.AcceptIfNew(
                9001,
                payload,
                static_cast<std::int64_t>(1000 + i)) &&
            boundedInserts;
    }

    const std::vector<std::uint8_t> overflowPayload{0xFFu, 0xFFu};
    Check(
        "CPM_REPLAY_CAPACITY_INSERTS",
        boundedInserts);
    Check(
        "CPM_REPLAY_CAPACITY_BOUNDED",
        boundedReplay.AcceptIfNew(
            9001,
            overflowPayload,
            static_cast<std::int64_t>(
                1000 + CpmReplayContext::kMaximumFingerprints)) &&
            boundedReplay.fingerprints.size() ==
                CpmReplayContext::kMaximumFingerprints);
    Check(
        "CPM_REPLAY_OLDEST_EVICTED",
        boundedReplay.AcceptIfNew(
            9001,
            std::vector<std::uint8_t>{0x00u, 0x00u},
            static_cast<std::int64_t>(
                1001 + CpmReplayContext::kMaximumFingerprints)));

    PacketContext malformedContext = MakeVerifiedContext();
    CpmReplayContext malformedReplay{};
    CpmReceptionQueue malformedQueue{};
    CpmMessage malformedMessage{};

    const bool malformedResult = CpmRxPipeline::Process(
        malformedContext,
        std::vector<std::uint8_t>{0xDE, 0xAD},
        malformedMessage,
        987654323,
        malformedReplay,
        malformedQueue);

    Check("MALFORMED_CPM_REJECTED", !malformedResult);
    Check(
        "MALFORMED_CPM_DOES_NOT_DELIVER",
        malformedContext.pipelineStage == PipelineStage::DECODE &&
            malformedContext.pipelineResult == PipelineResult::FAIL);

    PacketContext badAidContext = MakeVerifiedContext();
    badAidContext.geonet.itsAid = 37;
    CpmReplayContext badAidReplay{};
    CpmReceptionQueue badAidQueue{};
    CpmMessage badAidMessage{};

    const bool badAidResult = CpmRxPipeline::Process(
        badAidContext,
        encoded.bytes,
        badAidMessage,
        987654324,
        badAidReplay,
        badAidQueue);

    Check("INVALID_CPM_AID_REJECTED", !badAidResult);
    Check(
        "INVALID_AID_DOES_NOT_DELIVER",
        badAidContext.pipelineStage == PipelineStage::VERIFY &&
            badAidContext.pipelineResult == PipelineResult::FAIL);

    PacketContext senderMismatchContext = MakeVerifiedContext();
    senderMismatchContext.senderStationId = 9003;
    CpmReplayContext senderMismatchReplay{};
    CpmReceptionQueue senderMismatchQueue{};
    CpmMessage senderMismatchMessage{};

    const bool senderMismatchResult = CpmRxPipeline::Process(
        senderMismatchContext,
        encoded.bytes,
        senderMismatchMessage,
        987654325,
        senderMismatchReplay,
        senderMismatchQueue);

    Check("SENDER_STATION_MISMATCH_REJECTED", !senderMismatchResult);
    Check(
        "IDENTITY_MISMATCH_DOES_NOT_DELIVER",
        senderMismatchContext.pipelineStage == PipelineStage::VERIFY &&
            senderMismatchContext.pipelineResult == PipelineResult::DROP);

    PacketContext fullQueueContext = MakeVerifiedContext();
    CpmReplayContext fullQueueReplay{};
    CpmReceptionQueue fullQueue{};
    CpmMessage placeholder{};

    for (std::size_t i = 0; i < CpmReceptionQueue::kCapacity; ++i)
    {
        if (!fullQueue.TryPush(placeholder))
        {
            std::cerr << "FAIL TEST_QUEUE_SETUP\\n";
            return 2;
        }
    }

    CpmMessage fullQueueMessage{};
    const bool fullQueueResult = CpmRxPipeline::Process(
        fullQueueContext,
        encoded.bytes,
        fullQueueMessage,
        987654326,
        fullQueueReplay,
        fullQueue);

    Check("FULL_APPLICATION_QUEUE_REJECTS_CPM", !fullQueueResult);
    Check(
        "FULL_QUEUE_DOES_NOT_REACH_DELIVER",
        fullQueueContext.pipelineStage == PipelineStage::DECODE &&
            fullQueueContext.pipelineResult == PipelineResult::DROP);
    Check(
        "FULL_QUEUE_REASON_PRESERVED",
        fullQueueContext.reason == "cpm_application_reception_queue_full");

    std::cout << "CPM_RX_PIPELINE_PASSED=" << passed << '\n';
    std::cout << "CPM_RX_PIPELINE_FAILED=" << failed << '\n';
    std::cout << "CPM_RX_PIPELINE="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
