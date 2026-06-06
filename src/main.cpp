#include "message_protocol.h"
#include "network_utils.h"
#include "order_book.h"

#include <arpa/inet.h>
#include <chrono>
#include <iostream>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

int main(int argc, char* argv[]) {
    try {
        if (argc != 6) {
            std::cerr << "Usage: " << argv[0]
                      << " <multicast_ip> <multicast_port> <adapter_name> <tcp_host> <tcp_port>\n";
            return EXIT_FAILURE;
        }

        const std::string multicastIp = argv[1];
        const int multicastPort = std::stoi(argv[2]);
        const std::string adapterName = argv[3];
        const std::string tcpHost = argv[4];
        const int tcpPort = std::stoi(argv[5]);

        net::validatePort(multicastPort, "Multicast port");
        net::validatePort(tcpPort, "TCP port");

        if (!net::isMulticastAddress(multicastIp)) {
            throw std::invalid_argument("Invalid multicast group address");
        }

        const sockaddr_in tcpAddrTemplate = net::resolveTcpAddress(tcpHost, tcpPort);
        net::SocketGuard tcpSock = net::connectToExchangeA(tcpHost, tcpPort, tcpAddrTemplate);

        net::SocketGuard udpSock(socket(AF_INET, SOCK_DGRAM, 0));
        if (udpSock.get() < 0) {
            net::throwSystemError("Failed to create UDP socket");
        }

        const int reuse = 1;
        if (setsockopt(udpSock.get(), SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
            net::throwSystemError("Failed to set SO_REUSEADDR");
        }

        sockaddr_in udpAddr{};
        udpAddr.sin_family = AF_INET;
        udpAddr.sin_port = htons(static_cast<uint16_t>(multicastPort));
        udpAddr.sin_addr.s_addr = INADDR_ANY;

        if (bind(udpSock.get(), reinterpret_cast<sockaddr*>(&udpAddr), sizeof(udpAddr)) < 0) {
            net::throwSystemError("Failed to bind UDP socket");
        }

        ip_mreqn membership{};
        if (inet_pton(AF_INET, multicastIp.c_str(), &membership.imr_multiaddr) != 1) {
            throw std::invalid_argument("Invalid multicast IP address");
        }
        membership.imr_address.s_addr = INADDR_ANY;
        membership.imr_ifindex = if_nametoindex(adapterName.c_str());
        if (membership.imr_ifindex == 0) {
            throw std::invalid_argument("Invalid network adapter name");
        }

        if (setsockopt(udpSock.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof(membership)) < 0) {
            net::throwSystemError("Failed to join multicast group");
        }

        std::cout << "Listening to Multicast " << multicastIp << ":" << multicastPort
                  << " on " << adapterName << "\n";

        std::unordered_map<uint32_t, ExchangeBOrderBook> orderBooks;
        MicroPriceCalculator calculator;
        std::unordered_map<uint32_t, int64_t> lastSentMicroPrice;
        std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> lastSentAt;

        constexpr int64_t kScalingFactor = 1'000'000'000LL;
        constexpr int64_t kMinScaledDelta = 10;
        const std::chrono::milliseconds kRetransmitInterval(5000);
        const std::chrono::milliseconds kPollTimeout(1000);

        std::vector<uint8_t> buffer(64 * 1024);

        pollfd pfd{};
        pfd.fd = udpSock.get();
        pfd.events = POLLIN;

        auto sendMicroPrice = [&](int socketFd, uint32_t securityId, int64_t scaledMicroPrice) {
            const ExchangeAInternalMessage outbound = makeExchangeAInternalMessage(securityId, scaledMicroPrice);
            return net::sendAll(socketFd, &outbound, sizeof(outbound));
        };

        auto resendKnownPrices = [&](int socketFd) {
            const auto now = std::chrono::steady_clock::now();
            for (const auto& [securityId, price] : lastSentMicroPrice) {
                if (!sendMicroPrice(socketFd, securityId, price)) {
                    return false;
                }
                lastSentAt[securityId] = now;
            }
            return true;
        };

        while (true) {
            const int pollResult = poll(&pfd, 1, static_cast<int>(kPollTimeout.count()));
            if (pollResult < 0) {
                if (errno == EINTR) {
                    continue;
                }
                net::throwSystemError("poll failed");
            }

            const auto now = std::chrono::steady_clock::now();
            if (pollResult == 0) {
                for (auto& [securityId, lastTime] : lastSentAt) {
                    if (now - lastTime >= kRetransmitInterval) {
                        const int64_t lastPrice = lastSentMicroPrice[securityId];
                        if (!sendMicroPrice(tcpSock.get(), securityId, lastPrice)) {
                            tcpSock = net::connectToExchangeA(tcpHost, tcpPort, tcpAddrTemplate);
                            if (!resendKnownPrices(tcpSock.get())) {
                                net::throwSystemError("Failed to resend known micro-prices after reconnect");
                            }
                            break;
                        }
                        lastTime = now;
                    }
                }
                continue;
            }

            if ((pfd.revents & POLLIN) == 0) {
                continue;
            }

            const ssize_t bytesRead = recv(udpSock.get(), buffer.data(), buffer.size(), 0);
            if (bytesRead < 0) {
                if (errno == EINTR) {
                    continue;
                }
                net::throwSystemError("UDP receive failed");
            }

            if (static_cast<size_t>(bytesRead) < sizeof(ExchangeBMessageHeader)) {
                continue;
            }

            const auto headerOpt = parseHeader(buffer.data(), static_cast<size_t>(bytesRead));
            if (!headerOpt.has_value()) {
                continue;
            }

            const ExchangeBMessageHeader header = *headerOpt;
            const size_t expectedMessageLength = sizeof(ExchangeBMessageHeader) +
                static_cast<size_t>(header.numUpdates) * sizeof(LevelUpdate);
            if (header.messageLength != expectedMessageLength ||
                static_cast<size_t>(bytesRead) != header.messageLength ||
                header.numUpdates > ExchangeBOrderBook::kMaxLevels * 2) {
                continue;
            }

            ExchangeBOrderBook& orderBook = orderBooks[header.securityId];
            const uint8_t* updatePtr = buffer.data() + sizeof(ExchangeBMessageHeader);
            size_t remaining = static_cast<size_t>(bytesRead) - sizeof(ExchangeBMessageHeader);

            for (uint16_t i = 0; i < header.numUpdates; ++i) {
                const auto updateOpt = parseLevelUpdate(updatePtr, remaining);
                if (!updateOpt.has_value()) {
                    break;
                }
                const LevelUpdate update = *updateOpt;
                orderBook.updateLevel(update.level, update.side, update.scaledPrice, update.qty);
                updatePtr += sizeof(LevelUpdate);
                remaining -= sizeof(LevelUpdate);
            }

            const double microPrice = calculator.calculateMicroPrice(orderBook);
            const int64_t scaledMicroPrice = static_cast<int64_t>(microPrice * kScalingFactor);
            const int64_t previousPrice = lastSentMicroPrice[header.securityId];
            const int64_t priceDiff = (scaledMicroPrice >= previousPrice)
                ? scaledMicroPrice - previousPrice
                : previousPrice - scaledMicroPrice;

            if (previousPrice != 0 && priceDiff < kMinScaledDelta) {
                continue;
            }

            if (!sendMicroPrice(tcpSock.get(), header.securityId, scaledMicroPrice)) {
                tcpSock = net::connectToExchangeA(tcpHost, tcpPort, tcpAddrTemplate);
                if (!resendKnownPrices(tcpSock.get())) {
                    net::throwSystemError("Failed to resend known micro-prices after reconnect");
                }
            }

            lastSentMicroPrice[header.securityId] = scaledMicroPrice;
            lastSentAt[header.securityId] = now;
        }

        return EXIT_SUCCESS;
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return EXIT_FAILURE;
    }
}
