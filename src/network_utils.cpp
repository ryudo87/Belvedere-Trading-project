#include "network_utils.h"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <netdb.h>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace net {

SocketGuard::SocketGuard(int fd) noexcept : fd_(fd) {}

SocketGuard::~SocketGuard() noexcept {
    if (fd_ >= 0) {
        close(fd_);
    }
}

SocketGuard::SocketGuard(SocketGuard&& other) noexcept : fd_(other.fd_) {
    other.fd_ = -1;
}

SocketGuard& SocketGuard::operator=(SocketGuard&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) {
            close(fd_);
        }
        fd_ = other.fd_;
        other.fd_ = -1;
    }
    return *this;
}

int SocketGuard::get() const noexcept {
    return fd_;
}

uint64_t ntoh64(uint64_t value) {
    uint32_t high = ntohl(static_cast<uint32_t>(value >> 32));
    uint32_t low = ntohl(static_cast<uint32_t>(value & 0xffffffffULL));
    return (static_cast<uint64_t>(low) << 32) | high;
}

uint64_t hton64(uint64_t value) {
    uint32_t high = htonl(static_cast<uint32_t>(value >> 32));
    uint32_t low = htonl(static_cast<uint32_t>(value & 0xffffffffULL));
    return (static_cast<uint64_t>(low) << 32) | high;
}

[[noreturn]] void throwSystemError(std::string_view message) {
    throw std::runtime_error(std::string(message) + ": " + std::strerror(errno));
}

void validatePort(int port, std::string_view name) {
    if (port <= 0 || port > 65535) {
        throw std::invalid_argument(std::string(name) + " must be between 1 and 65535");
    }
}

bool isMulticastAddress(std::string_view ip) {
    in_addr addr{};
    if (inet_pton(AF_INET, std::string(ip).c_str(), &addr) != 1) {
        return false;
    }
    uint32_t value = ntohl(addr.s_addr);
    return value >= 0xE0000000u && value <= 0xEFFFFFFFu;
}

sockaddr_in resolveTcpAddress(std::string_view host, int port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* result = nullptr;
    int err = getaddrinfo(std::string(host).c_str(), nullptr, &hints, &result);
    if (err != 0 || result == nullptr) {
        throw std::invalid_argument("Invalid TCP host address: " + std::string(gai_strerror(err)));
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr = reinterpret_cast<sockaddr_in*>(result->ai_addr)->sin_addr;
    freeaddrinfo(result);
    return addr;
}

bool sendAll(int socketFd, const void* data, size_t length) {
    const char* bytes = static_cast<const char*>(data);
    size_t remaining = length;

    while (remaining > 0) {
        ssize_t sent = send(socketFd, bytes + (length - remaining), remaining, 0);
        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        remaining -= static_cast<size_t>(sent);
    }
    return true;
}

SocketGuard connectToExchangeA(const std::string& tcpHost, int tcpPort, const sockaddr_in& tcpAddrTemplate) {
    unsigned int backoffSeconds = 1;

    while (true) {
        SocketGuard sock(socket(AF_INET, SOCK_STREAM, 0));
        if (sock.get() < 0) {
            throwSystemError("Failed to create TCP socket");
        }

        const int enable = 1;
        if (setsockopt(sock.get(), SOL_SOCKET, SO_KEEPALIVE, &enable, sizeof(enable)) < 0) {
            throwSystemError("Failed to set SO_KEEPALIVE");
        }

        sockaddr_in tcpAddr = tcpAddrTemplate;
        if (connect(sock.get(), reinterpret_cast<sockaddr*>(&tcpAddr), sizeof(tcpAddr)) == 0) {
            std::cout << "Connected to Exchange A TCP at " << tcpHost << ":" << tcpPort << "\n";
            return sock;
        }

        std::cerr << "Reconnect attempt failed: " << std::strerror(errno)
                  << ". Retrying in " << backoffSeconds << " seconds.\n";
        std::this_thread::sleep_for(std::chrono::seconds(backoffSeconds));
        if (backoffSeconds < 30) {
            backoffSeconds *= 2;
        }
    }
}

} // namespace net
