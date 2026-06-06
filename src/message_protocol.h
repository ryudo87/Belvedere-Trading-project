#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#pragma pack(push, 1)

struct ExchangeBMessageHeader {
    uint32_t messageLength;
    uint32_t securityId;
    uint16_t numUpdates;
};

struct LevelUpdate {
    uint8_t level;
    uint8_t side;
    int64_t scaledPrice;
    uint32_t qty;
};

struct ExchangeAInternalMessage {
    uint32_t securityId;
    int64_t scaledMicroPrice;
};

#pragma pack(pop)

std::optional<ExchangeBMessageHeader> parseHeader(const uint8_t* payload, size_t length);
std::optional<LevelUpdate> parseLevelUpdate(const uint8_t* payload, size_t length);
ExchangeAInternalMessage makeExchangeAInternalMessage(uint32_t securityId, int64_t scaledMicroPrice);
