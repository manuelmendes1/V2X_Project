#include "v2x_pki_path_validator.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/fs.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ns3
{

namespace
{

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaximumPkiFileBytes = 1024U * 1024U;

std::string
OwnerName(const std::string& owner)
{
    return owner.empty() ? "V2X" : owner;
}

[[noreturn]] void
ThrowInvalidDirectory(
    const std::string& owner,
    const std::string& reason)
{
    throw std::runtime_error(
        OwnerName(owner) + " PKI run directory " + reason);
}

[[noreturn]] void
ThrowInvalidParent(
    const std::string& owner,
    const fs::path& path)
{
    throw std::runtime_error(
        OwnerName(owner) +
        " PKI certificate directory is missing or is a symlink: " +
        path.string());
}

[[noreturn]] void
ThrowInvalidFile(
    const std::string& owner,
    const std::string& artifact,
    const fs::path& path)
{
    throw std::runtime_error(
        OwnerName(owner) + " PKI " + artifact +
        " must be a regular non-symlink file: " + path.string());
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

    FileDescriptor(FileDescriptor&& other) noexcept :
        m_descriptor(other.m_descriptor)
    {
        other.m_descriptor = -1;
    }

    FileDescriptor& operator=(FileDescriptor&& other) noexcept
    {
        if (this != &other)
        {
            if (m_descriptor >= 0)
            {
                ::close(m_descriptor);
            }
            m_descriptor = other.m_descriptor;
            other.m_descriptor = -1;
        }
        return *this;
    }

    int get() const noexcept
    {
        return m_descriptor;
    }

    int release() noexcept
    {
        const int descriptor = m_descriptor;
        m_descriptor = -1;
        return descriptor;
    }

private:
    int m_descriptor;
};

std::string SystemError(const char* operation);

FileDescriptor
OpenDirectoryComponentwise(const fs::path& directory)
{
    struct stat expected{};
    if (::stat(directory.c_str(), &expected) != 0 ||
        !S_ISDIR(expected.st_mode))
    {
        throw std::runtime_error(
            "PKI directory changed before secure open: " +
            SystemError("stat"));
    }

    FileDescriptor current{
        ::open("/", O_RDONLY | O_CLOEXEC | O_DIRECTORY)};

    if (current.get() < 0)
    {
        throw std::runtime_error(
            "Cannot open filesystem root for PKI traversal: " +
            SystemError("open"));
    }

    for (const auto& component : directory.relative_path())
    {
        FileDescriptor next{
            ::openat(
                current.get(),
                component.c_str(),
                O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW)};

        if (next.get() < 0)
        {
            throw std::runtime_error(
                "Cannot securely traverse PKI directory: " +
                SystemError("openat"));
        }

        current = std::move(next);
    }

    struct stat opened{};
    if (::fstat(current.get(), &opened) != 0 ||
        opened.st_dev != expected.st_dev ||
        opened.st_ino != expected.st_ino)
    {
        throw std::runtime_error(
            "PKI directory identity changed during secure open");
    }

    return current;
}

std::string
SystemError(const char* operation)
{
    return std::string(operation) + ": " + std::strerror(errno);
}

std::vector<std::uint8_t>
ReadFileDescriptor(int descriptor, std::size_t size)
{
    std::vector<std::uint8_t> bytes(size);
    std::size_t offset = 0;

    while (offset < bytes.size())
    {
        const ssize_t count =
            ::read(descriptor, bytes.data() + offset, bytes.size() - offset);

        if (count < 0 && errno == EINTR)
        {
            continue;
        }

        if (count <= 0)
        {
            throw std::runtime_error("PKI file changed or ended while reading");
        }

        offset += static_cast<std::size_t>(count);
    }

    return bytes;
}

void
WriteFileDescriptor(int descriptor, const std::vector<std::uint8_t>& bytes)
{
    std::size_t offset = 0;

    while (offset < bytes.size())
    {
        const ssize_t count =
            ::write(descriptor, bytes.data() + offset, bytes.size() - offset);

        if (count < 0 && errno == EINTR)
        {
            continue;
        }

        if (count <= 0)
        {
            throw std::runtime_error("Cannot create secure PKI snapshot");
        }

        offset += static_cast<std::size_t>(count);
    }

    if (::lseek(descriptor, 0, SEEK_SET) < 0)
    {
        throw std::runtime_error(SystemError("Cannot rewind secure PKI snapshot"));
    }
}

} // namespace

fs::path
V2xPkiPathValidator::RequireDirectory(
    const fs::path& directory,
    const std::string& owner)
{
    if (directory.empty())
    {
        ThrowInvalidDirectory(owner, "is required");
    }

    std::error_code ec;

    const fs::path absoluteDirectory =
        fs::absolute(directory, ec).lexically_normal();

    if (ec)
    {
        ThrowInvalidDirectory(owner, "cannot be resolved");
    }

    const fs::path canonicalDirectory =
        fs::canonical(absoluteDirectory, ec);

    if (ec || canonicalDirectory != absoluteDirectory)
    {
        ThrowInvalidDirectory(
            owner,
            "must be canonical and contain no symlink path components");
    }

    ec.clear();

    const auto status =
        fs::symlink_status(canonicalDirectory, ec);

    if (ec ||
        fs::is_symlink(status) ||
        !fs::is_directory(status))
    {
        throw std::runtime_error(
            OwnerName(owner) +
            " PKI run path is not a regular directory");
    }

    return canonicalDirectory;
}

fs::path
V2xPkiPathValidator::RequireFile(
    const fs::path& directory,
    const fs::path& relativeFile,
    const std::string& owner,
    const std::string& artifact)
{
    const fs::path canonicalDirectory =
        RequireDirectory(directory, owner);

    if (relativeFile.empty() ||
        relativeFile.is_absolute() ||
        relativeFile.has_root_name() ||
        relativeFile.has_root_directory())
    {
        throw std::runtime_error(
            OwnerName(owner) +
            " PKI file path must be relative to its configured directory");
    }

    fs::path current = canonicalDirectory;

    for (auto component = relativeFile.begin();
         component != relativeFile.end();
         ++component)
    {
        if (*component == "." || *component == "..")
        {
            throw std::runtime_error(
                OwnerName(owner) +
                " PKI file path contains an invalid relative component");
        }

        current /= *component;

        const bool finalComponent =
            std::next(component) == relativeFile.end();

        std::error_code ec;

        const auto status =
            fs::symlink_status(current, ec);

        if (ec || fs::is_symlink(status))
        {
            if (finalComponent)
            {
                ThrowInvalidFile(owner, artifact, current);
            }

            ThrowInvalidParent(owner, current);
        }

        if (finalComponent)
        {
            if (!fs::is_regular_file(status))
            {
                ThrowInvalidFile(owner, artifact, current);
            }
        }
        else if (!fs::is_directory(status))
        {
            ThrowInvalidParent(owner, current);
        }
    }

    std::error_code ec;

    const auto size =
        fs::file_size(current, ec);

    if (ec || size == 0)
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " is empty or unreadable: " + current.string());
    }

    if (size > kMaximumPkiFileBytes)
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " exceeds the 1 MiB size limit: " + current.string());
    }

    std::ifstream input(current, std::ios::binary);
    char firstByte{};

    if (!input.is_open() || !input.read(&firstByte, 1))
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " is empty or unreadable: " + current.string());
    }

    return current;
}

