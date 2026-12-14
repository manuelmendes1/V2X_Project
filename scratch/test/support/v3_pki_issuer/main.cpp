#ifdef VANETZA_WITH_PQC
#error "This issuer must be compiled against Vanetza's standard ASN.1 security profile"
#endif

#include <vanetza/asn1/security_profile.hpp>
#include VANETZA_ASN1_SECURITY_HEADER(Signature.h)
#include VANETZA_ASN1_SECURITY_HEADER(ToBeSignedCertificate.h)
#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/CrlEntry.h>
#include <vanetza/asn1/security/EtsiTs102941Data.h>
#include <vanetza/asn1/security/EtsiTs102941DataContent.h>
#include <vanetza/asn1/security/Ieee1609Dot2Content.h>
#include <vanetza/asn1/security/ToBeSignedCrl.h>
#include <vanetza/asn1/security/PsidGroupPermissions.h>
#include <vanetza/asn1/security/PsidSsp.h>
#include <vanetza/asn1/security/PsidSspRange.h>
#include <vanetza/asn1/security/SequenceOfPsidGroupPermissions.h>
#include <vanetza/asn1/security/SequenceOfPsidSsp.h>
#include <vanetza/asn1/security/ServiceSpecificPermissions.h>
#include <vanetza/asn1/security/SspRange.h>
#include <vanetza/asn1/support/OCTET_STRING.h>
#include <vanetza/asn1/support/asn_SEQUENCE_OF.h>
#include <vanetza/common/clock.hpp>
#include <vanetza/common/its_aid.hpp>
#include <vanetza/common/manual_runtime.hpp>
#include <vanetza/common/position_fix.hpp>
#include <vanetza/common/stored_position_provider.hpp>
#include <vanetza/net/osi_layer.hpp>
#include <vanetza/security/backend.hpp>
#include <vanetza/security/ecc_point.hpp>
#include <vanetza/security/hash_algorithm.hpp>
#include <vanetza/security/private_key.hpp>
#include <vanetza/security/sign_service.hpp>
#include <vanetza/security/signature.hpp>
#include <vanetza/security/straight_verify_service.hpp>
#include <vanetza/security/v3/asn1_conversions.hpp>
#include <vanetza/security/v3/basic_elements.hpp>
#include <vanetza/security/v3/certificate.hpp>
#include <vanetza/security/v3/certificate_validator.hpp>
#include <vanetza/security/v3/hash.hpp>
#include <vanetza/security/v3/issuer_memory_lookup.hpp>
#include <vanetza/security/v3/location_checker.hpp>
#include <vanetza/security/v3/secured_message.hpp>
#include <vanetza/security/v3/sign_header_policy.hpp>
#include <vanetza/security/v3/sign_service.hpp>
#include <vanetza/security/v3/static_certificate_provider.hpp>
#include <vanetza/security/v3/trust_store.hpp>
#include <vanetza/units/angle.hpp>
#include <vanetza/units/length.hpp>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/obj_mac.h>

#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/variant/get.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace aid = vanetza::aid;
namespace sec = vanetza::security;
namespace v3 = vanetza::security::v3;

using vanetza::ByteBuffer;
using vanetza::Clock;
using vanetza::ItsAid;
using vanetza::security::Backend;
using vanetza::security::HashAlgorithm;
using vanetza::security::PrivateKey;
using vanetza::security::Signature;
using vanetza::security::ecdsa256::KeyPair;
using v3::Certificate;

namespace {

constexpr int kMaxValidityDays = std::numeric_limits<unsigned short>::max() / 24;
constexpr int kDefaultRootDays = 365;
constexpr int kDefaultAaDays = 180;
constexpr int kDefaultTicketDays = 30;
constexpr int kDefaultSpatemTicketDays = 60;
constexpr unsigned kDefaultVehicles = 1;
constexpr ItsAid kSpatemAid = static_cast<ItsAid>(137);
constexpr ItsAid kCpmAid = static_cast<ItsAid>(639);
constexpr ItsAid kVamAid = static_cast<ItsAid>(638);
constexpr ItsAid kSremAid = static_cast<ItsAid>(140);
constexpr ItsAid kSsemAid = static_cast<ItsAid>(637);
constexpr ItsAid kCrlAid = static_cast<ItsAid>(622);
constexpr unsigned kDefaultCrlValiditySeconds = 24U * 60U * 60U;

struct Options {
    fs::path output;
    std::string profile = "vehicle-dual-aid";
    unsigned vehicles = kDefaultVehicles;
    unsigned start_index = 0;
    int root_days = kDefaultRootDays;
    int aa_days = kDefaultAaDays;
    int ticket_days = kDefaultTicketDays;
    bool ticket_days_explicit = false;
    std::string vehicle_prefix = "veh";
    unsigned crl_validity_seconds = kDefaultCrlValiditySeconds;
    bool revoke_aa = false;
    bool execute = false;
    bool help = false;
};

struct TicketArtifact {
    std::string vehicle_id;
    KeyPair key_pair;
    Certificate certificate;
};

struct CrlArtifact {
    ByteBuffer envelope;
    v3::Time32 this_update;
    v3::Time32 next_update;
    std::size_t entry_count;
};

void usage(std::ostream& out)
{
    out <<
        "Vanetza standard-profile V3 PKI issuer\n\n"
        "Usage:\n"
        "  standard-v3-issuer [options]\n\n"
        "Options:\n"
        "  --profile NAME           vehicle-cam-only, vehicle-denm-only,\n"
        "                           vehicle-dual-aid, vehicle-vam, vehicle-srem,\n"
        "                           vehicle-ssem, spatem-rsu or cpm-rsu\n"
        "  --output PATH            Immutable issuance run directory\n"
        "  --vehicles N             Number of ATs to issue (default: 1)\n"
        "  --start-index N          First vehicle index (default: 0)\n"
        "  --vehicle-prefix PREFIX  Vehicle ID prefix (default: veh)\n"
        "  --root-days N            Root validity, 1..2730 days (default: 365)\n"
        "  --aa-days N              AA validity, <= root (default: 180)\n"
        "  --ticket-days N          AT validity, <= AA (default: 30)\n"
        "  --crl-validity-seconds N  CRL validity in seconds (default: 86400)\n"
        "  --revoke-aa              Revoke the generated AA in the CRL\n"
        "  --dry-run                Print plan only; this is the default\n"
        "  --execute                Generate a new immutable issuance run\n"
        "  --help                   Show this help\n\n"
        "The issuer never overwrites an existing run. Private keys are written as\n"
        "unencrypted PKCS#8 PEM with mode 0600, inside a mode-0700 run directory.\n";
}

unsigned parse_unsigned(const std::string& value, const std::string& option)
{
    if (value.empty() || value.front() == '-') {
        throw std::invalid_argument(option + " requires a non-negative integer");
    }
    std::size_t used = 0;
    const unsigned long parsed = std::stoul(value, &used, 10);
    if (used != value.size() || parsed > std::numeric_limits<unsigned>::max()) {
        throw std::invalid_argument("invalid value for " + option + ": " + value);
    }
    return static_cast<unsigned>(parsed);
}

int parse_days(const std::string& value, const std::string& option)
{
    const unsigned parsed = parse_unsigned(value, option);
    if (parsed < 1 || parsed > static_cast<unsigned>(kMaxValidityDays)) {
        throw std::invalid_argument(option + " must be between 1 and " +
                                    std::to_string(kMaxValidityDays));
    }
    return static_cast<int>(parsed);
}

bool safe_prefix(const std::string& value)
{
    if (value.empty() || value.size() > 24) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

Options parse_options(int argc, char** argv)
{
    Options options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        auto take_value = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::invalid_argument(std::string(name) + " requires a value");
            }
            return argv[++i];
        };

