#pragma once

#include <filesystem>
#include <string>

namespace ns3
{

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
};

} // namespace ns3
