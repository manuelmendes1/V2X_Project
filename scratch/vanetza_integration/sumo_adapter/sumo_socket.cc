#include "sumo_socket.h"

#include "vanetza_integration/context/simulation_context/simulation_context.h"
#include "vanetza_integration/core/v2x_log.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <sys/uio.h>

bool SumoSocket::Init(
    int& socketFd,
    sockaddr_in& localAddr,
    sockaddr_in& sumoAddr,
    int localPort,
    const std::string& sumoIp,
    int sumoPort,
    bool* rxQueueOverflowEnabled)
{
    if (rxQueueOverflowEnabled)
    {
        *rxQueueOverflowEnabled = false;
    }

    socketFd = ::socket(AF_INET, SOCK_DGRAM, 0);

    if (socketFd < 0)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "SOCKET_FAIL",
            "-",
            0,
            0,
            -1,
            "Unable to create UDP socket");
        return false;
    }

#ifdef SO_RXQ_OVFL
    const int enableRxQueueOverflow = 1;

    if (::setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RXQ_OVFL,
            &enableRxQueueOverflow,
            sizeof(enableRxQueueOverflow)) == 0)
    {
        if (rxQueueOverflowEnabled)
        {
            *rxQueueOverflowEnabled = true;
        }

        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::INFO,
            "SUMO",
            "SO_RXQ_OVFL_ENABLED",
            "-",
            0,
            0,
            -1,
            "Kernel UDP queue overflow reporting enabled");
    }
    else
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::INFO,
            "SUMO",
            "SO_RXQ_OVFL_UNAVAILABLE",
            "-",
            0,
            0,
            -1,
            std::string("Unable to enable kernel queue overflow reporting: ")
                + std::strerror(errno));
    }
#else
    V2XWriteLog(
        SimulationContext::simulationStep,
        V2XLogLevel::INFO,
        "SUMO",
        "SO_RXQ_OVFL_UNAVAILABLE",
        "-",
        0,
        0,
        -1,
        "SO_RXQ_OVFL is not available on this platform");
#endif

    const int requestedReceiveBufferBytes = 4 * 1024 * 1024;

    if (::setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RCVBUF,
            &requestedReceiveBufferBytes,
            sizeof(requestedReceiveBufferBytes)) < 0)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "SO_RCVBUF_FAIL",
            "-",
            0,
            0,
            -1,
            "Unable to configure UDP receive buffer");

        ::close(socketFd);
        socketFd = -1;
        return false;
    }

    int effectiveReceiveBufferBytes = 0;
    socklen_t receiveBufferLength = sizeof(effectiveReceiveBufferBytes);

    if (::getsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RCVBUF,
            &effectiveReceiveBufferBytes,
            &receiveBufferLength) < 0)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "SO_RCVBUF_VERIFY_FAIL",
            "-",
            0,
            0,
            -1,
            "Unable to verify UDP receive buffer");

        ::close(socketFd);
        socketFd = -1;
        return false;
    }

    if (effectiveReceiveBufferBytes < requestedReceiveBufferBytes)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "SO_RCVBUF_TOO_SMALL",
            "-",
            0,
            0,
            -1,
            "Effective UDP receive buffer is smaller than requested");

        ::close(socketFd);
        socketFd = -1;
        return false;
    }

    V2XWriteLog(
        SimulationContext::simulationStep,
        V2XLogLevel::INFO,
        "SUMO",
        "SO_RCVBUF_CONFIGURED",
        "-",
        0,
        0,
        -1,
        "requested_bytes="
            + std::to_string(requestedReceiveBufferBytes)
            + " effective_bytes="
            + std::to_string(effectiveReceiveBufferBytes));

    std::memset(&localAddr, 0, sizeof(sockaddr_in));

    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(localPort);
    localAddr.sin_addr.s_addr = INADDR_ANY;

    if (::bind(
            socketFd,
            reinterpret_cast<sockaddr*>(&localAddr),
            sizeof(sockaddr_in)) < 0)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "BIND_FAIL",
            "-",
            0,
            0,
            -1,
            "Unable to bind UDP socket");

        ::close(socketFd);
        socketFd = -1;
        return false;
    }

    std::memset(&sumoAddr, 0, sizeof(sockaddr_in));

    sumoAddr.sin_family = AF_INET;
    sumoAddr.sin_port = htons(sumoPort);

    if (::inet_pton(AF_INET, sumoIp.c_str(), &sumoAddr.sin_addr) != 1)
    {
        V2XWriteLog(
            SimulationContext::simulationStep,
            V2XLogLevel::ERROR,
            "SUMO",
            "INVALID_IP",
            "-",
            0,
            0,
            -1,
            "Invalid SUMO IPv4 address");

        ::close(socketFd);
        socketFd = -1;
        return false;
    }

    V2XWriteLog(
        SimulationContext::simulationStep,
        V2XLogLevel::INFO,
        "SUMO",
        "INIT_OK",
        "-",
        0,
        0,
        -1,
        "UDP adapter initialized");

    return true;
}