V2xPkiSecureFile::V2xPkiSecureFile(
    int descriptor,
    std::string path) :
    m_descriptor(descriptor),
    m_path(std::move(path))
{
}

V2xPkiSecureFile::~V2xPkiSecureFile()
{
    if (m_descriptor >= 0)
    {
        ::close(m_descriptor);
    }
}

V2xPkiSecureFile::V2xPkiSecureFile(
    V2xPkiSecureFile&& other) noexcept :
    m_descriptor(other.m_descriptor),
    m_path(std::move(other.m_path))
{
    other.m_descriptor = -1;
}

V2xPkiSecureFile&
V2xPkiSecureFile::operator=(V2xPkiSecureFile&& other) noexcept
{
    if (this != &other)
    {
        if (m_descriptor >= 0)
        {
            ::close(m_descriptor);
        }
        m_descriptor = other.m_descriptor;
        m_path = std::move(other.m_path);
        other.m_descriptor = -1;
    }
    return *this;
}

const std::string&
V2xPkiSecureFile::path() const noexcept
{
    return m_path;
}

V2xPkiSecureDirectory::V2xPkiSecureDirectory(
    int descriptor,
    std::string path) :
    m_descriptor(descriptor),
    m_path(std::move(path))
{
}

V2xPkiSecureDirectory::~V2xPkiSecureDirectory()
{
    if (m_descriptor >= 0)
    {
        ::close(m_descriptor);
    }
}

V2xPkiSecureDirectory::V2xPkiSecureDirectory(
    V2xPkiSecureDirectory&& other) noexcept :
    m_descriptor(other.m_descriptor),
    m_path(std::move(other.m_path))
{
    other.m_descriptor = -1;
}

V2xPkiSecureDirectory&
V2xPkiSecureDirectory::operator=(
    V2xPkiSecureDirectory&& other) noexcept
{
    if (this != &other)
    {
        if (m_descriptor >= 0)
        {
            ::close(m_descriptor);
        }
        m_descriptor = other.m_descriptor;
        m_path = std::move(other.m_path);
        other.m_descriptor = -1;
    }
    return *this;
}

