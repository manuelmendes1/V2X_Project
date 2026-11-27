#include "v2x_pki_path_validator.h"

#include <fstream>
#include <system_error>

namespace ns3
{

namespace
{

namespace fs = std::filesystem;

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

} // namespace ns3
