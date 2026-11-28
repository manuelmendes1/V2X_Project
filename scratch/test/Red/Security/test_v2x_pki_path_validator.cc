#include "v2x_pki_path_validator.h"

#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>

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

        const fs::path replacementFile =
            trustStore / "snapshot-replacement.cert";
        WriteFile(replacementFile, "REPLACED-CERTIFICATE");
        fs::rename(replacementFile, snapshotFile);

        const bool secureSnapshotAfter =
            readSecureFile() == "SNAPSHOT-CERTIFICATE";

        struct stat snapshotStat{};
        const bool secureSnapshotMode =
            ::stat(secureFile.path().c_str(), &snapshotStat) == 0 &&
            (snapshotStat.st_mode & 0777) == 0600;

        bool secureSnapshotOpened = false;
        bool secureSnapshotWriteRejected = false;
        bool secureSnapshotSealsMatch = false;
        const int writableSnapshot =
            ::open(secureFile.path().c_str(), O_RDWR | O_CLOEXEC);
        if (writableSnapshot >= 0)
        {
            secureSnapshotOpened = true;
            const char mutation = 'X';
            const ssize_t written =
                ::write(writableSnapshot, &mutation, sizeof(mutation));
            secureSnapshotWriteRejected = written < 0 && errno == EPERM;
            const int actualSeals =
                ::fcntl(writableSnapshot, F_GET_SEALS);
            const int expectedSeals =
                F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
            secureSnapshotSealsMatch =
                actualSeals >= 0 &&
                (actualSeals & expectedSeals) == expectedSeals;
            ::close(writableSnapshot);
        }
        const bool secureSnapshotSealed =
            secureSnapshotOpened &&
            secureSnapshotWriteRejected &&
            secureSnapshotSealsMatch;

        std::cout
            << "SECURE_FILE_SNAPSHOT="
            << (secureSnapshotBefore && secureSnapshotAfter ? "PASS" : "FAIL")
            << '\n';
        std::cout
            << "SECURE_FILE_MODE="
            << (secureSnapshotMode ? "PASS" : "FAIL")
            << '\n';
        std::cout
            << "SECURE_FILE_SEALED="
            << (secureSnapshotSealed ? "PASS" : "FAIL")
            << '\n';

        success = success && secureSnapshotBefore && secureSnapshotAfter &&
            secureSnapshotMode && secureSnapshotSealed;

        fs::create_directory_symlink(ancestorReal, ancestorLink);

        success = ExpectRejected(
            "ANCESTOR_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireDirectory(
                    ancestorLink / "pki",
                    "TEST");
            }) && success;

        success = ExpectRejected(
            "SECURE_DIRECTORY_ANCESTOR_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::OpenCanonicalDirectory(
                    ancestorLink / "pki");
            }) && success;

        auto secureDirectoryHandle =
            ns3::V2xPkiPathValidator::OpenCanonicalDirectory(
                ancestorRealPki);
        const bool secureDirectoryBeforeRelease =
            secureDirectoryHandle.get() >= 0 &&
            !secureDirectoryHandle.path().empty();
        const int releasedDirectory =
            secureDirectoryHandle.release();
        const bool secureDirectoryAfterRelease =
            secureDirectoryHandle.get() == -1 &&
            secureDirectoryHandle.path().empty();
        if (releasedDirectory >= 0)
        {
            ::close(releasedDirectory);
        }
        std::cout
            << "SECURE_DIRECTORY_RELEASE_INVARIANT="
            << (secureDirectoryBeforeRelease &&
                secureDirectoryAfterRelease ? "PASS" : "FAIL")
            << '\n';
        success = success && secureDirectoryBeforeRelease &&
            secureDirectoryAfterRelease;

        const fs::path rootLink = base / "pki-link";
        fs::create_directory_symlink(root, rootLink);

        success = ExpectRejected(
            "ROOT_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireDirectory(
                    rootLink,
                    "TEST");
            }) && success;

        success = ExpectRejected(
            "SECURE_ROOT_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireSecureFile(
                    rootLink,
                    "trust-store/snapshot.cert",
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

        success = ExpectRejected(
            "SECURE_PARENT_SYMLINK_REJECTED",
            [&]() {
                ns3::V2xPkiPathValidator::RequireSecureFile(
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

        auto expectSecureRejected =
            [&](const char* label, const fs::path& relative) {
                return ExpectRejected(
                    label,
                    [&]() {
                        ns3::V2xPkiPathValidator::RequireSecureFile(
                            root,
                            relative,
                            "TEST");
                    });
            };

        const fs::path secureLink =
            trustStore / "secure-link.cert";
        fs::create_symlink(snapshotFile, secureLink);
        success = expectSecureRejected(
            "SECURE_FILE_SYMLINK_REJECTED",
            "trust-store/secure-link.cert") && success;

        success = expectSecureRejected(
            "SECURE_EMPTY_FILE_REJECTED",
            "trust-store/empty.cert") && success;

        success = expectSecureRejected(
            "SECURE_OVERSIZED_FILE_REJECTED",
            "trust-store/oversized.cert") && success;

        const fs::path secureDirectory =
            trustStore / "secure-directory.cert";
        fs::create_directory(secureDirectory);
        success = expectSecureRejected(
            "SECURE_NON_REGULAR_FILE_REJECTED",
            "trust-store/secure-directory.cert") && success;

        const fs::path secureFifo =
            trustStore / "secure-fifo.cert";
        if (::mkfifo(secureFifo.c_str(), 0600) != 0)
        {
            throw std::runtime_error("Cannot create secure FIFO fixture");
        }
        success = expectSecureRejected(
            "SECURE_FIFO_REJECTED",
            "trust-store/secure-fifo.cert") && success;

        const fs::path exactLimitFile =
            trustStore / "exact-limit.cert";
        WriteFile(
            exactLimitFile,
            std::string(1024U * 1024U, 'Y'));
        const auto exactLimitSecure =
            ns3::V2xPkiPathValidator::RequireSecureFile(
                root,
                "trust-store/exact-limit.cert",
                "TEST");
        struct stat exactLimitStat{};
        const bool exactLimitAccepted =
            ::stat(exactLimitSecure.path().c_str(), &exactLimitStat) == 0 &&
            exactLimitStat.st_size == 1024U * 1024U;
        std::cout
            << "SECURE_EXACT_LIMIT_ACCEPTED="
            << (exactLimitAccepted ? "PASS" : "FAIL")
            << '\n';
        success = success && exactLimitAccepted;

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
