#include "order_book.h"

#include <algorithm>

int ExchangeBOrderBook::numLevels() const {
    return static_cast<int>(kMaxLevels);
}

double ExchangeBOrderBook::bidPrice(int level) const {
    return bids_[level].price;
}

int ExchangeBOrderBook::bidSize(int level) const {
    return bids_[level].size;
}

double ExchangeBOrderBook::askPrice(int level) const {
    return asks_[level].price;
}

int ExchangeBOrderBook::askSize(int level) const {
    return asks_[level].size;
}

void ExchangeBOrderBook::updateLevel(uint8_t level, uint8_t side, int64_t scaledPrice, uint32_t qty) {
    if (level >= kMaxLevels) {
        return;
    }

    const double actualPrice = static_cast<double>(scaledPrice) / 1'000'000'000.0;
    if (side == 0) {
        bids_[level].price = actualPrice;
        bids_[level].size = static_cast<int>(qty);
    } else if (side == 1) {
        asks_[level].price = actualPrice;
        asks_[level].size = static_cast<int>(qty);
    }
}

double MicroPriceCalculator::calculateMicroPrice(const OrderBook& orderBook) const {
    const int levels = std::min(orderBook.numLevels(), kEffectiveLevels);
    if (levels <= 0) {
        return 0.0;
    }

    double bidValue = 0.0;
    double bidWeight = 0.0;
    double askValue = 0.0;
    double askWeight = 0.0;
    double bidSize = 0.0;
    double askSize = 0.0;

    for (int level = 0; level < levels; ++level) {
        const double bp = orderBook.bidPrice(level);
        const double bs = static_cast<double>(orderBook.bidSize(level));
        const double ap = orderBook.askPrice(level);
        const double as = static_cast<double>(orderBook.askSize(level));

        if (bs > 0.0) {
            bidValue += bp * bs;
            bidWeight += bs;
            bidSize += bs;
        }
        if (as > 0.0) {
            askValue += ap * as;
            askWeight += as;
            askSize += as;
        }
    }

    const double bidVwap = (bidWeight > 0.0) ? (bidValue / bidWeight) : orderBook.bidPrice(0);
    const double askVwap = (askWeight > 0.0) ? (askValue / askWeight) : orderBook.askPrice(0);
    const double midpoint = 0.5 * (bidVwap + askVwap);
    const double priceSpread = askVwap - bidVwap;

    const double imbalance = (bidSize + askSize > 0.0)
        ? ((bidSize - askSize) / (bidSize + askSize))
        : 0.0;

    return midpoint + imbalance * priceSpread * 0.25;
}