        if (arg == "--help" || arg == "-h") {
            options.help = true;
        } else if (arg == "--output") {
            options.output = take_value("--output");
        } else if (arg == "--profile") {
            options.profile = take_value("--profile");
        } else if (arg == "--vehicles") {
            options.vehicles = parse_unsigned(take_value("--vehicles"), "--vehicles");
        } else if (arg == "--start-index") {
            options.start_index = parse_unsigned(take_value("--start-index"), "--start-index");
        } else if (arg == "--vehicle-prefix") {
            options.vehicle_prefix = take_value("--vehicle-prefix");
        } else if (arg == "--root-days") {
            options.root_days = parse_days(take_value("--root-days"), "--root-days");
        } else if (arg == "--aa-days") {
            options.aa_days = parse_days(take_value("--aa-days"), "--aa-days");
        } else if (arg == "--ticket-days") {
            options.ticket_days = parse_days(take_value("--ticket-days"), "--ticket-days");
            options.ticket_days_explicit = true;
        } else if (arg == "--crl-validity-seconds") {
            options.crl_validity_seconds = parse_unsigned(
                take_value("--crl-validity-seconds"), "--crl-validity-seconds");
            if (options.crl_validity_seconds == 0) {
                throw std::invalid_argument(
                    "--crl-validity-seconds must be between 1 and " +
                    std::to_string(std::numeric_limits<unsigned>::max()));
            }
        } else if (arg == "--revoke-aa") {
            options.revoke_aa = true;
        } else if (arg == "--execute") {
            options.execute = true;
        } else if (arg == "--dry-run") {
            options.execute = false;
        } else {
            throw std::invalid_argument("unknown option: " + arg);
        }
    }

    if (options.help) return options;

    if (options.profile != "vehicle-cam-only" &&
        options.profile != "vehicle-denm-only" &&
        options.profile != "vehicle-dual-aid" &&
        options.profile != "vehicle-vam" &&
        options.profile != "vehicle-srem" &&
        options.profile != "vehicle-ssem" &&
        options.profile != "spatem-rsu" &&
        options.profile != "cpm-rsu") {
        throw std::invalid_argument(
            "--profile must be vehicle-cam-only, vehicle-denm-only, "
            "vehicle-dual-aid, vehicle-vam, vehicle-srem, vehicle-ssem, "
            "spatem-rsu or cpm-rsu");
    }

    const bool rsu = options.profile == "spatem-rsu" ||
                     options.profile == "cpm-rsu";
    if (rsu) {
        if (!options.ticket_days_explicit) {
            options.ticket_days = kDefaultSpatemTicketDays;
        }
        if (options.vehicles != 1 ||
            options.start_index != 0 ||
            options.vehicle_prefix != "veh") {
            throw std::invalid_argument(
                options.profile + " issues exactly one fixed RSU ticket; "
                "--vehicles, --start-index and --vehicle-prefix are not applicable");
        }
    }

    if (options.vehicles < 1 || options.vehicles > 10000) {
        throw std::invalid_argument("--vehicles must be between 1 and 10000");
    }
    if (options.start_index > 999999U ||
        options.vehicles - 1U > 999999U - options.start_index) {
        throw std::invalid_argument("vehicle index range exceeds 0..999999");
    }
    if (!safe_prefix(options.vehicle_prefix)) {
        throw std::invalid_argument("--vehicle-prefix may contain only letters, digits, '_' and '-'");
    }
    if (options.aa_days > options.root_days) {
        throw std::invalid_argument("AA validity must not exceed Root validity");
    }
    if (options.ticket_days > options.aa_days) {
        throw std::invalid_argument("AT validity must not exceed AA validity");
    }
    if (options.output.empty()) {
        throw std::invalid_argument("--output is required");
    }
    options.output = fs::absolute(options.output).lexically_normal();
    return options;
}

std::vector<ItsAid> profile_application_ids(const std::string& profile)
{
    if (profile == "vehicle-cam-only") return {aid::CA};
    if (profile == "vehicle-denm-only") return {aid::DEN};
    if (profile == "vehicle-dual-aid") return {aid::CA, aid::DEN};
    if (profile == "vehicle-vam") return {kVamAid};
    if (profile == "vehicle-srem") return {kSremAid};
    if (profile == "vehicle-ssem") return {kSsemAid};
    if (profile == "spatem-rsu") return {kSpatemAid};
    if (profile == "cpm-rsu") return {kCpmAid};

    throw std::invalid_argument(
        "no application AID mapping for profile " + profile);
}

std::string profile_domain(const std::string& profile)
{
    if (profile == "spatem-rsu") return "rsu-spatem-v3";
    if (profile == "cpm-rsu") return "rsu-cpm-v3";
    return "vehicle-v3";
}

std::string aids_csv(const std::vector<ItsAid>& aids)
{
    std::ostringstream output;
    for (std::size_t index = 0; index < aids.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned>(aids[index]);
    }
    return output.str();
}

