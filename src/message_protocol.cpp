#include "message_protocol.h"
#include "network_utils.h"

#include <cstring>

std::optional<ExchangeBMessageHeader> parseHeader(const uint8_t* payload, size_t length) {
    if (length < sizeof(ExchangeBMessageHeader)) {
        return std::nullopt;
    }

    ExchangeBMessageHeader header;
    std::memcpy(&header, payload, sizeof(header));
    header.messageLength = ntohl(header.messageLength);
    header.securityId = ntohl(header.securityId);
    header.numUpdates = ntohs(header.numUpdates);
    return header;
}

std::optional<LevelUpdate> parseLevelUpdate(const uint8_t* payload, size_t length) {
    if (length < sizeof(LevelUpdate)) {
        return std::nullopt;
    }

    LevelUpdate update;
    std::memcpy(&update, payload, sizeof(update));
    update.scaledPrice = static_cast<int64_t>(net::ntoh64(static_cast<uint64_t>(update.scaledPrice)));
    update.qty = ntohl(update.qty);
    return update;
}

ExchangeAInternalMessage makeExchangeAInternalMessage(uint32_t securityId, int64_t scaledMicroPrice) {
    ExchangeAInternalMessage message;
    message.securityId = htonl(securityId);
    message.scaledMicroPrice = static_cast<int64_t>(net::hton64(static_cast<uint64_t>(scaledMicroPrice)));
    return message;
}