const std::string&
V2xPkiSecureDirectory::path() const noexcept
{
    return m_path;
}

int
V2xPkiSecureDirectory::get() const noexcept
{
    return m_descriptor;
}

int
V2xPkiSecureDirectory::release() noexcept
{
    const int descriptor = m_descriptor;
    m_descriptor = -1;
    m_path.clear();
    return descriptor;
}

V2xPkiSecureDirectory
V2xPkiPathValidator::OpenCanonicalDirectory(
    const fs::path& canonicalDirectory)
{
    FileDescriptor descriptor{
        OpenDirectoryComponentwise(canonicalDirectory)};
    std::string path =
        "/proc/self/fd/" + std::to_string(descriptor.get());
    return V2xPkiSecureDirectory(
        descriptor.release(),
        std::move(path));
}

V2xPkiSecureFile
V2xPkiPathValidator::RequireSecureFile(
    const fs::path& directory,
    const fs::path& relativeFile,
    const std::string& owner,
    const std::string& artifact)
{
    const fs::path canonicalDirectory =
        RequireDirectory(directory, owner);

    if (relativeFile.empty() ||
        relativeFile.is_absolute() ||
        relativeFile.has_root_name() ||
        relativeFile.has_root_directory())
    {
        throw std::runtime_error(
            OwnerName(owner) +
            " PKI file path must be relative to its configured directory");
    }

    auto secureDirectory =
        OpenCanonicalDirectory(canonicalDirectory);
    FileDescriptor directoryFd{secureDirectory.release()};

    for (auto component = relativeFile.begin();
         component != relativeFile.end();
         ++component)
    {
        if (*component == "." || *component == "..")
        {
            throw std::runtime_error(
                OwnerName(owner) +
                " PKI file path contains an invalid relative component");
        }

        const bool finalComponent =
            std::next(component) == relativeFile.end();

        const int flags =
            O_RDONLY | O_CLOEXEC | O_NOFOLLOW |
            (finalComponent ? O_NONBLOCK : O_DIRECTORY);

        FileDescriptor next{
            ::openat(directoryFd.get(), component->c_str(), flags)};

        if (next.get() < 0)
        {
            throw std::runtime_error(
                OwnerName(owner) + " cannot securely open PKI " +
                artifact + ": " + SystemError("openat"));
        }

        directoryFd = std::move(next);
    }

    struct stat before{};
    if (::fstat(directoryFd.get(), &before) != 0 ||
        !S_ISREG(before.st_mode))
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " must be a regular non-symlink file");
    }

    if (before.st_size <= 0)
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact + " is empty");
    }

    if (static_cast<std::uintmax_t>(before.st_size) >
        kMaximumPkiFileBytes)
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " exceeds the 1 MiB size limit");
    }

    const auto bytes =
        ReadFileDescriptor(
            directoryFd.get(),
            static_cast<std::size_t>(before.st_size));

    std::uint8_t trailingByte{};
    ssize_t trailingCount = -1;
    do
    {
        trailingCount =
            ::read(directoryFd.get(), &trailingByte, sizeof(trailingByte));
    }
    while (trailingCount < 0 && errno == EINTR);

    struct stat after{};
    if (trailingCount != 0 ||
        ::fstat(directoryFd.get(), &after) != 0 ||
        before.st_dev != after.st_dev ||
        before.st_ino != after.st_ino ||
        before.st_size != after.st_size ||
        before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
        before.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
        before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
        before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
    {
        throw std::runtime_error(
            OwnerName(owner) + " PKI " + artifact +
            " changed while it was being read");
    }

    FileDescriptor snapshotOwner{
        ::memfd_create(
            "v2x-pki-secure-file",
            MFD_CLOEXEC | MFD_ALLOW_SEALING)};

    if (snapshotOwner.get() < 0)
    {
        throw std::runtime_error(
            OwnerName(owner) + " cannot create secure PKI snapshot: " +
            SystemError("memfd_create"));
    }

    if (::fchmod(snapshotOwner.get(), 0600) != 0)
    {
        throw std::runtime_error(
            OwnerName(owner) + " cannot restrict secure PKI snapshot: " +
            SystemError("fchmod"));
    }

    WriteFileDescriptor(snapshotOwner.get(), bytes);

    const int seals =
        F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    if (::fcntl(snapshotOwner.get(), F_ADD_SEALS, seals) != 0)
    {
        throw std::runtime_error(
            OwnerName(owner) + " cannot seal secure PKI snapshot: " +
            SystemError("fcntl"));
    }

    std::string snapshotPath =
        "/proc/self/fd/" + std::to_string(snapshotOwner.get());
    return V2xPkiSecureFile(
        snapshotOwner.release(),
        std::move(snapshotPath));
}

} // namespace ns3