ByteBuffer expected_application_ssp(const std::string& profile, ItsAid aid_value)
{
    if (aid_value == aid::CA) return ByteBuffer{0x01, 0x00, 0x00};
    if (aid_value == aid::DEN) return ByteBuffer{0x01, 0x00, 0x00, 0x00};
    if (aid_value == kSpatemAid) return ByteBuffer{0x01, 0x80};
    if (aid_value == kVamAid) return ByteBuffer{0x01};
    if (aid_value == kSremAid) {
        return ByteBuffer{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
    if (aid_value == kSsemAid) return ByteBuffer{0x01};
    if (aid_value == kCpmAid) return ByteBuffer{0x01};

    throw std::invalid_argument(
        "no expected application SSP for AID " +
        std::to_string(aid_value));
}

std::string utc_stamp()
{
    const std::time_t now = std::time(nullptr);
    std::tm tm_utc{};
    if (!gmtime_r(&now, &tm_utc)) {
        throw std::runtime_error("cannot convert current time to UTC");
    }
    char buffer[32]{};
    if (std::strftime(buffer, sizeof(buffer), "%Y%m%dT%H%M%SZ", &tm_utc) == 0) {
        throw std::runtime_error("cannot format UTC timestamp");
    }
    return buffer;
}

std::string random_suffix()
{
    std::random_device random;
    std::ostringstream stream;
    stream << std::hex << std::setfill('0') << std::setw(8)
           << static_cast<unsigned>(random());
    return stream.str();
}

void make_private_directory(const fs::path& path)
{
    fs::create_directories(path);
    if (::chmod(path.c_str(), S_IRWXU) != 0) {
        throw std::runtime_error("cannot set mode 0700 on directory " + path.string() +
                                 ": " + std::strerror(errno));
    }
}

void write_bytes(const fs::path& path, const ByteBuffer& bytes, mode_t mode)
{
    if (bytes.empty()) {
        throw std::runtime_error("refusing to write empty file: " + path.string());
    }
    std::ofstream output(path, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("cannot create file: " + path.string());
    }
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output.good()) {
        throw std::runtime_error("failed writing file: " + path.string());
    }
    output.close();
    if (::chmod(path.c_str(), mode) != 0) {
        throw std::runtime_error("cannot set file permissions: " + path.string());
    }
}

void write_private_key_pem(const fs::path& path, const KeyPair& key_pair)
{
    if (key_pair.private_key.key.size() != 32) {
        throw std::runtime_error("generated private key is not NIST P-256");
    }

    EC_KEY* ec_key = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    BIGNUM* private_bn = BN_bin2bn(key_pair.private_key.key.data(),
                                   static_cast<int>(key_pair.private_key.key.size()), nullptr);
    BN_CTX* bn_context = BN_CTX_new();
    EC_POINT* public_point = nullptr;
    EVP_PKEY* evp_key = nullptr;
    BIO* bio = nullptr;
    int fd = -1;

    auto cleanup = [&]() {
        if (bio) BIO_free_all(bio);
        else if (fd >= 0) ::close(fd);
        if (evp_key) EVP_PKEY_free(evp_key);
        if (ec_key) EC_KEY_free(ec_key);
        if (public_point) EC_POINT_free(public_point);
        if (bn_context) BN_CTX_free(bn_context);
        if (private_bn) BN_clear_free(private_bn);
    };

    try {
        if (!ec_key || !private_bn || !bn_context) {
            throw std::runtime_error("OpenSSL allocation failed while preparing private key");
        }
        const EC_GROUP* group = EC_KEY_get0_group(ec_key);
        public_point = EC_POINT_new(group);
        if (!public_point || EC_KEY_set_private_key(ec_key, private_bn) != 1 ||
            EC_POINT_mul(group, public_point, private_bn, nullptr, nullptr, bn_context) != 1 ||
            EC_KEY_set_public_key(ec_key, public_point) != 1 || EC_KEY_check_key(ec_key) != 1) {
            throw std::runtime_error("cannot construct a valid P-256 OpenSSL key");
        }

        // Check that the public coordinates represented in Vanetza's key pair
        // correspond to the private scalar before exporting the PEM.
        BIGNUM* x = BN_new();
        BIGNUM* y = BN_new();
        std::array<unsigned char, 32> x_bytes{};
        std::array<unsigned char, 32> y_bytes{};
        const bool point_ok = x && y &&
            EC_POINT_get_affine_coordinates(group, public_point, x, y, bn_context) == 1 &&
            BN_bn2binpad(x, x_bytes.data(), static_cast<int>(x_bytes.size())) ==
                static_cast<int>(x_bytes.size()) &&
            BN_bn2binpad(y, y_bytes.data(), static_cast<int>(y_bytes.size())) ==
                static_cast<int>(y_bytes.size());
        if (x) BN_free(x);
        if (y) BN_free(y);
        if (!point_ok ||
            !std::equal(x_bytes.begin(), x_bytes.end(), key_pair.public_key.x.begin()) ||
            !std::equal(y_bytes.begin(), y_bytes.end(), key_pair.public_key.y.begin())) {
            throw std::runtime_error("generated P-256 private/public key pair is inconsistent");
        }

        evp_key = EVP_PKEY_new();
        if (!evp_key || EVP_PKEY_assign_EC_KEY(evp_key, ec_key) != 1) {
            throw std::runtime_error("cannot wrap P-256 key in EVP_PKEY");
        }
        ec_key = nullptr; // ownership transferred to EVP_PKEY

        fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
        if (fd < 0) {
            throw std::runtime_error("cannot create private-key file " + path.string() +
                                     ": " + std::strerror(errno));
        }
        bio = BIO_new_fd(fd, BIO_CLOSE);
        if (!bio) {
            throw std::runtime_error("cannot create OpenSSL BIO for " + path.string());
        }
        fd = -1; // BIO owns fd
        if (PEM_write_bio_PrivateKey(bio, evp_key, nullptr, nullptr, 0, nullptr, nullptr) != 1 ||
            BIO_flush(bio) != 1) {
            throw std::runtime_error("OpenSSL failed writing PKCS#8 PEM private key: " + path.string());
        }
        BIO_free_all(bio);
        bio = nullptr;
        EVP_PKEY_free(evp_key);
        evp_key = nullptr;
        BN_clear_free(private_bn);
        private_bn = nullptr;
        BN_CTX_free(bn_context);
        bn_context = nullptr;
        EC_POINT_free(public_point);
        public_point = nullptr;
    } catch (...) {
        cleanup();
        throw;
    }
}

void assign_octets(OCTET_STRING_t& destination, const ByteBuffer& source)
{
    if (source.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
        OCTET_STRING_fromBuf(&destination,
            reinterpret_cast<const char*>(source.data()),
            static_cast<int>(source.size())) != 0) {
        throw std::runtime_error("cannot allocate ASN.1 OCTET STRING");
    }
}

PrivateKey to_v3_private_key(const vanetza::security::ecdsa256::PrivateKey& input)
{
    PrivateKey output;
    output.type = vanetza::security::KeyType::NistP256;
    output.key.assign(input.key.begin(), input.key.end());
    return output;
}

void set_verification_key(Certificate& certificate,
                          const vanetza::security::ecdsa256::PublicKey& public_key)
{
    auto& indicator = certificate->toBeSigned.verifyKeyIndicator;
    indicator.present = Vanetza_Security_VerificationKeyIndicator_PR_verificationKey;
    auto& verification_key = indicator.choice.verificationKey;
    verification_key.present = Vanetza_Security_PublicVerificationKey_PR_ecdsaNistP256;
    verification_key.choice.ecdsaNistP256 =
        v3::to_asn1(vanetza::security::compress_public_key(public_key));
}

void set_encryption_key(Certificate& certificate,
                        const vanetza::security::ecdsa256::PublicKey& public_key)
{
    certificate->toBeSigned.encryptionKey =
        vanetza::asn1::allocate<v3::asn1::PublicEncryptionKey>();
    auto& encryption_key = certificate->toBeSigned.encryptionKey->publicKey;
    encryption_key.present = Vanetza_Security_BasePublicEncryptionKey_PR_eciesNistP256;
    encryption_key.choice.eciesNistP256 =
        v3::to_asn1(vanetza::security::compress_public_key(public_key));
}

void set_issuer(Certificate& certificate, const Certificate* issuer)
{
    if (!issuer) {
        certificate->issuer.present = Vanetza_Security_IssuerIdentifier_PR_self;
        certificate->issuer.choice.self = Vanetza_Security_HashAlgorithm_sha256;
        return;
    }
    const auto digest = issuer->calculate_digest();
    if (!digest) {
        throw std::invalid_argument("issuer certificate has no canonical digest");
    }
    certificate->issuer.present = Vanetza_Security_IssuerIdentifier_PR_sha256AndDigest;
    assign_octets(certificate->issuer.choice.sha256AndDigest,
                  ByteBuffer(digest->begin(), digest->end()));
}

void set_subject_name(Certificate& certificate, const std::string& name)
{
    if (name.empty()) throw std::invalid_argument("CA subject name must not be empty");
    certificate->toBeSigned.id.present = Vanetza_Security_CertificateId_PR_name;
    const ByteBuffer bytes(name.begin(), name.end());
    assign_octets(certificate->toBeSigned.id.choice.name, bytes);
}

void initialize_certificate(Certificate& certificate,
                            const vanetza::security::ecdsa256::PublicKey& subject_key,
                            const Certificate* issuer, int validity_days,
                            Clock::time_point now)
{
    if (validity_days < 1 || validity_days > kMaxValidityDays) {
        throw std::invalid_argument("validity must be between 1 and " +
                                    std::to_string(kMaxValidityDays) + " days");
    }
    certificate->version = 3;
    certificate->type = Vanetza_Security_CertificateType_explicit;
    set_issuer(certificate, issuer);
    const std::array<char, 3> craca_id{{0, 0, 0}};
    assign_octets(certificate->toBeSigned.cracaId,
                  ByteBuffer(craca_id.begin(), craca_id.end()));
    certificate->toBeSigned.crlSeries = 0;
    certificate->toBeSigned.validityPeriod.start =
        v3::convert_time32(now - std::chrono::hours(1));
    certificate->toBeSigned.validityPeriod.duration.present =
        Vanetza_Security_Duration_PR_hours;
    certificate->toBeSigned.validityPeriod.duration.choice.hours =
        static_cast<unsigned short>(validity_days * 24);
    set_verification_key(certificate, subject_key);
}

void add_cam_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;
    v3::add_psid_group_permission(
        group, aid::CA, ByteBuffer{0x01, 0xff, 0xfc}, ByteBuffer{0xff, 0x00, 0x03});
    certificate.add_cert_issue_permission(group);
}

void add_denm_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;
    v3::add_psid_group_permission(
        group, aid::DEN, ByteBuffer{0x01, 0xff, 0xff, 0xff},
        ByteBuffer{0xff, 0x00, 0x00, 0x00});
    certificate.add_cert_issue_permission(group);
}

void add_cpm_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;
    v3::add_psid_group_permission(
        group, kCpmAid, ByteBuffer{0x01}, ByteBuffer{0xff});
    certificate.add_cert_issue_permission(group);
}

void add_vam_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;
    // ETSI TS 103 300-3 V2.3.1: VAM SSP BitmapSsp value 01.
    // Constrain all eight bits to that exact value when delegating.
    v3::add_psid_group_permission(
        group, kVamAid, ByteBuffer{0x01}, ByteBuffer{0xff});
    certificate.add_cert_issue_permission(group);
}

void add_srem_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;

    // SREM AID 140: delegate exactly the seven-octet SSP
    // 03 C0 00 00 00 00 00. An all-FF mask prevents broader delegation.
    v3::add_psid_group_permission(
        group,
        kSremAid,
        ByteBuffer{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00},
        ByteBuffer{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
    certificate.add_cert_issue_permission(group);
}

void add_ssem_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;

    v3::add_psid_group_permission(
        group,
        kSsemAid,
        ByteBuffer{0x01},
        ByteBuffer{0xFF});
    certificate.add_cert_issue_permission(group);
}

void add_spatem_issue_permissions(Certificate& certificate)
{
    auto* group = vanetza::asn1::allocate<v3::asn1::PsidGroupPermissions>();
    group->subjectPermissions.present =
        Vanetza_Security_SubjectPermissions_PR_explicit;
    v3::add_psid_group_permission(
        group, kSpatemAid, ByteBuffer{0x01, 0x80}, ByteBuffer{0xff, 0xff});
    certificate.add_cert_issue_permission(group);
}

void add_issue_permissions(Certificate& certificate, const std::string& profile)
{
    if (profile == "vehicle-cam-only") {
        add_cam_issue_permissions(certificate);
    } else if (profile == "vehicle-denm-only") {
        add_denm_issue_permissions(certificate);
    } else if (profile == "vehicle-dual-aid") {
        add_cam_issue_permissions(certificate);
        add_denm_issue_permissions(certificate);
    } else if (profile == "vehicle-vam") {
        add_vam_issue_permissions(certificate);
    } else if (profile == "vehicle-srem") {
        add_srem_issue_permissions(certificate);
    } else if (profile == "vehicle-ssem") {
        add_ssem_issue_permissions(certificate);
    } else if (profile == "spatem-rsu") {
        add_spatem_issue_permissions(certificate);
    } else if (profile == "cpm-rsu") {
        add_cpm_issue_permissions(certificate);
    }
}