SumoReceiveResult SumoSocket::Receive(
    int socketFd,
    char* buffer,
    std::size_t bufferSize,
    sockaddr_in& sender,
    socklen_t& senderLen)
{
    SumoReceiveResult result;

    if (socketFd < 0)
    {
        result.status = SumoReceiveStatus::Error;
        result.errorNumber = EBADF;
        return result;
    }

    if (!buffer || bufferSize == 0)
    {
        result.status = SumoReceiveStatus::Error;
        result.errorNumber = EINVAL;
        return result;
    }

    iovec ioVector{};
    ioVector.iov_base = buffer;
    ioVector.iov_len = bufferSize;

    alignas(cmsghdr)
        unsigned char control[CMSG_SPACE(sizeof(std::uint32_t))]{};

    msghdr message{};
    message.msg_name = &sender;
    message.msg_namelen = senderLen;
    message.msg_iov = &ioVector;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);

    const ssize_t bytes = ::recvmsg(
        socketFd,
        &message,
        MSG_DONTWAIT | MSG_TRUNC);

    if (bytes < 0)
    {
        const int receiveError = errno;
        result.errorNumber = receiveError;

        if (receiveError == EAGAIN ||
            receiveError == EWOULDBLOCK)
        {
            result.status = SumoReceiveStatus::WouldBlock;
        }
        else if (receiveError == EINTR)
        {
            result.status = SumoReceiveStatus::Interrupted;
        }
        else
        {
            result.status = SumoReceiveStatus::Error;
        }

        return result;
    }

    result.status = SumoReceiveStatus::Datagram;
    result.bytes = bytes;
    result.messageFlags = message.msg_flags;

    result.datagramTruncated =
        (message.msg_flags & MSG_TRUNC) != 0;

    result.controlTruncated =
        (message.msg_flags & MSG_CTRUNC) != 0;

    senderLen = message.msg_namelen;

#ifdef SO_RXQ_OVFL
    for (cmsghdr* header = CMSG_FIRSTHDR(&message);
         header != nullptr;
         header = CMSG_NXTHDR(&message, header))
    {
        if (header->cmsg_level != SOL_SOCKET ||
            header->cmsg_type != SO_RXQ_OVFL ||
            header->cmsg_len < CMSG_LEN(sizeof(std::uint32_t)))
        {
            continue;
        }

        std::memcpy(
            &result.rxQueueOverflow,
            CMSG_DATA(header),
            sizeof(result.rxQueueOverflow));

        result.hasRxQueueOverflow = true;
        break;
    }
#endif

    return result;
}

bool SumoSocket::IsAllowedSender(
    const sockaddr_in& sender,
    const sockaddr_in& expectedPeer)
{
    return sender.sin_family == AF_INET
        && expectedPeer.sin_family == AF_INET
        && sender.sin_addr.s_addr == expectedPeer.sin_addr.s_addr;
}

bool SumoSocket::Send(int socketFd, const sockaddr_in& destination, const std::string& message){

    // =====================================================
    // A negative descriptor indicates that the socket was never initialized or has already been closed.
    // =====================================================

    if (socketFd < 0)
        return false;

    const ssize_t bytes = ::sendto(socketFd, message.data(), message.size(), 0, reinterpret_cast<const sockaddr*>(&destination), sizeof(sockaddr_in));

    // =====================================================
    // sendto() should transmit the complete message in a single UDP datagram.
    // =====================================================

    return bytes == static_cast<ssize_t>(message.size());
}

void SumoSocket::Close(int& socketFd){

    // =====================================================
    // Release the UDP socket associated with the SUMO
    // communication adapter.
    //
    // Closing an already invalid descriptor is ignored,
    // making this operation safe to call multiple times.
    //
    // After the operating system resource is released, the
    // descriptor is reset to -1 to prevent accidental reuse.
    // =====================================================

    if (socketFd >= 0){

        ::close(socketFd);

        socketFd = -1;

        V2XWriteLog(SimulationContext::simulationStep, V2XLogLevel::INFO, "SUMO", "SOCKET_CLOSED", "-", 0, 0, -1, "UDP adapter socket closed");
    }
}
