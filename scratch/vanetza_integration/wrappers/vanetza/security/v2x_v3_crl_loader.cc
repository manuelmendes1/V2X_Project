#include "v2x_v3_crl_loader.h"

#include <vanetza/asn1/asn1c_wrapper.hpp>
#include <vanetza/asn1/security/CrlEntry.h>
#include <vanetza/asn1/security/EtsiTs102941Data.h>
#include <vanetza/asn1/security/EtsiTs102941DataContent.h>
#include <vanetza/asn1/security/ToBeSignedCrl.h>

#include <vanetza/security/secured_message.hpp>
#include <vanetza/security/verify_service.hpp>
#include <vanetza/security/v3/basic_elements.hpp>
#include <vanetza/security/v3/secured_message.hpp>

#include "v2x_pki_path_validator.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace ns3
{
namespace
{

constexpr vanetza::ItsAid kCrlAid = 622;
constexpr std::size_t kMaximumCrlFileBytes = 1024U * 1024U;
constexpr const char* kCrlFilename = "crl.oer";

using CrlData = Vanetza_Security_EtsiTs102941Data_t;
using CrlEntry = Vanetza_Security_CrlEntry_t;
using HashedId8 = vanetza::security::HashedId8;
using RevocationLookup =
    vanetza::security::v3::RevocationMemoryLookup;

struct ValidatedCrl
{
    std::vector<HashedId8> entries;
    vanetza::security::v3::Time32 nextUpdate;
};

std::string
OwnerName(const std::string& owner)
{
    return owner.empty() ? "V2X" : owner;
}

[[noreturn]] void
Reject(const std::string& owner, const std::string& reason)
{
    throw std::runtime_error(
        OwnerName(owner) + " CRL " + reason);
}

std::string
SystemError(const char* operation)
{
    return std::string(operation) + ": " + std::strerror(errno);
}

class FileDescriptor final
{
public:
    explicit FileDescriptor(int descriptor = -1) noexcept :
        m_descriptor(descriptor)
    {
    }

    ~FileDescriptor()
    {
        if (m_descriptor >= 0)
        {
            ::close(m_descriptor);
        }
    }

    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    int get() const noexcept
    {
        return m_descriptor;
    }

private:
    int m_descriptor;
};

bool
SameFileSnapshot(const struct stat& before, const struct stat& after)
{
    return before.st_dev == after.st_dev &&
           before.st_ino == after.st_ino &&
           before.st_mode == after.st_mode &&
           before.st_size == after.st_size &&
           before.st_mtim.tv_sec == after.st_mtim.tv_sec &&
           before.st_mtim.tv_nsec == after.st_mtim.tv_nsec &&
           before.st_ctim.tv_sec == after.st_ctim.tv_sec &&
           before.st_ctim.tv_nsec == after.st_ctim.tv_nsec;
}

vanetza::ByteBuffer
ReadCrlEnvelope(
    const std::filesystem::path& configuredDirectory,
    const std::string& owner)
{
    const auto directory =
        V2xPkiPathValidator::RequireDirectory(
            configuredDirectory,
            owner);

    // Open the canonical directory without following a final symlink.
    FileDescriptor directoryFd{
        ::open(
            directory.c_str(),
            O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW)
    };

    if (directoryFd.get() < 0)
    {
        Reject(owner, SystemError("cannot securely open CRL directory"));
    }

    struct stat directoryStatus{};

    if (::fstat(directoryFd.get(), &directoryStatus) != 0 ||
        !S_ISDIR(directoryStatus.st_mode))
    {
        Reject(owner, "directory descriptor is not a directory");
    }

    // Open the fixed filename relative to the already-open directory.
    // O_NONBLOCK prevents a malicious FIFO from blocking initialization.
    FileDescriptor fileFd{
        ::openat(
            directoryFd.get(),
            kCrlFilename,
            O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)
    };

    if (fileFd.get() < 0)
    {
        Reject(owner, SystemError("cannot securely open crl.oer"));
    }

    struct stat before{};

    if (::fstat(fileFd.get(), &before) != 0)
    {
        Reject(owner, SystemError("cannot inspect crl.oer"));
    }

    if (!S_ISREG(before.st_mode))
    {
        Reject(owner, "crl.oer must be a regular file");
    }

    if (before.st_size <= 0)
    {
        Reject(owner, "crl.oer is empty");
    }

    if (static_cast<std::uintmax_t>(before.st_size) >
        kMaximumCrlFileBytes)
    {
        Reject(owner, "crl.oer exceeds the 1 MiB size limit");
    }

    const auto fileSize = static_cast<std::size_t>(before.st_size);
    vanetza::ByteBuffer bytes(fileSize);
    std::size_t offset = 0;

    while (offset < bytes.size())
    {
        const ssize_t count = ::read(
            fileFd.get(),
            bytes.data() + offset,
            bytes.size() - offset);

        if (count < 0 && errno == EINTR)
        {
            continue;
        }

        if (count <= 0)
        {
            Reject(owner, "crl.oer changed or ended during reading");
        }

        offset += static_cast<std::size_t>(count);
    }

    // Reject file growth instead of accepting only the initial prefix.
    std::uint8_t trailingByte{};
    ssize_t trailingCount = -1;

    do
    {
        trailingCount = ::read(
            fileFd.get(),
            &trailingByte,
            sizeof(trailingByte));
    }
    while (trailingCount < 0 && errno == EINTR);

    if (trailingCount != 0)
    {
        Reject(owner, "crl.oer changed size during reading");
    }

    struct stat after{};

    if (::fstat(fileFd.get(), &after) != 0 ||
        !SameFileSnapshot(before, after))
    {
        Reject(owner, "crl.oer changed while it was being read");
    }

    return bytes;
}

struct CrlDataDeleter final
{
    void operator()(CrlData* data) const noexcept
    {
        if (data)
        {
            vanetza::asn1::free(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                data);
        }
    }
};

using OwnedCrlData = std::unique_ptr<CrlData, CrlDataDeleter>;

OwnedCrlData
DecodeCrlPayload(
    const vanetza::ByteBuffer& payload,
    const std::string& owner)
{
    if (payload.empty())
    {
        Reject(owner, "signed CRL payload is empty");
    }

    void* decoded = nullptr;

    const bool decodedSuccessfully =
        vanetza::asn1::decode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            &decoded,
            payload);

    if (!decodedSuccessfully || !decoded)
    {
        if (decoded)
        {
            vanetza::asn1::free(
                asn_DEF_Vanetza_Security_EtsiTs102941Data,
                decoded);
        }

        Reject(owner, "signed CRL payload is not valid OER");
    }

    OwnedCrlData data{static_cast<CrlData*>(decoded)};
    std::string validationError;

    if (!vanetza::asn1::validate(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            data.get(),
            validationError))
    {
        Reject(
            owner,
            "ASN.1 validation failed: " + validationError);
    }

    // Reject trailing bytes and non-byte-exact OER representations.
    const auto reencoded =
        vanetza::asn1::encode_oer(
            asn_DEF_Vanetza_Security_EtsiTs102941Data,
            data.get());

    if (reencoded.empty() || reencoded != payload)
    {
        Reject(owner, "CRL payload OER round-trip is not byte-exact");
    }

    return data;
}

ValidatedCrl
ValidateCrlAndCollectEntries(
    const CrlData& data,
    const std::string& owner,
    vanetza::Clock::time_point now)
{
    if (data.version != Vanetza_Security_Version_v1)
    {
        Reject(owner, "uses an unsupported EtsiTs102941Data version");
    }

    if (data.content.present !=
        Vanetza_Security_EtsiTs102941DataContent_PR_certificateRevocationList)
    {
        Reject(owner, "payload is not certificateRevocationList content");
    }

    const auto& crl = data.content.choice.certificateRevocationList;

    if (crl.version != Vanetza_Security_Version_v1)
    {
        Reject(owner, "uses an unsupported ToBeSignedCrl version");
    }

    // ETSI Time32 has one-second resolution. Compare the encoded
    // timestamps directly instead of round-tripping them through
    // Clock::time_point, which can introduce epoch/conversion mismatches.
    const auto nowTime32 =
        vanetza::security::v3::convert_time32(now);

    if (crl.thisUpdate >= crl.nextUpdate)
    {
        Reject(owner, "has an invalid thisUpdate/nextUpdate interval");
    }

    if (crl.thisUpdate > nowTime32)
    {
        Reject(owner, "is not yet valid (thisUpdate is in the future)");
    }

    if (nowTime32 >= crl.nextUpdate)
    {
        Reject(owner, "has expired (nextUpdate is not in the future)");
    }

    const int entryCount = crl.entries.list.count;

    if (entryCount < 0)
    {
        Reject(owner, "contains an invalid negative entry count");
    }

    if (entryCount > 0 && crl.entries.list.array == nullptr)
    {
        Reject(owner, "contains a missing CRL entry array");
    }

    std::vector<HashedId8> entries;
    entries.reserve(static_cast<std::size_t>(entryCount));

    std::set<HashedId8> uniqueEntries;

    for (int index = 0; index < entryCount; ++index)
    {
        const CrlEntry* entry = crl.entries.list.array[index];

        if (!entry || !entry->buf || entry->size != 8)
        {
            Reject(owner, "contains a CRL entry that is not HashedId8");
        }

        HashedId8 hash{};
        std::copy_n(entry->buf, hash.size(), hash.begin());

        if (!uniqueEntries.insert(hash).second)
        {
            Reject(owner, "contains a duplicate HashedId8 entry");
        }

        entries.push_back(hash);
    }

    // An empty SEQUENCE is a valid authenticated CRL with no revocations.
    return ValidatedCrl{
        std::move(entries), static_cast<vanetza::security::v3::Time32>(crl.nextUpdate)};
}

} // namespace