void add_cam_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(aid::CA, ByteBuffer{0x01, 0x00, 0x00});
}

void add_denm_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(aid::DEN, ByteBuffer{0x01, 0x00, 0x00, 0x00});
}

void add_dual_application_permissions(Certificate& certificate)
{
    add_cam_application_permissions(certificate);
    add_denm_application_permissions(certificate);
}

void add_spatem_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(
        kSpatemAid, ByteBuffer{0x01, 0x80});
}

void add_cpm_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(kCpmAid, ByteBuffer{0x01});
}

void add_vam_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(kVamAid, ByteBuffer{0x01});
}

void add_srem_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(
        kSremAid,
        ByteBuffer{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00});
}

void add_ssem_application_permissions(Certificate& certificate)
{
    certificate.add_app_permission(kSsemAid, ByteBuffer{0x01});
}

void add_application_permissions(Certificate& certificate, const std::string& profile)
{
    if (profile == "vehicle-cam-only") {
        add_cam_application_permissions(certificate);
    } else if (profile == "vehicle-denm-only") {
        add_denm_application_permissions(certificate);
    } else if (profile == "vehicle-dual-aid") {
        add_dual_application_permissions(certificate);
    } else if (profile == "vehicle-vam") {
        add_vam_application_permissions(certificate);
    } else if (profile == "vehicle-srem") {
        add_srem_application_permissions(certificate);
    } else if (profile == "vehicle-ssem") {
        add_ssem_application_permissions(certificate);
    } else if (profile == "spatem-rsu") {
        add_spatem_application_permissions(certificate);
    } else if (profile == "cpm-rsu") {
        add_cpm_application_permissions(certificate);
    }
}

ByteBuffer calculate_primary_certificate_digest(Backend& backend,
                                                 HashAlgorithm algorithm,
                                                 const Certificate& subject,
                                                 const Certificate* issuer)
{
    if (algorithm == HashAlgorithm::Unspecified) {
        throw std::invalid_argument("certificate signature hash algorithm is unspecified");
    }

    if (subject.issuer_is_self() && issuer) {
        throw std::invalid_argument("self-signed certificate must not have an external issuer");
    }
    if (!subject.issuer_is_self() && !issuer) {
        throw std::invalid_argument("non-self-signed certificate requires its issuer");
    }

    auto canonical_subject = subject.canonicalize();
    if (!canonical_subject) {
        throw std::invalid_argument("subject certificate cannot be canonicalized");
    }
    const ByteBuffer tbs_input = vanetza::asn1::encode_oer(
        asn_DEF_Vanetza_Security_ToBeSignedCertificate,
        &canonical_subject->content()->toBeSigned);

    ByteBuffer issuer_input;
    if (!subject.issuer_is_self()) {
        const auto expected = subject.issuer_digest();
        const auto actual = issuer->calculate_digest();
        if (!expected || !actual || *expected != *actual) {
            throw std::invalid_argument("issuer digest does not match supplied issuer certificate");
        }
        auto canonical_issuer = issuer->canonicalize();
        if (!canonical_issuer) {
            throw std::invalid_argument("issuer certificate cannot be canonicalized");
        }
        issuer_input = canonical_issuer->encode();
    }

    const ByteBuffer data_hash = backend.calculate_hash(algorithm, tbs_input);
    const ByteBuffer issuer_hash = backend.calculate_hash(algorithm, issuer_input);
    ByteBuffer concatenated;
    concatenated.reserve(data_hash.size() + issuer_hash.size());
    concatenated.insert(concatenated.end(), data_hash.begin(), data_hash.end());
    concatenated.insert(concatenated.end(), issuer_hash.begin(), issuer_hash.end());
    return backend.calculate_hash(algorithm, concatenated);
}

void set_primary_signature(Certificate& certificate, const Signature& signature)
{
    if (signature.r.size() != vanetza::security::key_length(signature.type) ||
        signature.s.size() != vanetza::security::key_length(signature.type)) {
        throw std::invalid_argument("ECC certificate signature has an invalid component size");
    }

    if (certificate->signature) {
        vanetza::asn1::free(asn_DEF_Vanetza_Security_Signature, certificate->signature);
    }
    certificate->signature = vanetza::asn1::allocate<v3::asn1::Signature>();

    v3::asn1::EccP256CurvePoint* r256 = nullptr;
    v3::asn1::EccP384CurvePoint* r384 = nullptr;
    OCTET_STRING_t* s = nullptr;
    switch (signature.type) {
        case vanetza::security::KeyType::NistP256:
            certificate->signature->present =
                Vanetza_Security_Signature_PR_ecdsaNistP256Signature;
            r256 = &certificate->signature->choice.ecdsaNistP256Signature.rSig;
            s = &certificate->signature->choice.ecdsaNistP256Signature.sSig;
            break;
        case vanetza::security::KeyType::BrainpoolP256r1:
            certificate->signature->present =
                Vanetza_Security_Signature_PR_ecdsaBrainpoolP256r1Signature;
            r256 = &certificate->signature->choice.ecdsaBrainpoolP256r1Signature.rSig;
            s = &certificate->signature->choice.ecdsaBrainpoolP256r1Signature.sSig;
            break;
        case vanetza::security::KeyType::BrainpoolP384r1:
            certificate->signature->present =
                Vanetza_Security_Signature_PR_ecdsaBrainpoolP384r1Signature;
            r384 = &certificate->signature->choice.ecdsaBrainpoolP384r1Signature.rSig;
            s = &certificate->signature->choice.ecdsaBrainpoolP384r1Signature.sSig;
            break;
        default:
            throw std::invalid_argument("unsupported ECC certificate signature type");
    }
    if (r256) {
        r256->present = Vanetza_Security_EccP256CurvePoint_PR_x_only;
        assign_octets(r256->choice.x_only, signature.r);
    } else {
        r384->present = Vanetza_Security_EccP384CurvePoint_PR_x_only;
        assign_octets(r384->choice.x_only, signature.r);
    }
    assign_octets(*s, signature.s);
}

void sign_primary_certificate(Certificate& subject, const Certificate* issuer,
                              Backend& backend,
                              const vanetza::security::ecdsa256::PrivateKey& issuer_key)
{
    const Certificate& signer = subject.issuer_is_self() ? subject : *issuer;
    const auto public_key = v3::get_public_key(*signer.content());
    if (!public_key || public_key->type != vanetza::security::KeyType::NistP256) {
        throw std::invalid_argument("issuer certificate has no supported NIST P-256 verification key");
    }

    PrivateKey private_key = to_v3_private_key(issuer_key);
    const HashAlgorithm algorithm = v3::specified_hash_algorithm(public_key->type);
    const ByteBuffer digest = calculate_primary_certificate_digest(
        backend, algorithm, subject, issuer);
    const Signature signature = backend.sign_digest(private_key, digest);
    if (!backend.verify_digest(*public_key, digest, signature)) {
        throw std::invalid_argument("issuer private key does not match issuer certificate public key");
    }
    set_primary_signature(subject, signature);
}

bool verify_primary_certificate(const Certificate& subject,
                                const Certificate* issuer, Backend& backend)
{
    try {
        const Certificate& signer = subject.issuer_is_self() ? subject : *issuer;
        const auto public_key = v3::get_public_key(*signer.content());
        const auto signature = v3::get_signature(*subject.content());
        if (!public_key || !signature || public_key->type != signature->type) return false;
        const HashAlgorithm algorithm = v3::specified_hash_algorithm(public_key->type);
        const ByteBuffer digest = calculate_primary_certificate_digest(
            backend, algorithm, subject, issuer);
        return backend.verify_digest(*public_key, digest, *signature);
    } catch (const std::exception&) {
        return false;
    }
}

Certificate canonical_certificate(Certificate certificate)
{
    auto canonical = certificate.canonicalize();
    if (!canonical) {
        throw std::runtime_error("generated V3 certificate cannot be canonicalized");
    }
    std::string error;
    if (!canonical->validate(error)) {
        throw std::runtime_error("generated V3 certificate violates ASN.1 constraints: " + error);
    }
    if (!canonical->is_canonical()) {
        throw std::runtime_error("generated V3 certificate is not in canonical form");
    }
    return std::move(*canonical);
}

