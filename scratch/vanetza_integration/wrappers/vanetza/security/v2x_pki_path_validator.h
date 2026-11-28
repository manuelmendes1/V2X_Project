#pragma once

#include <filesystem>
#include <string>

namespace ns3
{

class V2xPkiSecureFile final
{
public:
    ~V2xPkiSecureFile();

    V2xPkiSecureFile(V2xPkiSecureFile&& other) noexcept;
    V2xPkiSecureFile& operator=(V2xPkiSecureFile&& other) noexcept;

    V2xPkiSecureFile(const V2xPkiSecureFile&) = delete;
    V2xPkiSecureFile& operator=(const V2xPkiSecureFile&) = delete;

    const std::string& path() const noexcept;

private:
    friend class V2xPkiPathValidator;

    V2xPkiSecureFile(int descriptor, std::string path);

    int m_descriptor;
    std::string m_path;
};

class V2xPkiSecureDirectory final
{
public:
    ~V2xPkiSecureDirectory();

    V2xPkiSecureDirectory(V2xPkiSecureDirectory&& other) noexcept;
    V2xPkiSecureDirectory& operator=(V2xPkiSecureDirectory&& other) noexcept;

    V2xPkiSecureDirectory(const V2xPkiSecureDirectory&) = delete;
    V2xPkiSecureDirectory& operator=(const V2xPkiSecureDirectory&) = delete;

    const std::string& path() const noexcept;
    int get() const noexcept;
    int release() noexcept;

private:
    friend class V2xPkiPathValidator;

    V2xPkiSecureDirectory(int descriptor, std::string path);

    int m_descriptor;
    std::string m_path;
};

class V2xPkiPathValidator final
{
public:
    static std::filesystem::path RequireDirectory(
        const std::filesystem::path& directory,
        const std::string& owner);

    static std::filesystem::path RequireFile(
        const std::filesystem::path& canonicalDirectory,
        const std::filesystem::path& relativeFile,
        const std::string& owner,
        const std::string& artifact = "certificate");

    static V2xPkiSecureDirectory OpenCanonicalDirectory(
        const std::filesystem::path& canonicalDirectory);

    static V2xPkiSecureFile RequireSecureFile(
        const std::filesystem::path& directory,
        const std::filesystem::path& relativeFile,
        const std::string& owner,
        const std::string& artifact = "certificate");
};

} // namespace ns3
