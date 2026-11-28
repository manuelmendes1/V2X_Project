#include "vanetza_integration/context/its_time/its_start_time_parser.h"
#include "vanetza_integration/wrappers/vanetza/security/spatem_v3_sign_service.h"

#include <vanetza/common/byte_buffer.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/dcc/data_request.hpp>
#include <vanetza/dcc/interface.hpp>
#include <vanetza/geonet/data_confirm.hpp>
#include <vanetza/geonet/data_indication.hpp>
#include <vanetza/geonet/data_request.hpp>
#include <vanetza/geonet/router.hpp>
#include <vanetza/geonet/transport_interface.hpp>
#include <vanetza/net/chunk_packet.hpp>
#include <vanetza/net/mac_address.hpp>
#include <vanetza/net/packet.hpp>
#include <vanetza/security/security_entity.hpp>
#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>
#include <vanetza/units/velocity.hpp>

#include <boost/optional.hpp>
#include <boost/variant/get.hpp>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{

constexpr vanetza::ItsAid kSpatemAid = 137;

const vanetza::MacAddress kTxMac{
    0x02, 0x00, 0x00, 0x00, 0x13, 0x71
};

const vanetza::MacAddress kStrictRxMac{
    0x02, 0x00, 0x00, 0x00, 0x13, 0x72
};

const vanetza::MacAddress kNonStrictRxMac{
    0x02, 0x00, 0x00, 0x00, 0x13, 0x73
};

vanetza::ManualRuntime MakeRuntime()
{
    vanetza::Clock::time_point startTime{};
    std::string error;

    if (!ItsStartTimeParser::ParseUtc(
            "2026-11-26T14:00:00", startTime, error))
    {
        throw std::runtime_error(
            "ITS start-time parsing failed: " + error);
    }

    return vanetza::ManualRuntime{startTime};
}

vanetza::PositionFix MakePosition(const vanetza::Runtime& runtime)
{
    vanetza::PositionFix fix{};
    fix.timestamp = runtime.now();

    // Synthetic test position. This is not a deployed RSU location.
    fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
    fix.longitude = vanetza::units::GeoAngle::from_value(0.0);

    fix.confidence.semi_major =
        vanetza::units::Length::from_value(1.0);
    fix.confidence.semi_minor =
        vanetza::units::Length::from_value(1.0);
    fix.confidence.orientation =
        vanetza::units::TrueNorth::from_value(0.0);

    fix.course = vanetza::ConfidentQuantity<vanetza::units::TrueNorth>{
        vanetza::units::TrueNorth::from_value(0.0)
    };

    fix.speed = vanetza::ConfidentQuantity<vanetza::units::Velocity>{
        vanetza::units::Velocity::from_value(0.0)
    };

    return fix;
}

vanetza::geonet::Address MakeAddress(const vanetza::MacAddress& mac)
{
    vanetza::geonet::Address address{mac};
    address.station_type(vanetza::geonet::StationType::RSU);
    address.is_manually_configured(true);
    return address;
}

vanetza::geonet::MIB MakeMib(
    vanetza::geonet::SecurityDecapHandling handling)
{
    vanetza::geonet::MIB mib{};
    mib.itsGnSecurity = true;
    mib.itsGnSnDecapResultHandling = handling;
    mib.vanetzaDisableBeaconing = true;
    return mib;
}

struct V3SignedVisitor
{
    using result_type = bool;

    bool operator()(
        const vanetza::security::v2::SecuredMessage&) const
    {
        return false;
    }

    bool operator()(
        const vanetza::security::v3::SecuredMessage& message) const
    {
        return message.protocol_version() == 3 && message.is_signed();
    }
};