Certificate build_root(Backend& backend, const KeyPair& subject_key,
                       int validity_days, Clock::time_point now,
                       const std::string& profile)
{
    Certificate certificate;
    initialize_certificate(certificate, subject_key.public_key, nullptr,
                            validity_days, now);

    if (profile == "spatem-rsu") {
        set_subject_name(certificate, "V2X SPATEM RSU Root CA");
    } else if (profile == "cpm-rsu") {
        set_subject_name(certificate, "V2X CPM RSU Root CA");
    } else {
        set_subject_name(certificate, "V2X Vehicle Root CA");
    }
    add_issue_permissions(certificate, profile);

    certificate.add_app_permission(aid::CRL, ByteBuffer{0x01});
    certificate.add_app_permission(aid::CTL, ByteBuffer{0x18});
    sign_primary_certificate(certificate, nullptr, backend, subject_key.private_key);
    return canonical_certificate(std::move(certificate));
}

Certificate build_aa(Backend& backend, const KeyPair& issuer_key,
                     const Certificate& issuer_certificate,
                     const KeyPair& subject_key,
                     int validity_days, Clock::time_point now,
                     const std::string& profile)
{
    Certificate certificate;
    initialize_certificate(certificate, subject_key.public_key,
                            &issuer_certificate, validity_days, now);

    if (profile == "spatem-rsu") {
        set_subject_name(certificate, "V2X SPATEM RSU Authorization Authority");
    } else if (profile == "cpm-rsu") {
        set_subject_name(certificate, "V2X CPM RSU Authorization Authority");
    } else {
        set_subject_name(certificate, "V2X Vehicle Authorization Authority");
    }
    add_issue_permissions(certificate, profile);

    set_encryption_key(certificate, subject_key.public_key);
    sign_primary_certificate(certificate, &issuer_certificate,
                             backend, issuer_key.private_key);
    return canonical_certificate(std::move(certificate));
}

Certificate build_ticket(Backend& backend, const KeyPair& issuer_key,
                         const Certificate& issuer_certificate,
                         const KeyPair& subject_key,
                         int validity_days, Clock::time_point now,
                         const std::string& profile)
{
    Certificate certificate;
    initialize_certificate(certificate, subject_key.public_key,
                            &issuer_certificate, validity_days, now);
    certificate->toBeSigned.id.present = Vanetza_Security_CertificateId_PR_none;

    add_application_permissions(certificate, profile);
    sign_primary_certificate(certificate, &issuer_certificate,
                             backend, issuer_key.private_key);
    return canonical_certificate(std::move(certificate));
}

std::string hex_bytes(const ByteBuffer& bytes)
{
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const auto byte : bytes) out << std::setw(2) << static_cast<unsigned>(byte);
    return out.str();
}

std::string cert_digest(const Certificate& certificate)
{
    const auto digest = certificate.calculate_digest();
    if (!digest) throw std::runtime_error("cannot calculate generated certificate HashedId8");
    return hex_bytes(ByteBuffer(digest->begin(), digest->end()));
}

CrlArtifact build_crl(Backend& backend, const KeyPair& root_key,
                      const Certificate& root, const Certificate& aa,
                      const Options& options, Clock::time_point now)
{
    using CrlData = Vanetza_Security_EtsiTs102941Data_t;
    using CrlEntry = Vanetza_Security_CrlEntry_t;

    const auto root_digest = root.calculate_digest();
    const auto aa_digest = aa.calculate_digest();
    if (!root_digest || !aa_digest) {
        throw std::runtime_error("cannot calculate Root or AA digest for CRL");
    }
    if (!root.valid_at_timepoint(now) || !root.valid_for_application(kCrlAid) ||
        v3::get_app_permissions(*root.content(), kCrlAid) != ByteBuffer{0x01}) {
        throw std::runtime_error("Root is not authorized to sign the AID 622 CRL");
    }

    const v3::Time32 this_update = v3::convert_time32(now);
    if (options.crl_validity_seconds >
        std::numeric_limits<v3::Time32>::max() - this_update) {
        throw std::runtime_error("--crl-validity-seconds exceeds ITS Time32 range");
    }
    const v3::Time32 next_update =
        this_update + options.crl_validity_seconds;

    auto crl_data = vanetza::asn1::make_unique<CrlData>(
        asn_DEF_Vanetza_Security_EtsiTs102941Data);
    crl_data->version = Vanetza_Security_Version_v1;
    crl_data->content.present =
        Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList;
    auto& tbs_crl = crl_data->content.choice.certificateRevocationList;
    tbs_crl.version = Vanetza_Security_Version_v1;
    tbs_crl.thisUpdate = this_update;
    tbs_crl.nextUpdate = next_update;

    if (options.revoke_aa) {
        auto entry = vanetza::asn1::make_unique<CrlEntry>(
            asn_DEF_Vanetza_Security_CrlEntry);
        assign_octets(*entry, ByteBuffer(aa_digest->begin(), aa_digest->end()));
        if (ASN_SEQUENCE_ADD(&tbs_crl.entries.list, entry.get()) != 0) {
            throw std::runtime_error("cannot add AA digest to CRL entries");
        }
        entry.release();
    }

    std::string validation_error;
    if (!vanetza::asn1::validate(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            crl_data.get(), validation_error)) {
        throw std::runtime_error("generated CRL violates ASN.1 constraints: " +
                                 validation_error);
    }
    const auto encoded_crl = vanetza::asn1::encode_oer(
        asn_DEF_Vanetza_Security_EtsiTs102941Data, crl_data.get());
    if (encoded_crl.empty()) {
        throw std::runtime_error("cannot OER-encode generated CRL");
    }

    vanetza::ManualRuntime runtime{now};
    vanetza::PositionFix fix{};
    fix.timestamp = now;
    fix.latitude = vanetza::units::GeoAngle::from_value(0.0);
    fix.longitude = vanetza::units::GeoAngle::from_value(0.0);
    fix.confidence.semi_major = vanetza::units::Length::from_value(1.0);
    fix.confidence.semi_minor = vanetza::units::Length::from_value(1.0);
    fix.confidence.orientation = vanetza::units::TrueNorth::from_value(0.0);
    if (!static_cast<bool>(fix.confidence)) {
        throw std::runtime_error("cannot construct CRL signing position");
    }
    vanetza::StoredPositionProvider position;
    position.position_fix(fix);

    v3::TrustStore trust_store;
    trust_store.insert(root);
    v3::IssuerMemoryLookup issuer_lookup;
    if (!issuer_lookup.insert(root)) {
        throw std::runtime_error("cannot register CRL Root issuer");
    }
    v3::DefaultLocationChecker location_checker;
    v3::DefaultCertificateValidator validator;
    validator.use_runtime(&runtime);
    validator.use_position_provider(&position);
    validator.use_location_checker(&location_checker);
    validator.use_issuer_lookup(&issuer_lookup);
    validator.use_trust_store(&trust_store);

    v3::StaticCertificateProvider provider(
        root, to_v3_private_key(root_key.private_key));
    v3::DefaultSignHeaderPolicy sign_policy(runtime, position, provider);
    sign_policy.request_certificate();
    v3::StraightSignService signer(provider, backend, sign_policy, validator);

    sec::SignRequest request{};
    request.its_aid = kCrlAid;
    request.permissions = ByteBuffer{0x01};
    request.plain_message[vanetza::OsiLayer::Application] =
        ByteBuffer(encoded_crl.begin(), encoded_crl.end());
    const auto sign_confirm = signer.sign(std::move(request));
    if (!sign_confirm.secured_message) {
        throw std::runtime_error(
            "Root CRL signing failed: " +
            std::to_string(static_cast<unsigned>(sign_confirm.error)));
    }
    const auto* signed_message = boost::get<v3::SecuredMessage>(
        &*sign_confirm.secured_message);
    if (!signed_message || signed_message->protocol_version() != 3 ||
        !signed_message->is_signed() || signed_message->is_encrypted() ||
        signed_message->its_aid() != kCrlAid ||
        !v3::contains_certificate(signed_message->signer_identifier())) {
        throw std::runtime_error("Root CRL envelope has an invalid V3 profile");
    }

    sec::StraightVerifyService verifier(runtime, backend, position);
    verifier.use_certificate_validator(&validator);
    const auto verify_confirm = verifier.verify(*signed_message);
    if (verify_confirm.report != sec::VerificationReport::Success ||
        verify_confirm.its_aid != kCrlAid ||
        !verify_confirm.certificate_id ||
        *verify_confirm.certificate_id != *root_digest) {
        throw std::runtime_error("Root CRL signature verification failed");
    }

    const auto* outer_data = signed_message->content();
    if (!outer_data || !outer_data->content ||
        outer_data->content->present !=
            Vanetza_Security_Ieee1609Dot2Content_PR_signedData ||
        !outer_data->content->choice.signedData ||
        v3::get_payload(outer_data->content->choice.signedData) != encoded_crl) {
        throw std::runtime_error("Root CRL signature does not cover the generated payload");
    }

    const ByteBuffer envelope = signed_message->encode();
    v3::SecuredMessage roundtrip;
    if (envelope.empty() || !roundtrip.decode(envelope) ||
        roundtrip.encode() != envelope) {
        throw std::runtime_error("Root CRL envelope OER round-trip is not byte-exact");
    }

    return CrlArtifact{
        envelope, this_update, next_update,
        static_cast<std::size_t>(tbs_crl.entries.list.count)};
}

