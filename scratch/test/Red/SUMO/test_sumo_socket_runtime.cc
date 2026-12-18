#include "vanetza_integration/sumo_adapter/sumo_socket.h"
#include "vanetza_integration/core/v2x_log.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

namespace SimulationContext
{
std::uint64_t simulationStep = 0;
}

// Test stub: the socket implementation only needs the legacy logging API.
void V2XWriteLog(
    std::int64_t,
    V2XLogLevel,
    const std::string&,
    const std::string&,
    const std::string&,
    std::uint64_t,
    std::uint64_t,
    std::int64_t,
    const std::string&)
{
}

namespace
{

bool Check(bool condition, const char* label)
{
    std::cout << (condition ? "PASS " : "FAIL ")
              << label << '\n';
    return condition;
}

bool SendDatagram(
    int socketFd,
    const sockaddr_in& destination,
    const char* data,
    std::size_t length)
{
    const ssize_t sent = ::sendto(
        socketFd,
        data,
        length,
        0,
        reinterpret_cast<const sockaddr*>(&destination),
        sizeof(destination));

    return sent == static_cast<ssize_t>(length);
}

SumoReceiveResult ReceiveOnce(
    int socketFd,
    char* buffer,
    std::size_t bufferSize,
    sockaddr_in& sender)
{
    socklen_t senderLength = sizeof(sender);

    return SumoSocket::Receive(
        socketFd,
        buffer,
        bufferSize,
        sender,
        senderLength);
}

} // namespace