class SpatemSigningSecurityEntity final :
    public vanetza::security::SecurityEntity
{
public:
    explicit SpatemSigningSecurityEntity(
        ns3::SpatemV3SignService& signer) :
        signer_(signer)
    {
    }

    vanetza::security::EncapConfirm encapsulate_packet(
        vanetza::security::EncapRequest&& request) override
    {
        auto* signRequest =
            boost::get<vanetza::security::SignRequest>(&request);

        if (!signRequest)
        {
            return vanetza::security::EncapConfirm::from(
                vanetza::security::SignConfirm::failure(
                    vanetza::security::SignConfirmError::Unspecified));
        }

        ++encapsulationCalls;
        encapsulatedAid = signRequest->its_aid;

        auto confirm = signer_.sign(std::move(*signRequest));
        encapsulationSucceeded =
            static_cast<bool>(confirm.secured_message);

        return vanetza::security::EncapConfirm::from(
            std::move(confirm));
    }

    vanetza::security::DecapConfirm decapsulate_packet(
        vanetza::security::DecapRequest&& request) override
    {
        const auto aid =
            vanetza::security::get_its_aid(request.sec_packet);

        vanetza::security::VerifyConfirm outcome{
            vanetza::security::VerificationReport::False_Signature,
            aid,
            vanetza::ByteBuffer{},
            vanetza::security::CertificateValidity::valid(),
            boost::none
        };

        return vanetza::security::DecapConfirm::from(
            std::move(outcome), request.sec_packet);
    }

    unsigned encapsulationCalls = 0;
    vanetza::ItsAid encapsulatedAid = 0;
    bool encapsulationSucceeded = false;

private:
    ns3::SpatemV3SignService& signer_;
};

class ControlledSecurityEntity final :
    public vanetza::security::SecurityEntity
{
public:
    explicit ControlledSecurityEntity(const vanetza::Runtime& runtime) :
        runtime_(runtime)
    {
    }

    vanetza::security::EncapConfirm encapsulate_packet(
        vanetza::security::EncapRequest&& request) override
    {
        auto* signRequest =
            boost::get<vanetza::security::SignRequest>(&request);

        if (!signRequest)
        {
            return vanetza::security::EncapConfirm::from(
                vanetza::security::SignConfirm::failure(
                    vanetza::security::SignConfirmError::Unspecified));
        }

        ++encapsulationCalls;
        encapsulatedAid = signRequest->its_aid;

        auto payload =
            vanetza::security::v3::convert_to_payload(
                std::move(signRequest->plain_message));

        auto message =
            vanetza::security::v3::SecuredMessage::with_signed_data();

        message.set_its_aid(signRequest->its_aid);

        const auto generationTimeMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                runtime_.now().time_since_epoch()).count();

        message.set_generation_time(
            static_cast<vanetza::security::v3::SecuredMessage::Time64>(
                generationTimeMs));

        message.set_payload(payload);

        // Deliberately syntactically valid but not cryptographically trusted.
        // The receiving entity below forces a False_Signature result.
        message.set_dummy_signature();

        vanetza::security::SecuredMessage secured{
            std::move(message)
        };

        return vanetza::security::EncapConfirm::from(
            vanetza::security::SignConfirm::success(
                std::move(secured)));
    }

    vanetza::security::DecapConfirm decapsulate_packet(
        vanetza::security::DecapRequest&& request) override
    {
        ++decapsulationCalls;

        observedAid = vanetza::security::get_its_aid(
            request.sec_packet);

        V3SignedVisitor visitor;
        observedV3Signed = request.sec_packet.apply_visitor(visitor);

        vanetza::security::VerifyConfirm outcome{
            vanetza::security::VerificationReport::False_Signature,
            observedAid,
            vanetza::ByteBuffer{},
            vanetza::security::CertificateValidity::valid(),
            boost::none
        };

        return vanetza::security::DecapConfirm::from(
            std::move(outcome),
            request.sec_packet);
    }

    unsigned encapsulationCalls = 0;
    unsigned decapsulationCalls = 0;
    vanetza::ItsAid encapsulatedAid = 0;
    vanetza::ItsAid observedAid = 0;
    bool observedV3Signed = false;

private:
    const vanetza::Runtime& runtime_;
};

class CaptureAccess final : public vanetza::dcc::RequestInterface
{
public:
    void request(
        const vanetza::dcc::DataRequest&,
        std::unique_ptr<vanetza::ChunkPacket> packet) override
    {
        ++calls;
        capturedPacket = std::move(packet);
    }

    unsigned calls = 0;
    std::unique_ptr<vanetza::ChunkPacket> capturedPacket;
};