void write_certificate(const fs::path& path, const Certificate& certificate)
{
    std::string error;
    if (!certificate.validate(error)) {
        throw std::runtime_error("refusing to persist ASN.1-invalid certificate: " + error);
    }
    write_bytes(path, certificate.encode(), S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
}

void write_text(const fs::path& path, const std::string& content, mode_t mode)
{
    std::ofstream output(path, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!output) throw std::runtime_error("cannot create file: " + path.string());
    output << content;
    output.flush();
    if (!output.good()) throw std::runtime_error("failed writing file: " + path.string());
    output.close();
    if (::chmod(path.c_str(), mode) != 0) {
        throw std::runtime_error("cannot set file permissions: " + path.string());
    }
}

bool octet_string_equals(const OCTET_STRING_t& actual,
                         const ByteBuffer& expected)
{
    return actual.size == expected.size() &&
           (expected.empty() ||
            (actual.buf &&
             std::memcmp(actual.buf, expected.data(), expected.size()) == 0));
}

std::string octet_string_hex(const OCTET_STRING_t& value)
{
    if (value.size != 0 && !value.buf) {
        throw std::runtime_error("invalid ASN.1 OCTET STRING buffer");
    }

    std::ostringstream output;
    output << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < value.size; ++index) {
        output << std::setw(2)
               << static_cast<unsigned>(value.buf[index]);
    }
    return output.str();
}

const Vanetza_Security_BitmapSspRange_t&
require_vam_issue_ssp_range(const Certificate& certificate,
                            const std::string& certificate_name)
{
    const auto* content = certificate.content();
    if (!content) {
        throw std::runtime_error(
            certificate_name + " has no ASN.1 certificate content");
    }

    const auto* groups = content->toBeSigned.certIssuePermissions;
    if (!groups || groups->list.count != 1 || !groups->list.array) {
        throw std::runtime_error(
            certificate_name +
            " VAM certIssuePermissions must contain exactly one group");
    }

    const auto* group = groups->list.array[0];
    if (!group ||
        group->subjectPermissions.present !=
            Vanetza_Security_SubjectPermissions_PR_explicit) {
        throw std::runtime_error(
            certificate_name +
            " VAM subjectPermissions must use the explicit choice");
    }

    const auto& ranges = group->subjectPermissions.choice.Explicit.list;
    if (ranges.count != 1 || !ranges.array || !ranges.array[0]) {
        throw std::runtime_error(
            certificate_name +
            " VAM subjectPermissions must contain exactly one PSID range");
    }

    const auto* permission = ranges.array[0];
    if (permission->psid !=
            static_cast<decltype(permission->psid)>(kVamAid) ||
        !permission->sspRange ||
        permission->sspRange->present !=
            Vanetza_Security_SspRange_PR_bitmapSspRange) {
        throw std::runtime_error(
            certificate_name +
            " AID 638 must use the bitmapSspRange choice");
    }

    const auto& bitmap = permission->sspRange->choice.bitmapSspRange;
    if (!octet_string_equals(bitmap.sspValue, ByteBuffer{0x01}) ||
        !octet_string_equals(bitmap.sspBitmask, ByteBuffer{0xff})) {
        throw std::runtime_error(
            certificate_name +
            " AID 638 BitmapSspRange must be value=01 mask=FF");
    }

    return bitmap;
}

const OCTET_STRING_t&
require_vam_application_bitmap_ssp(const Certificate& certificate,
                                   const std::string& certificate_name)
{
    const auto* content = certificate.content();
    if (!content) {
        throw std::runtime_error(
            certificate_name + " has no ASN.1 certificate content");
    }

    const auto* permissions = content->toBeSigned.appPermissions;
    if (!permissions || permissions->list.count != 1 ||
        !permissions->list.array || !permissions->list.array[0]) {
        throw std::runtime_error(
            certificate_name +
            " VAM appPermissions must contain exactly one entry");
    }

    const auto* permission = permissions->list.array[0];
    if (permission->psid !=
            static_cast<decltype(permission->psid)>(kVamAid) ||
        !permission->ssp ||
        permission->ssp->present !=
            Vanetza_Security_ServiceSpecificPermissions_PR_bitmapSsp) {
        throw std::runtime_error(
            certificate_name +
            " AID 638 must contain the bitmapSsp choice");
    }

    const auto& bitmap = permission->ssp->choice.bitmapSsp;
    if (!octet_string_equals(bitmap, ByteBuffer{0x01})) {
        throw std::runtime_error(
            certificate_name +
            " AID 638 BitmapSsp must contain exactly 01");
    }

    return bitmap;
}

const Vanetza_Security_BitmapSspRange_t&
require_srem_issue_ssp_range(
    const Certificate& certificate,
    const std::string& certificate_name)
{
    const auto* content = certificate.content();
    if (!content) {
        throw std::runtime_error(
            certificate_name + " has no ASN.1 certificate content");
    }

    const auto* groups = content->toBeSigned.certIssuePermissions;
    if (!groups || groups->list.count != 1 || !groups->list.array ||
        !groups->list.array[0]) {
        throw std::runtime_error(
            certificate_name +
            " SREM certIssuePermissions must contain exactly one group");
    }

    const auto* group = groups->list.array[0];
    if (group->subjectPermissions.present !=
        Vanetza_Security_SubjectPermissions_PR_explicit) {
        throw std::runtime_error(
            certificate_name +
            " SREM subjectPermissions must use the explicit choice");
    }

    const auto& ranges = group->subjectPermissions.choice.Explicit.list;
    if (ranges.count != 1 || !ranges.array || !ranges.array[0]) {
        throw std::runtime_error(
            certificate_name +
            " SREM subjectPermissions must contain exactly one PSID range");
    }

    const auto* permission = ranges.array[0];
    if (permission->psid !=
            static_cast<decltype(permission->psid)>(kSremAid) ||
        !permission->sspRange ||
        permission->sspRange->present !=
            Vanetza_Security_SspRange_PR_bitmapSspRange) {
        throw std::runtime_error(
            certificate_name +
            " AID 140 must use the bitmapSspRange choice");
    }

    const auto& bitmap = permission->sspRange->choice.bitmapSspRange;
    if (!octet_string_equals(
            bitmap.sspValue,
            ByteBuffer{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00}) ||
        !octet_string_equals(
            bitmap.sspBitmask,
            ByteBuffer{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF})) {
        throw std::runtime_error(
            certificate_name +
            " AID 140 BitmapSspRange must be exact "
            "value=03C00000000000 mask=FFFFFFFFFFFFFF");
    }

    return bitmap;
}

const OCTET_STRING_t&
require_srem_application_bitmap_ssp(
    const Certificate& certificate,
    const std::string& certificate_name)
{
    const auto* content = certificate.content();
    if (!content) {
        throw std::runtime_error(
            certificate_name + " has no ASN.1 certificate content");
    }

    const auto* permissions = content->toBeSigned.appPermissions;
    if (!permissions || permissions->list.count != 1 ||
        !permissions->list.array || !permissions->list.array[0]) {
        throw std::runtime_error(
            certificate_name +
            " SREM appPermissions must contain exactly one entry");
    }

    const auto* permission = permissions->list.array[0];
    if (permission->psid !=
            static_cast<decltype(permission->psid)>(kSremAid) ||
        !permission->ssp ||
        permission->ssp->present !=
            Vanetza_Security_ServiceSpecificPermissions_PR_bitmapSsp) {
        throw std::runtime_error(
            certificate_name +
            " AID 140 must contain the bitmapSsp choice");
    }

    const auto& bitmap = permission->ssp->choice.bitmapSsp;
    if (!octet_string_equals(
            bitmap,
            ByteBuffer{0x03, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00})) {
        throw std::runtime_error(
            certificate_name +
            " AID 140 BitmapSsp must contain exactly 03C00000000000");
    }

    return bitmap;
}

