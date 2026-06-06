#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

class OrderBook {
public:
    virtual ~OrderBook() = default;
    virtual int numLevels() const = 0;
    virtual double bidPrice(int level) const = 0;
    virtual int bidSize(int level) const = 0;
    virtual double askPrice(int level) const = 0;
    virtual int askSize(int level) const = 0;
};

class MicroPriceCalculator {
public:
    double calculateMicroPrice(const OrderBook& orderBook) const;

private:
    static constexpr int kEffectiveLevels = 5;
};

class ExchangeBOrderBook : public OrderBook {
public:
    static constexpr size_t kMaxLevels = 10;

    int numLevels() const override;
    double bidPrice(int level) const override;
    int bidSize(int level) const override;
    double askPrice(int level) const override;
    int askSize(int level) const override;

    void updateLevel(uint8_t level, uint8_t side, int64_t scaledPrice, uint32_t qty);

private:
    struct LevelData {
        double price = 0.0;
        int size = 0;
    };

    std::array<LevelData, kMaxLevels> bids_{};
    std::array<LevelData, kMaxLevels> asks_{};
};
