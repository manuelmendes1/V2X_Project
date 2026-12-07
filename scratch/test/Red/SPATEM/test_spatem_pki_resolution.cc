#include "vanetza_integration/context/simulation_context/simulation_context.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <unistd.h>

namespace fs = std::filesystem;

namespace
{

unsigned passed = 0;
unsigned failed = 0;

bool Check(const char* name, bool condition)
{
    std::cout << (condition ? "[PASS] " : "[FAIL] ")
              << name << '\n';

    if (condition)
    {
        ++passed;
    }
    else
    {
        ++failed;
    }

    return condition;
}

void WriteArtifact(const fs::path& path)
{
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << "fixture";
}

} // namespace

int main()
{
    bool ok = true;

    const fs::path base =
        fs::temp_directory_path() /
        ("ns3-spatem-pki-resolve-" +
         std::to_string(::getpid()));

    std::error_code ec;
    fs::remove_all(base, ec);

    const fs::path runRoot = base / "spatem-run";
    WriteArtifact(
        runRoot / "ns3-runtime" / "spatem-root.cert");

    const fs::path direct = base / "spatem-direct";
    WriteArtifact(
        direct / "spatem-root.cert");

    const fs::path incomplete = base / "spatem-incomplete";
    fs::create_directories(
        incomplete / "ns3-runtime");

    const fs::path missing = base / "spatem-missing";

    // A generated run root is resolved to its runtime subdirectory.
    ok &= Check(
        "SPATEM_PKI_ROOT_RESOLVED",
        SimulationContext::ResolvePkiRunDirectory(
            runRoot.string(),
            "ns3-runtime",
            "spatem-root.cert") ==
            (runRoot / "ns3-runtime").string());

    // A directory that already contains the runtime artifacts is unchanged.
    ok &= Check(
        "SPATEM_PKI_DIRECT_KEPT",
        SimulationContext::ResolvePkiRunDirectory(
            direct.string(),
            "ns3-runtime",
            "spatem-root.cert") ==
            direct.string());

    // A runtime subdirectory without the required artifact is not guessed:
    // the validator will report the missing file explicitly.
    ok &= Check(
        "SPATEM_PKI_INCOMPLETE_KEPT",
        SimulationContext::ResolvePkiRunDirectory(
            incomplete.string(),
            "ns3-runtime",
            "spatem-root.cert") ==
            incomplete.string());

    // A missing path is preserved so the existing explicit error is raised.
    ok &= Check(
        "SPATEM_PKI_MISSING_KEPT",
        SimulationContext::ResolvePkiRunDirectory(
            missing.string(),
            "ns3-runtime",
            "spatem-root.cert") ==
            missing.string());

    // Empty input stays empty and does not touch the filesystem.
    ok &= Check(
        "SPATEM_PKI_EMPTY_KEPT",
        SimulationContext::ResolvePkiRunDirectory(
            std::string{},
            "ns3-runtime",
            "spatem-root.cert").empty());

    fs::remove_all(base, ec);

    std::cout << "SPATEM_PKI_RESOLUTION_PASSED=" << passed << '\n';
    std::cout << "SPATEM_PKI_RESOLUTION_FAILED=" << failed << '\n';
    std::cout << "SPATEM_PKI_RESOLUTION="
              << (failed == 0 ? "PASS" : "FAIL") << '\n';

    return failed == 0 ? 0 : 1;
}