void validate_chain(const Certificate& root, const Certificate& aa,
                    const std::vector<TicketArtifact>& tickets,
                    Backend& backend, Clock::time_point now,
                    const std::string& profile)
{
    if (!root.issuer_is_self() || !verify_primary_certificate(root, nullptr, backend)) {
        throw std::runtime_error("Root self-signature verification failed");
    }
    if (!aa.is_ca_certificate() || !verify_primary_certificate(aa, &root, backend)) {
        throw std::runtime_error("AA classification or Root signature verification failed");
    }
    const std::vector<ItsAid> application_ids = profile_application_ids(profile);
    const std::vector<ItsAid> known_ids{
        aid::CA, aid::DEN, kVamAid, kSremAid, kSsemAid, kSpatemAid,
        kCpmAid};

    for (const ItsAid known_id : known_ids) {
        const bool expected = std::find(
            application_ids.begin(), application_ids.end(), known_id) !=
            application_ids.end();
        if (root.is_allowed_to_issue(known_id) != expected ||
            aa.is_allowed_to_issue(known_id) != expected) {
            throw std::runtime_error(
                "Root/AA issue permissions do not match profile " + profile);
        }
    }

    if (profile == "vehicle-vam") {
        require_vam_issue_ssp_range(root, "Root");
        require_vam_issue_ssp_range(aa, "AA");
    } else if (profile == "vehicle-srem") {
        require_srem_issue_ssp_range(root, "Root");
        require_srem_issue_ssp_range(aa, "AA");
    }

    if (!root.valid_at_timepoint(now) || !aa.valid_at_timepoint(now)) {
        throw std::runtime_error("Root or AA is not valid at issuance time");
    }

    for (const auto& ticket : tickets) {
        const Certificate& at = ticket.certificate;
        if (!at.is_at_certificate()) {
            throw std::runtime_error(ticket.vehicle_id + " is not recognized as an AT certificate");
        }
        if (!at.valid_at_timepoint(now)) {
            throw std::runtime_error(ticket.vehicle_id + " AT is not valid at issuance time");
        }
        for (const ItsAid known_id : known_ids) {
            const bool expected = std::find(
                application_ids.begin(), application_ids.end(), known_id) !=
                application_ids.end();
            if (at.valid_for_application(known_id) != expected) {
                throw std::runtime_error(
                    ticket.vehicle_id + " AT application permissions do not match profile " +
                    profile);
            }
            if (expected) {
                const ByteBuffer actual_ssp =
                    v3::get_app_permissions(*at.content(), known_id);
                if (actual_ssp != expected_application_ssp(profile, known_id)) {
                    throw std::runtime_error(
                        ticket.vehicle_id + " AT SSP does not match profile " + profile);
                }
            }
        }

        if (profile == "vehicle-vam") {
            require_vam_application_bitmap_ssp(
                at, ticket.vehicle_id + " AT");
        } else if (profile == "vehicle-srem") {
            require_srem_application_bitmap_ssp(
                at, ticket.vehicle_id + " AT");
        }

        if (!verify_primary_certificate(at, &aa, backend)) {
            throw std::runtime_error(ticket.vehicle_id + " AT primary signature verification failed");
        }
    }
}