int main()
{
    bool passed = true;

    // ------------------------------------------------------------
    // 1. Invalid descriptor must be classified as an error.
    // ------------------------------------------------------------

    char errorBuffer[16]{};
    sockaddr_in errorSender{};

    const auto invalid = ReceiveOnce(
        -1,
        errorBuffer,
        sizeof(errorBuffer),
        errorSender);

    passed = Check(
        invalid.status == SumoReceiveStatus::Error &&
        invalid.errorNumber == EBADF,
        "INVALID_DESCRIPTOR_RETURNS_EBADF") && passed;

    // ------------------------------------------------------------
    // 2. Initialize the production UDP socket on an ephemeral port.
    // ------------------------------------------------------------

    int receiveFd = -1;
    sockaddr_in localAddress{};
    sockaddr_in sumoPeer{};

    bool rxQueueOverflowEnabled = false;

    const bool initialized = SumoSocket::Init(
        receiveFd,
        localAddress,
        sumoPeer,
        0,
        "127.0.0.1",
        7000,
        &rxQueueOverflowEnabled);

    passed = Check(
        initialized && receiveFd >= 0,
        "PRODUCTION_UDP_SOCKET_INITIALIZED") && passed;

    if (!initialized)
    {
        std::cout << "SUMO_SOCKET_RUNTIME=FAIL\n";
        return 1;
    }

    // ------------------------------------------------------------
    // 3. Discover the actual ephemeral port selected by bind().
    // ------------------------------------------------------------

    sockaddr_in boundAddress{};
    socklen_t boundAddressLength = sizeof(boundAddress);

    const bool addressKnown =
        ::getsockname(
            receiveFd,
            reinterpret_cast<sockaddr*>(&boundAddress),
            &boundAddressLength) == 0;

    passed = Check(
        addressKnown &&
        boundAddress.sin_family == AF_INET &&
        ntohs(boundAddress.sin_port) != 0,
        "BOUND_EPHEMERAL_PORT_DISCOVERED") && passed;

    if (!addressKnown)
    {
        SumoSocket::Close(receiveFd);
        std::cout << "SUMO_SOCKET_RUNTIME=FAIL\n";
        return 1;
    }

    sockaddr_in destination{};
    destination.sin_family = AF_INET;
    destination.sin_port = boundAddress.sin_port;
    destination.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    // ------------------------------------------------------------
    // 4. Create an independent UDP sender.
    // ------------------------------------------------------------

    const int senderFd = ::socket(AF_INET, SOCK_DGRAM, 0);

    passed = Check(
        senderFd >= 0,
        "UDP_SENDER_SOCKET_CREATED") && passed;

    if (senderFd < 0)
    {
        SumoSocket::Close(receiveFd);
        std::cout << "SUMO_SOCKET_RUNTIME=FAIL\n";
        return 1;
    }

    // ------------------------------------------------------------
    // 5. Empty receive queue must return WouldBlock.
    // ------------------------------------------------------------

    char receiveBuffer[128]{};
    sockaddr_in receivedSender{};

    const auto emptyQueue = ReceiveOnce(
        receiveFd,
        receiveBuffer,
        sizeof(receiveBuffer),
        receivedSender);

    passed = Check(
        emptyQueue.status == SumoReceiveStatus::WouldBlock &&
        (emptyQueue.errorNumber == EAGAIN ||
         emptyQueue.errorNumber == EWOULDBLOCK),
        "EMPTY_QUEUE_RETURNS_WOULD_BLOCK") && passed;

    // ------------------------------------------------------------
    // 6. Normal datagram: verify content, size and sender.
    // ------------------------------------------------------------

    const std::string payload = "SUMO_RUNTIME_DATAGRAM";

    const bool normalSent = SendDatagram(
        senderFd,
        destination,
        payload.data(),
        payload.size());

    passed = Check(
        normalSent,
        "NORMAL_DATAGRAM_SENT") && passed;

    receivedSender = {};

    const auto normal = ReceiveOnce(
        receiveFd,
        receiveBuffer,
        sizeof(receiveBuffer),
        receivedSender);

    const bool normalContentValid =
        normal.status == SumoReceiveStatus::Datagram &&
        normal.bytes == static_cast<ssize_t>(payload.size()) &&
        std::memcmp(
            receiveBuffer,
            payload.data(),
            payload.size()) == 0;

    passed = Check(
        normalContentValid,
        "NORMAL_DATAGRAM_RECEIVED_WITH_EXACT_CONTENT") && passed;

    passed = Check(
        receivedSender.sin_family == AF_INET &&
        receivedSender.sin_addr.s_addr == htonl(INADDR_LOOPBACK) &&
        ntohs(receivedSender.sin_port) != 0,
        "SENDER_ADDRESS_AND_PORT_PRESERVED") && passed;

    passed = Check(
        SumoSocket::IsAllowedSender(receivedSender, sumoPeer),
        "CONFIGURED_SUMO_PEER_IP_ACCEPTED") && passed;

    passed = Check(
        !normal.datagramTruncated,
        "NORMAL_DATAGRAM_NOT_TRUNCATED") && passed;

    // ------------------------------------------------------------
    // 7. A zero-length UDP datagram is still a valid datagram.
    // ------------------------------------------------------------

    const char zeroLengthPayload = '\0';

    const bool zeroSent = SendDatagram(
        senderFd,
        destination,
        &zeroLengthPayload,
        0);

    passed = Check(
        zeroSent,
        "ZERO_LENGTH_DATAGRAM_SENT") && passed;

    receivedSender = {};

    const auto zero = ReceiveOnce(
        receiveFd,
        receiveBuffer,
        sizeof(receiveBuffer),
        receivedSender);

    passed = Check(
        zero.status == SumoReceiveStatus::Datagram &&
        zero.bytes == 0 &&
        !zero.datagramTruncated,
        "ZERO_LENGTH_DATAGRAM_CLASSIFIED_AS_DATAGRAM") && passed;

    // ------------------------------------------------------------
    // 8. Truncation: the returned length must remain the original
    //    datagram length, not merely the copied buffer length.
    // ------------------------------------------------------------

    const std::string largePayload = "SUMO_TRUNCATION_PROBE";
    char shortBuffer[5]{};

    const bool largeSent = SendDatagram(
        senderFd,
        destination,
        largePayload.data(),
        largePayload.size());

    passed = Check(
        largeSent,
        "OVERSIZED_DATAGRAM_SENT") && passed;

    receivedSender = {};

    const auto truncated = ReceiveOnce(
        receiveFd,
        shortBuffer,
        sizeof(shortBuffer),
        receivedSender);

    const bool firstBytesValid =
        std::memcmp(
            shortBuffer,
            largePayload.data(),
            sizeof(shortBuffer)) == 0;

    passed = Check(
        truncated.status == SumoReceiveStatus::Datagram &&
        truncated.datagramTruncated &&
        truncated.bytes == static_cast<ssize_t>(largePayload.size()) &&
        firstBytesValid,
        "TRUNCATION_FLAG_AND_ORIGINAL_LENGTH_REPORTED") && passed;

    // ------------------------------------------------------------
    // 9. The queue must be empty after all datagrams were consumed.
    // ------------------------------------------------------------

    const auto drained = ReceiveOnce(
        receiveFd,
        receiveBuffer,
        sizeof(receiveBuffer),
        receivedSender);

    passed = Check(
        drained.status == SumoReceiveStatus::WouldBlock,
        "QUEUE_DRAINED_AFTER_THREE_DATAGRAMS") && passed;

    // ------------------------------------------------------------
    // 10. Overflow reporting is optional at platform level.
    // ------------------------------------------------------------

#ifdef SO_RXQ_OVFL
    passed = Check(
        rxQueueOverflowEnabled,
        "SO_RXQ_OVFL_OPTION_ENABLED") && passed;
#else
    passed = Check(
        !rxQueueOverflowEnabled,
        "SO_RXQ_OVFL_NOT_EXPOSED_BY_PLATFORM_HEADERS") && passed;
#endif

    // ------------------------------------------------------------
    // 11. Close resources and verify descriptor reset.
    // ------------------------------------------------------------

    ::close(senderFd);
    SumoSocket::Close(receiveFd);

    passed = Check(
        receiveFd == -1,
        "SOCKET_CLOSE_RESETS_DESCRIPTOR") && passed;

    std::cout << "SUMO_SOCKET_RUNTIME="
              << (passed ? "PASS" : "FAIL")
              << '\n';

    return passed ? 0 : 1;
}
