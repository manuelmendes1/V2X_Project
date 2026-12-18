#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>

#include <netinet/in.h>

enum class SumoReceiveStatus
{
    Datagram,
    WouldBlock,
    Interrupted,
    Error
};

struct SumoReceiveResult
{
    SumoReceiveStatus status{SumoReceiveStatus::Error};

    ssize_t bytes{-1};
    int errorNumber{0};
    int messageFlags{0};

    bool datagramTruncated{false};
    bool controlTruncated{false};

    bool hasRxQueueOverflow{false};
    std::uint32_t rxQueueOverflow{0};
};

class SumoSocket
{
public:
    static bool Init(
        int& socketFd,
        sockaddr_in& localAddr,
        sockaddr_in& sumoAddr,
        int localPort,
        const std::string& sumoIp,
        int sumoPort,
        bool* rxQueueOverflowEnabled = nullptr);

    static void Close(int& socketFd);

    static SumoReceiveResult Receive(
        int socketFd,
        char* buffer,
        std::size_t bufferSize,
        sockaddr_in& sender,
        socklen_t& senderLen);

    static bool IsAllowedSender(
        const sockaddr_in& sender,
        const sockaddr_in& expectedPeer);

    static bool Send(
        int socketFd,
        const sockaddr_in& destination,
        const std::string& message);
};