void write_generation(const fs::path& stage, const KeyPair& root_key,
                      const Certificate& root, const KeyPair& aa_key,
                      const Certificate& aa,
                      const std::vector<TicketArtifact>& tickets,
                      const CrlArtifact& crl,
                      const Options& options, Clock::time_point now,
                      const std::string& run_id)
{
    const bool rsu = options.profile == "spatem-rsu" ||
                     options.profile == "cpm-rsu";
    const std::string ticket_group =
        options.profile == "vehicle-dual-aid" ? "dual-aid" :
        options.profile == "vehicle-cam-only" ? "cam-only" :
        options.profile == "vehicle-denm-only" ? "denm-only" :
        options.profile == "vehicle-vam" ? "vam-only" :
        options.profile == "vehicle-srem" ? "srem-only" : "rsu";
    const fs::path root_dir = stage / "authorities" / "root";
    const fs::path aa_dir = stage / "authorities" / "aa";
    const fs::path ticket_dir = stage / "issued-tickets" / ticket_group;
    const fs::path trust_dir = stage / "trust-store";
    const fs::path chain_dir = stage / "certificate-chain";
    const fs::path revocation_dir = stage / "revocation";
    make_private_directory(root_dir);
    make_private_directory(aa_dir);
    make_private_directory(ticket_dir);
    make_private_directory(trust_dir);
    make_private_directory(chain_dir);
    make_private_directory(revocation_dir);

    write_private_key_pem(root_dir / "root.pem", root_key);
    write_certificate(root_dir / "root.cert", root);
    write_private_key_pem(aa_dir / "aa.pem", aa_key);
    write_certificate(aa_dir / "aa.cert", aa);
    // Publish explicit trust and issuer-chain copies so C-02 configuration
    // does not have to infer trust material from the authority directories.
    write_certificate(trust_dir / "trusted-root.cert", root);
    write_certificate(chain_dir / "aa.cert", aa);
    write_certificate(chain_dir / "root.cert", root);
    write_bytes(revocation_dir / "crl.oer", crl.envelope,
                S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);

    if (rsu) {
        if (tickets.size() != 1) {
            throw std::runtime_error("RSU runtime bundle requires exactly one ticket");
        }
        const fs::path runtime_dir = stage /
            (options.profile == "spatem-rsu" ? "ns3-runtime" : "cpm-runtime");
        const std::string prefix = options.profile == "spatem-rsu"
            ? "spatem" : "cpm";
        make_private_directory(runtime_dir);
        write_certificate(runtime_dir / (prefix + "-root.cert"), root);
        write_certificate(runtime_dir / (prefix + "-aa.cert"), aa);
        write_certificate(
            runtime_dir / (prefix + "-rsu-ticket-000.cert"),
            tickets.front().certificate);
        write_private_key_pem(
            runtime_dir / (prefix + "-rsu-ticket-000.pem"),
            tickets.front().key_pair);
    }

    std::ostringstream manifest;
    const auto application_ids = profile_application_ids(options.profile);
    manifest << "format=V2X-V3-ISSUANCE-1\n"
             << "run_id=" << run_id << '\n'
             << "credential_profile=" << options.profile << '\n'
             << "domain=" << profile_domain(options.profile) << '\n'
             << "profile=etsi-ts-103097-v3-standard-ecc\n"
             << "asn1_profile=standard\n"
             << "pqc=disabled\n"
             << "crypto_backend=OpenSSL\n"
             << "signature_algorithm=ECDSA_NIST_P256_SHA256\n"
             << "root_issue_aids=" << aids_csv(application_ids) << '\n'
             << "aa_issue_aids=" << aids_csv(application_ids) << '\n'
             << "at_application_aids=" << aids_csv(application_ids) << '\n';

    if (rsu) {
        manifest << "credential_scope=rsu\n"
                 << "generated_rsu_count=1\n";
    } else {
        manifest << "generated_vehicle_count=" << tickets.size() << '\n';
    }

    manifest << "root_validity_days=" << options.root_days << '\n'
             << "aa_validity_days=" << options.aa_days << '\n'
             << "ticket_validity_days=" << options.ticket_days << '\n'
             << "crl_aid=" << kCrlAid << '\n'
             << "crl_validity_seconds=" << options.crl_validity_seconds << '\n'
             << "crl_this_update=" << crl.this_update << '\n'
             << "crl_next_update=" << crl.next_update << '\n'
             << "crl_entry_count=" << crl.entry_count << '\n'
             << "crl_path=revocation/crl.oer\n"
             << "clock_epoch=Vanetza ITS time (2004-01-01)\n"
             << "validity_start_offset_seconds=-3600\n"
             << "root_hashed_id8=" << cert_digest(root) << '\n'
             << "aa_hashed_id8=" << cert_digest(aa) << '\n'
             << "trust_anchor=trust-store/trusted-root.cert\n"
             << "issuer_chain=certificate-chain/aa.cert,certificate-chain/root.cert\n"
             << "private_key_format=PKCS8 PEM, unencrypted, filesystem mode 0600\n"
             << "private_keys_are_test_credentials=true\n"
             << "runtime_acceptance=NOT_YET_DEMONSTRATED\n"
             << "\n[tickets]\n";

    std::ostringstream credential_map;
    for (const auto& ticket : tickets) {
        const std::string stem = ticket.vehicle_id + "-ticket-000";
        write_private_key_pem(ticket_dir / (stem + ".pem"), ticket.key_pair);
        write_certificate(ticket_dir / (stem + ".cert"), ticket.certificate);
        manifest << ticket.vehicle_id << ".certificate_hashed_id8="
                 << cert_digest(ticket.certificate) << '\n';
        if (!rsu) {
            credential_map << ticket.vehicle_id << '\t'
                           << "issued-tickets/" << ticket_group << '\t'
                           << ticket.vehicle_id << "-ticket\n";
        }
    }
    if (!rsu) {
        write_text(stage / "credential-map.tsv", credential_map.str(),
                   S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    }
    write_text(stage / "manifest.txt", manifest.str(),
               S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
}

void run(const Options& options)
{
    const bool rsu = options.profile == "spatem-rsu" ||
                     options.profile == "cpm-rsu";
    const std::string domain_name = profile_domain(options.profile);
    const auto application_ids = profile_application_ids(options.profile);
    const std::string aids = aids_csv(application_ids);
    const std::string run_id = options.profile + "-" + utc_stamp() + "-" +
        std::to_string(::getpid()) + "-" + random_suffix();
    const fs::path final_path = options.output;
    const fs::path parent = final_path.parent_path();

    std::cout << "ISSUER_PROFILE=standard\n"
              << "CREDENTIAL_PROFILE=" << options.profile << '\n'
              << "CRYPTO_BACKEND=OpenSSL\n"
              << "DOMAIN=" << domain_name << '\n'
              << "ROOT_VALIDITY_DAYS=" << options.root_days << '\n'
              << "AA_VALIDITY_DAYS=" << options.aa_days << '\n'
              << "AT_VALIDITY_DAYS=" << options.ticket_days << '\n'
              << "CRL_VALIDITY_SECONDS=" << options.crl_validity_seconds << '\n'
              << "CRL_REVOKE_AA=" << (options.revoke_aa ? 1 : 0) << '\n'
              << "ROOT_ISSUE_AIDS=" << aids << '\n'
              << "AA_ISSUE_AIDS=" << aids << '\n'
              << "AT_APPLICATION_AIDS=" << aids << '\n';

    if (rsu) {
        std::cout << "RSU_COUNT=1\n";
    } else {
        std::cout << "VEHICLE_COUNT=" << options.vehicles << '\n'
                  << "VEHICLE_INDEX_RANGE=" << options.start_index << ".."
                  << (options.start_index + options.vehicles - 1U) << '\n';
    }

    std::cout << "PROPOSED_RUN=" << final_path.string() << '\n';

    if (!options.execute) {
        std::cout << "MODE=DRY_RUN\nFILES_WRITTEN=0\n"
                  << "DRY_RUN=PASS\n";
        return;
    }

    if (fs::exists(final_path)) {
        throw std::runtime_error("refusing to overwrite existing issuance run: " + final_path.string());
    }
    if (parent.empty()) {
        throw std::runtime_error("output path has no parent directory");
    }
    fs::create_directories(parent);
    const fs::path stage = parent / (".staging-" + run_id);
    if (fs::exists(stage)) {
        throw std::runtime_error("staging path already exists: " + stage.string());
    }
    make_private_directory(stage);

    bool published = false;
    try {
        auto backend = sec::create_backend_or_throw("OpenSSL");
        const Clock::time_point now = Clock::at(
            boost::posix_time::microsec_clock::universal_time());

        const KeyPair root_key = backend->generate_key_pair();
        Certificate root = build_root(
            *backend, root_key, options.root_days, now, options.profile);

        const KeyPair aa_key = backend->generate_key_pair();
        Certificate aa = build_aa(
            *backend, root_key, root, aa_key,
            options.aa_days, now, options.profile);

        std::vector<TicketArtifact> tickets;
        const unsigned ticket_count = rsu ? 1U : options.vehicles;
        tickets.reserve(ticket_count);

        for (unsigned offset = 0; offset < ticket_count; ++offset) {
            std::string subject_id;

            if (options.profile == "spatem-rsu") {
                subject_id = "spatem-rsu";
            } else if (options.profile == "cpm-rsu") {
                subject_id = "cpm-rsu";
            } else {
                const unsigned index = options.start_index + offset;
                std::ostringstream vehicle;
                vehicle << options.vehicle_prefix << index;
                subject_id = vehicle.str();
            }

            KeyPair ticket_key = backend->generate_key_pair();
            Certificate ticket = build_ticket(
                *backend, aa_key, aa, ticket_key,
                options.ticket_days, now, options.profile);

            tickets.push_back(TicketArtifact{
                subject_id, std::move(ticket_key), std::move(ticket)});
        }

        validate_chain(
            root, aa, tickets, *backend, now, options.profile);

        std::string vam_root_ssp_range;
        std::string vam_aa_ssp_range;
        std::string vam_at_bitmap_ssp;
        if (options.profile == "vehicle-vam") {
            const auto& root_bitmap =
                require_vam_issue_ssp_range(root, "Root");
            const auto& aa_bitmap =
                require_vam_issue_ssp_range(aa, "AA");
            const auto& at_bitmap =
                require_vam_application_bitmap_ssp(
                    tickets.front().certificate, "AT");

            vam_root_ssp_range =
                octet_string_hex(root_bitmap.sspValue) + "/" +
                octet_string_hex(root_bitmap.sspBitmask);
            vam_aa_ssp_range =
                octet_string_hex(aa_bitmap.sspValue) + "/" +
                octet_string_hex(aa_bitmap.sspBitmask);
            vam_at_bitmap_ssp = octet_string_hex(at_bitmap);
        }

        std::string srem_root_ssp_range;
        std::string srem_aa_ssp_range;
        std::string srem_at_bitmap_ssp;
        if (options.profile == "vehicle-srem") {
            const auto& root_bitmap =
                require_srem_issue_ssp_range(root, "Root");
            const auto& aa_bitmap =
                require_srem_issue_ssp_range(aa, "AA");
            const auto& at_bitmap =
                require_srem_application_bitmap_ssp(
                    tickets.front().certificate, "AT");

            srem_root_ssp_range =
                octet_string_hex(root_bitmap.sspValue) + "/" +
                octet_string_hex(root_bitmap.sspBitmask);
            srem_aa_ssp_range =
                octet_string_hex(aa_bitmap.sspValue) + "/" +
                octet_string_hex(aa_bitmap.sspBitmask);
            srem_at_bitmap_ssp = octet_string_hex(at_bitmap);
        }

        const CrlArtifact crl = build_crl(
            *backend, root_key, root, aa, options, now);
        write_generation(stage, root_key, root, aa_key, aa, tickets, crl,
                         options, now, run_id);

        // Publish the complete generation with one same-filesystem rename.
        fs::rename(stage, final_path);
        published = true;

        if (options.profile == "vehicle-vam") {
            std::cout
                << "VAM_ROOT_AID_638_SSP_RANGE="
                << vam_root_ssp_range << '\n'
                << "VAM_AA_AID_638_SSP_RANGE="
                << vam_aa_ssp_range << '\n'
                << "VAM_AT_AID_638_BITMAP_SSP="
                << vam_at_bitmap_ssp << '\n';
        }

        if (options.profile == "vehicle-srem") {
            std::cout
                << "SREM_ROOT_AID_140_SSP_RANGE="
                << srem_root_ssp_range << '\n'
                << "SREM_AA_AID_140_SSP_RANGE="
                << srem_aa_ssp_range << '\n'
                << "SREM_AT_AID_140_BITMAP_SSP="
                << srem_at_bitmap_ssp << '\n';
        }

        if (options.profile == "vehicle-ssem") {
            std::cout
                << "SSEM_ROOT_AID_637_SSP_RANGE=01/FF\n"
                << "SSEM_AA_AID_637_SSP_RANGE=01/FF\n"
                << "SSEM_AT_AID_637_BITMAP_SSP=01\n";
        }

        std::cout << "ROOT_SELF_SIGNATURE=PASS\n"
                  << "AA_BY_ROOT_SIGNATURE=PASS\n"
                  << "AT_SIGNATURES_PASS=" << tickets.size() << '\n'
                  << "PROFILE_POLICY=PASS\n"
                  << "ASN1_VALIDATION=PASS\n"
                  << "CRL_ROOT_SIGNATURE=PASS\n"
                  << "CRL_AID=" << kCrlAid << '\n'
                  << "CRL_ENTRY_COUNT=" << crl.entry_count << '\n'
                  << "GENERATION_PUBLISHED=" << final_path.string() << '\n'
                  << "PRIVATE_KEY_MODE=0600\n"
                  << "RUN_DIRECTORY_MODE=0700\n"
                  << "RUNTIME_ACCEPTANCE=NOT_YET_DEMONSTRATED\n"
                  << "ISSUANCE=PASS\n";
    } catch (...) {
        if (!published) {
            std::error_code ignored;
            fs::remove_all(stage, ignored);
        }
        throw;
    }
}

} // namespace

int main(int argc, char** argv)
{
    try {
        const Options options = parse_options(argc, argv);
        if (options.help) {
            usage(std::cout);
            return 0;
        }
        run(options);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "[ERROR] " << e.what() << '\n';
        return 2;
    }
}
