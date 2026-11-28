#include "v2x_pki_path_validator.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>

namespace
{

namespace fs = std::filesystem;

void
WriteFile(const fs::path& path, const std::string& contents)
{
    std::ofstream output(path, std::ios::binary);
    if (!output)
    {
        throw std::runtime_error(
            "Cannot create test file: " + path.string());
    }

    output << contents;

    if (!output)
    {
        throw std::runtime_error(
            "Cannot write test file: " + path.string());
    }
}

bool
ExpectRejected(
    const std::string& label,
    const std::function<void()>& operation)
{
    try
    {
        operation();
        std::cout << label << "=FAIL_UNEXPECTED_ACCEPT\n";
        return false;
    }
    catch (const std::exception&)
    {
        std::cout << label << "=PASS\n";
        return true;
    }
}

} // namespace

int
main()
{
    const auto nonce =
        std::chrono::steady_clock::now()
            .time_since_epoch()
            .count();

    const fs::path base =
        fs::temp_directory_path() /
        ("v2x-pki-path-validator-" + std::to_string(nonce));

    const fs::path root = base / "pki";
    const fs::path trustStore = root / "trust-store";
    const fs::path chain = root / "certificate-chain";
    const fs::path nested = chain / "nested";
    const fs::path outside = base / "outside";
    const fs::path outsideChain = outside / "chain";
    const fs::path ancestorReal = base / "ancestor-real";
    const fs::path ancestorRealPki = ancestorReal / "pki";
    const fs::path ancestorLink = base / "ancestor-link";

    bool success = true;

    try
    {
        fs::create_directories(trustStore);
        fs::create_directories(nested);
        fs::create_directories(outsideChain);
        fs::create_directories(ancestorRealPki);

        const fs::path validCertificate =
            trustStore / "trusted-root.cert";

        WriteFile(validCertificate, "VALID-CERTIFICATE");
        WriteFile(nested / "aa.cert", "VALID-AA");
        WriteFile(outsideChain / "external.cert", "EXTERNAL-CERTIFICATE");

        const auto acceptedDirectory =
            ns3::V2xPkiPathValidator::RequireDirectory(root, "TEST");

        const bool validDirectory =
            acceptedDirectory == fs::canonical(root);

        std::cout
            << "VALID_DIRECTORY="
            << (validDirectory ? "PASS" : "FAIL")
            << '\n';

        success = success && validDirectory;

        const auto acceptedFile =
            ns3::V2xPkiPathValidator::RequireFile(
                root,
                "trust-store/trusted-root.cert",
                "TEST");

        const bool validFile =
            acceptedFile == validCertificate;

        std::cout
            << "VALID_FILE="
            << (validFile ? "PASS" : "FAIL")
            << '\n';

        success = success && validFile;

        const auto acceptedNestedFile =
            ns3::V2xPkiPathValidator::RequireFile(
                root,
                "certificate-chain/nested/aa.cert",
                "TEST");

        const bool nestedFileValid =
            acceptedNestedFile == nested / "aa.cert";

        std::cout
            << "VALID_NESTED_FILE="
            << (nestedFileValid ? "PASS" : "FAIL")
            << '\n';

        success = success && nestedFileValid;

        const fs::path snapshotFile =
            trustStore / "snapshot.cert";
        WriteFile(snapshotFile, "SNAPSHOT-CERTIFICATE");

        const auto secureFile =
            ns3::V2xPkiPathValidator::RequireSecureFile(
                root,
                "trust-store/snapshot.cert",
                "TEST");

        auto readSecureFile = [&]() {
            std::ifstream input(secureFile.path());
            return std::string(
                std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>());
        };

        const bool secureSnapshotBefore =
            readSecureFile() == "SNAPSHOT-CERTIFICATE";

        WriteFile(snapshotFile, "REPLACED-CERTIFICATE");

        const bool secureSnapshotAfter =
            readSecureFile() == "SNAPSHOT-CERTIFICATE";

        std::cout
            << "SECURE_FILE_SNAPSHOT="
            << (secureSnapshotBefore && secureSnapshotAfter ? "PASS" : "FAIL")
            << '\n';

        success = success && secureSnapshotBefore && secureSnapshotAfter;

        fs::create_directory_symlink(ancestorReal, ancestorLink);

        success = ExpectRejected(
            "ANCESTOR_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireDirectory(
                    ancestorLink / "pki",
                    "TEST");
            }) && success;

        const fs::path rootLink = base / "pki-link";
        fs::create_directory_symlink(root, rootLink);

        success = ExpectRejected(
            "ROOT_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireDirectory(
                    rootLink,
                    "TEST");
            }) && success;

        const fs::path fileLink =
            trustStore / "linked-root.cert";
        fs::create_symlink(validCertificate, fileLink);

        success = ExpectRejected(
            "FILE_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/linked-root.cert",
                    "TEST");
            }) && success;

        const fs::path parentLink = root / "linked-chain";
        fs::create_directory_symlink(outsideChain, parentLink);

        success = ExpectRejected(
            "PARENT_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "linked-chain/external.cert",
                    "TEST");
            }) && success;

        const fs::path emptyFile =
            trustStore / "empty.cert";
        WriteFile(emptyFile, "");

        success = ExpectRejected(
            "EMPTY_FILE_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/empty.cert",
                    "TEST");
            }) && success;

        const fs::path oversizedFile =
            trustStore / "oversized.cert";
        WriteFile(
            oversizedFile,
            std::string(1024U * 1024U + 1U, 'X'));

        success = ExpectRejected(
            "OVERSIZED_FILE_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/oversized.cert",
                    "TEST");
            }) && success;

        const fs::path unreadableFile =
            trustStore / "unreadable.cert";
        WriteFile(unreadableFile, "NON-EMPTY-BUT-UNREADABLE");

        fs::permissions(
            unreadableFile,
            fs::perms::none,
            fs::perm_options::replace);

        success = ExpectRejected(
            "UNREADABLE_FILE_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/unreadable.cert",
                    "TEST");
            }) && success;

        // Restabelecer permissões para facilitar a limpeza do teste.
        fs::permissions(
            unreadableFile,
            fs::perms::owner_read | fs::perms::owner_write,
            fs::perm_options::replace);

        success = ExpectRejected(
            "MISSING_FILE_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/missing.cert",
                    "TEST");
            }) && success;

        const fs::path directoryAsFile =
            trustStore / "directory.cert";
        fs::create_directory(directoryAsFile);

        success = ExpectRejected(
            "NON_REGULAR_FILE_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "trust-store/directory.cert",
                    "TEST");
            }) && success;

        const fs::path regularFileAsParent =
            root / "not-a-directory";
        WriteFile(regularFileAsParent, "NOT-A-DIRECTORY");

        success = ExpectRejected(
            "NON_DIRECTORY_COMPONENT_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "not-a-directory/child.cert",
                    "TEST");
            }) && success;

        success = ExpectRejected(
            "TRAVERSAL_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    "../outside/chain/external.cert",
                    "TEST");
            }) && success;

        success = ExpectRejected(
            "ABSOLUTE_FILE_PATH_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireFile(
                    root,
                    validCertificate,
                    "TEST");
            }) && success;
    }
    catch (const std::exception& error)
    {
        std::cerr
            << "V2X_PKI_PATH_TEST_EXCEPTION="
            << error.what()
            << '\n';
        success = false;
    }

    std::error_code cleanupError;
    fs::remove_all(base, cleanupError);

    if (cleanupError)
    {
        std::cerr
            << "V2X_PKI_PATH_CLEANUP_ERROR="
            << cleanupError.message()
            << '\n';
        success = false;
    }

    std::cout
        << "V2X_PKI_PATH_VALIDATOR="
        << (success ? "PASS" : "FAIL")
        << '\n';

    return success ? 0 : 1;
}
