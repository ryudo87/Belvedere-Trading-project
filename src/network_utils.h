#pragma once

#include <arpa/inet.h>
#include <cstdint>
#include <string>
#include <string_view>
#include <sys/socket.h>

namespace net {

uint64_t ntoh64(uint64_t value);
uint64_t hton64(uint64_t value);

[[noreturn]] void throwSystemError(std::string_view message);
void validatePort(int port, std::string_view name);
bool isMulticastAddress(std::string_view ip);
sockaddr_in resolveTcpAddress(std::string_view host, int port);
bool sendAll(int socketFd, const void* data, size_t length);

class SocketGuard {
public:
    explicit SocketGuard(int fd = -1) noexcept;
    ~SocketGuard() noexcept;
    SocketGuard(const SocketGuard&) = delete;
    SocketGuard& operator=(const SocketGuard&) = delete;
    SocketGuard(SocketGuard&& other) noexcept;
    SocketGuard& operator=(SocketGuard&& other) noexcept;
    int get() const noexcept;

private:
    int fd_;
};

SocketGuard connectToExchangeA(const std::string& tcpHost, int tcpPort, const sockaddr_in& tcpAddrTemplate);

} // namespace net