V2xV3CrlSnapshot
V2xV3CrlLoader::LoadSnapshot(
    const std::filesystem::path& directory,
    const std::string& owner,
    const vanetza::security::HashedId8& expectedRoot,
    vanetza::security::VerifyService& verifier,
    vanetza::Clock::time_point now)
{
    const auto envelopeBytes = ReadCrlEnvelope(directory, owner);

    vanetza::security::v3::SecuredMessage securedMessage;

    if (!securedMessage.decode(envelopeBytes))
    {
        Reject(owner, "outer V3 secured message is not valid OER");
    }

    if (securedMessage.encode() != envelopeBytes)
    {
        Reject(owner, "outer V3 OER round-trip is not byte-exact");
    }

    if (securedMessage.protocol_version() != 3 ||
        !securedMessage.is_signed() ||
        securedMessage.is_encrypted())
    {
        Reject(owner, "must be a signed, unencrypted V3 message");
    }

    if (securedMessage.its_aid() != kCrlAid)
    {
        Reject(owner, "must be signed with ITS-AID 622");
    }

    vanetza::security::SecuredMessage messageVariant{securedMessage};
    const vanetza::security::SecuredMessageView messageView{messageVariant};
    const vanetza::security::VerifyRequest request{messageView};

    // Authenticate before interpreting CRL fields. The supplied verifier
    // owns this domain's trust configuration and issuer chain.
    const auto confirm = verifier.verify(request);

    if (confirm.report !=
            vanetza::security::VerificationReport::Success ||
        confirm.its_aid != kCrlAid)
    {
        Reject(owner, "Root signature or certificate-chain verification failed");
    }

    if (!confirm.certificate_id ||
        *confirm.certificate_id != expectedRoot)
    {
        Reject(owner, "signer certificate identity does not match the configured Root");
    }

    const auto* outerData = securedMessage.content();

    if (!outerData ||
        !outerData->content ||
        outerData->content->present !=
            Vanetza_Security_Ieee1609Dot2Content_PR_signedData ||
        !outerData->content->choice.signedData)
    {
        Reject(owner, "does not contain SignedData");
    }

    const auto payload =
        vanetza::security::v3::get_payload(
            outerData->content->choice.signedData);

    auto decodedCrl = DecodeCrlPayload(payload, owner);
    const auto validated = ValidateCrlAndCollectEntries(*decodedCrl, owner, now);

    // Publish nothing until every envelope, signature, ASN.1 and time check
    // has passed. The caller attaches this independent lookup to its validator.
    auto lookup = std::make_unique<RevocationLookup>();

    for (const auto& entry : validated.entries)
    {
        lookup->revoke(expectedRoot, entry);
    }

    return V2xV3CrlSnapshot{std::move(lookup), validated.nextUpdate};
}

} // namespace ns3