class CaptureTransport final :
    public vanetza::geonet::TransportInterface
{
public:
    void indicate(
        const vanetza::geonet::DataIndication&,
        std::unique_ptr<vanetza::UpPacket>) override
    {
        ++calls;
    }

    unsigned calls = 0;
};

struct ReceiverObservation
{
    unsigned decapsulationCalls = 0;
    unsigned strictDrops = 0;
    unsigned nonStrictDrops = 0;
    unsigned otherDrops = 0;
    unsigned transportIndications = 0;
    vanetza::ItsAid observedAid = 0;
    bool observedV3Signed = false;
};

ReceiverObservation RunReceiver(
    const vanetza::ChunkPacket& packet,
    vanetza::geonet::SecurityDecapHandling handling,
    const vanetza::MacAddress& localMac)
{
    auto runtime = MakeRuntime();
    auto mib = MakeMib(handling);

    vanetza::geonet::Router router{runtime, mib};

    router.set_address(MakeAddress(localMac));
    router.update_position(MakePosition(runtime));

    ControlledSecurityEntity security{runtime};
    CaptureTransport transport;

    router.set_security_entity(&security);
    router.set_transport_handler(
        vanetza::geonet::UpperProtocol::BTP_A,
        &transport);

    ReceiverObservation observation;

    router.packet_dropped =
        [&observation](
            vanetza::geonet::Router::PacketDropReason reason)
        {
            switch (reason)
            {
                case vanetza::geonet::Router::PacketDropReason::
                    Decap_Unsuccessful_Strict:
                    ++observation.strictDrops;
                    break;

                case vanetza::geonet::Router::PacketDropReason::
                    Decap_Unsuccessful_Non_Strict:
                    ++observation.nonStrictDrops;
                    break;

                default:
                    ++observation.otherDrops;
                    break;
            }
        };

    // The captured access-layer packet is copied into the real Router input.
    auto upPacket = std::make_unique<vanetza::UpPacket>(packet);

    router.indicate(
        std::move(upPacket),
        kTxMac,
        vanetza::cBroadcastMacAddress);

    observation.decapsulationCalls = security.decapsulationCalls;
    observation.transportIndications = transport.calls;
    observation.observedAid = security.observedAid;
    observation.observedV3Signed = security.observedV3Signed;

    return observation;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr
            << "Usage: test_geonet_strict_decap_runtime <spatem-pki-dir>\n";
        return 2;
    }

    try
    {
        const std::string pkiDirectory{argv[1]};
        auto runtime = MakeRuntime();

        const auto positionFix = MakePosition(runtime);
        vanetza::StoredPositionProvider position;
        position.position_fix(positionFix);

        ns3::SpatemV3SignService productionSigner{
            runtime, position, 9001, pkiDirectory};

        auto txMib = MakeMib(
            vanetza::geonet::SecurityDecapHandling::Strict);

        vanetza::geonet::Router transmitter{runtime, txMib};

        transmitter.set_address(MakeAddress(kTxMac));
        transmitter.update_position(positionFix);

        SpatemSigningSecurityEntity transmitterSecurity{
            productionSigner};
        CaptureAccess access;

        transmitter.set_security_entity(&transmitterSecurity);
        transmitter.set_access_interface(&access);

        vanetza::geonet::ShbDataRequest request{
            txMib,
            kSpatemAid
        };

        request.upper_protocol =
            vanetza::geonet::UpperProtocol::BTP_A;
        request.communication_profile =
            vanetza::geonet::CommunicationProfile::ITS_G5;
        request.permissions = vanetza::ByteBuffer{0x01, 0x80};

        auto applicationPayload =
            std::make_unique<vanetza::DownPacket>();

        (*applicationPayload)[vanetza::OsiLayer::Application] =
            vanetza::ByteBuffer{
                0x43, 0x30, 0x32, 0x2D, 0x56, 0x33
            };

        const auto txConfirm = transmitter.request(
            request,
            std::move(applicationPayload));

        const bool txAccepted = txConfirm.accepted();
        const bool captured =
            access.calls == 1 &&
            static_cast<bool>(access.capturedPacket) &&
            access.capturedPacket->size() > 0;

        std::cout
            << "GEONET_TX_ACCEPTED=" << (txAccepted ? 1 : 0)
            << '\n'
            << "GEONET_TX_ENCAP_CALLS="
            << transmitterSecurity.encapsulationCalls
            << '\n'
            << "GEONET_TX_AID="
            << transmitterSecurity.encapsulatedAid
            << '\n'
            << "GEONET_ACCESS_REQUEST_CALLS="
            << access.calls
            << '\n'
            << "GEONET_PACKET_CAPTURED="
            << (captured ? 1 : 0)
            << '\n';

        std::cout
            << "GEONET_TX_REAL_SPATEM_SIGNING="
            << (transmitterSecurity.encapsulationSucceeded ? 1 : 0)
            << std::endl;

        if (!txAccepted ||
            transmitterSecurity.encapsulationCalls != 1 ||
            transmitterSecurity.encapsulatedAid != kSpatemAid ||
            !transmitterSecurity.encapsulationSucceeded ||
            !captured)
        {
            std::cout << "GEONET_TX_STAGE=FAIL\n";
            return 2;
        }

        const auto strict = RunReceiver(
            *access.capturedPacket,
            vanetza::geonet::SecurityDecapHandling::Strict,
            kStrictRxMac);

        const auto nonStrict = RunReceiver(
            *access.capturedPacket,
            vanetza::geonet::SecurityDecapHandling::Non_Strict,
            kNonStrictRxMac);

        std::cout
            << "GEONET_STRICT_DECAP_CALLS="
            << strict.decapsulationCalls << '\n'
            << "GEONET_STRICT_AID="
            << strict.observedAid << '\n'
            << "GEONET_STRICT_V3_SIGNED="
            << (strict.observedV3Signed ? 1 : 0) << '\n'
            << "GEONET_STRICT_DROP_STRICT="
            << strict.strictDrops << '\n'
            << "GEONET_STRICT_DROP_NON_STRICT="
            << strict.nonStrictDrops << '\n'
            << "GEONET_STRICT_OTHER_DROPS="
            << strict.otherDrops << '\n'
            << "GEONET_STRICT_TRANSPORT_INDICATIONS="
            << strict.transportIndications << '\n';

        std::cout
            << "GEONET_NON_STRICT_DECAP_CALLS="
            << nonStrict.decapsulationCalls << '\n'
            << "GEONET_NON_STRICT_AID="
            << nonStrict.observedAid << '\n'
            << "GEONET_NON_STRICT_V3_SIGNED="
            << (nonStrict.observedV3Signed ? 1 : 0) << '\n'
            << "GEONET_NON_STRICT_DROP_STRICT="
            << nonStrict.strictDrops << '\n'
            << "GEONET_NON_STRICT_DROP_NON_STRICT="
            << nonStrict.nonStrictDrops << '\n'
            << "GEONET_NON_STRICT_OTHER_DROPS="
            << nonStrict.otherDrops << '\n'
            << "GEONET_NON_STRICT_TRANSPORT_INDICATIONS="
            << nonStrict.transportIndications << '\n';

        const bool strictPass =
            strict.decapsulationCalls == 1 &&
            strict.observedAid == kSpatemAid &&
            strict.observedV3Signed &&
            strict.strictDrops == 1 &&
            strict.nonStrictDrops == 0 &&
            strict.otherDrops == 0 &&
            strict.transportIndications == 0;

        const bool nonStrictReachedDecapsulation =
            nonStrict.decapsulationCalls == 1 &&
            nonStrict.observedAid == kSpatemAid &&
            nonStrict.observedV3Signed;

        std::cout
            << "GEONET_STRICT_RESULT="
            << (strictPass ? "PASS" : "FAIL")
            << '\n'
            << "GEONET_NON_STRICT_CONTROL="
            << (nonStrictReachedDecapsulation ? "OBSERVED" : "FAIL")
            << '\n';

        if (!strictPass || !nonStrictReachedDecapsulation)
        {
            std::cout << "GEONET_RUNTIME_RESULT=FAIL\n";
            return 3;
        }

        std::cout << "GEONET_RUNTIME_RESULT=PASS\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "GEONET_RUNTIME_EXCEPTION="
            << error.what() << '\n';
        return 10;
    }
}
