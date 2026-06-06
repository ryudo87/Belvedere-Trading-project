#include "message_protocol.h"
#include "network_utils.h"
#include "order_book.h"

#include <arpa/inet.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

static int testsRun = 0;
static int testsFailed = 0;

static void expect(bool condition, const std::string& name) {
    ++testsRun;
    if (!condition) {
        std::cerr << "FAILED: " << name << "\n";
        ++testsFailed;
    }
}

static bool approxEqual(double a, double b, double epsilon = 1e-9) {
    return std::fabs(a - b) <= epsilon;
}

class TestOrderBook : public OrderBook {
public:
    TestOrderBook() = default;

    int numLevels() const override {
        return static_cast<int>(kMaxLevels);
    }

    double bidPrice(int level) const override {
        return bids_[level].price;
    }

    int bidSize(int level) const override {
        return bids_[level].size;
    }

    double askPrice(int level) const override {
        return asks_[level].price;
    }

    int askSize(int level) const override {
        return asks_[level].size;
    }

    void setBid(int level, double price, int size) {
        bids_[level].price = price;
        bids_[level].size = size;
    }

    void setAsk(int level, double price, int size) {
        asks_[level].price = price;
        asks_[level].size = size;
    }

private:
    static constexpr size_t kMaxLevels = 10;
    struct LevelData {
        double price = 0.0;
        int size = 0;
    };
    std::array<LevelData, kMaxLevels> bids_{};
    std::array<LevelData, kMaxLevels> asks_{};
};

static void testExchangeBOrderBookUpdate() {
    ExchangeBOrderBook book;
    book.updateLevel(0, 0, 1000000000LL, 10);
    book.updateLevel(0, 1, 1010000000LL, 20);
    expect(approxEqual(book.bidPrice(0), 1.0), "Bid price level 0 updates correctly");
    expect(book.bidSize(0) == 10, "Bid size level 0 updates correctly");
    expect(approxEqual(book.askPrice(0), 1.01), "Ask price level 0 updates correctly");
    expect(book.askSize(0) == 20, "Ask size level 0 updates correctly");

    book.updateLevel(ExchangeBOrderBook::kMaxLevels, 0, 2000000000LL, 5);
    expect(book.bidSize(0) == 10, "Invalid bid level is ignored");
}

static void testMicroPriceCalculator() {
    TestOrderBook book;
    book.setBid(0, 100.0, 10);
    book.setBid(1, 99.0, 20);
    book.setAsk(0, 101.0, 15);
    book.setAsk(1, 102.0, 25);

    MicroPriceCalculator calculator;
    const double microPrice = calculator.calculateMicroPrice(book);

    const double bidValue = 100.0 * 10.0 + 99.0 * 20.0;
    const double bidWeight = 30.0;
    const double bidVwap = bidValue / bidWeight;
    const double askValue = 101.0 * 15.0 + 102.0 * 25.0;
    const double askWeight = 40.0;
    const double askVwap = askValue / askWeight;
    const double midpoint = 0.5 * (bidVwap + askVwap);
    const double priceSpread = askVwap - bidVwap;
    const double imbalance = (30.0 - 40.0) / (30.0 + 40.0);
    const double expected = midpoint + imbalance * priceSpread * 0.25;

    expect(approxEqual(microPrice, expected), "MicroPriceCalculator produces expected value");
}

static void testMicroPriceCalculatorNoLiquidity() {
    TestOrderBook book;
    MicroPriceCalculator calculator;
    const double microPrice = calculator.calculateMicroPrice(book);
    expect(approxEqual(microPrice, 0.0), "MicroPriceCalculator returns zero when there is no liquidity");
}

static void testMicroPriceCalculatorSingleSide() {
    TestOrderBook book;
    book.setBid(0, 100.0, 10);
    MicroPriceCalculator calculator;
    const double microPrice = calculator.calculateMicroPrice(book);

    const double bidVwap = 100.0;
    const double askVwap = 0.0;
    const double midpoint = 0.5 * (bidVwap + askVwap);
    const double priceSpread = askVwap - bidVwap;
    const double imbalance = 1.0;
    const double expected = midpoint + imbalance * priceSpread * 0.25;

    expect(approxEqual(microPrice, expected), "MicroPriceCalculator handles one-sided book correctly");
}

static void testExchangeBOrderBookInvalidSide() {
    ExchangeBOrderBook book;
    book.updateLevel(0, 2, 1000000000LL, 5);
    expect(book.bidSize(0) == 0, "Invalid side does not update bid levels");
    expect(book.askSize(0) == 0, "Invalid side does not update ask levels");
}

static void testNetworkUtilsPortValidation() {
    net::validatePort(1, "Test port");
    net::validatePort(65535, "Test port");
    try {
        net::validatePort(0, "Test port");
        expect(false, "validatePort rejects 0");
    } catch (const std::invalid_argument&) {
        expect(true, "validatePort rejects 0");
    }
    try {
        net::validatePort(65536, "Test port");
        expect(false, "validatePort rejects >65535");
    } catch (const std::invalid_argument&) {
        expect(true, "validatePort rejects >65535");
    }
}

static void testNetworkUtilsMulticastAddress() {
    expect(net::isMulticastAddress("225.0.0.1"), "Multicast address is detected as valid");
    expect(!net::isMulticastAddress("192.168.0.1"), "Unicast address is detected as invalid multicast");
    expect(!net::isMulticastAddress("not-an-ip"), "Invalid IP string returns false");
}

static void testNetworkUtilsHostOrderConversions() {
    const uint64_t value = 0x0123456789ABCDEFULL;
    const uint64_t converted = net::ntoh64(net::hton64(value));
    expect(converted == value, "hton64/ntoh64 round-trip preserves value");
}

static void testMessageProtocolParsing() {
    ExchangeBMessageHeader header{};
    header.messageLength = htonl(static_cast<uint32_t>(sizeof(ExchangeBMessageHeader)));
    header.securityId = htonl(0x12345678);
    header.numUpdates = htons(1);

    std::vector<uint8_t> headerBuffer(sizeof(ExchangeBMessageHeader));
    std::memcpy(headerBuffer.data(), &header, sizeof(header));
    const auto parsedHeader = parseHeader(headerBuffer.data(), headerBuffer.size());
    expect(parsedHeader.has_value(), "parseHeader returns a value for valid buffer");
    expect(parsedHeader->messageLength == sizeof(ExchangeBMessageHeader), "parseHeader decodes messageLength correctly");
    expect(parsedHeader->securityId == 0x12345678, "parseHeader decodes securityId correctly");
    expect(parsedHeader->numUpdates == 1, "parseHeader decodes numUpdates correctly");

    const auto invalidHeader = parseHeader(headerBuffer.data(), headerBuffer.size() - 1);
    expect(!invalidHeader.has_value(), "parseHeader rejects too-short payload");

    LevelUpdate encodedUpdate{};
    encodedUpdate.level = 2;
    encodedUpdate.side = 1;
    encodedUpdate.scaledPrice = static_cast<int64_t>(net::hton64(1000000000ULL));
    encodedUpdate.qty = htonl(50);

    std::vector<uint8_t> updateBuffer(sizeof(LevelUpdate));
    std::memcpy(updateBuffer.data(), &encodedUpdate, sizeof(encodedUpdate));
    const auto parsedUpdate = parseLevelUpdate(updateBuffer.data(), updateBuffer.size());
    expect(parsedUpdate.has_value(), "parseLevelUpdate returns a value for valid buffer");
    expect(parsedUpdate->level == 2, "parseLevelUpdate decodes level correctly");
    expect(parsedUpdate->side == 1, "parseLevelUpdate decodes side correctly");
    expect(parsedUpdate->scaledPrice == 1000000000LL, "parseLevelUpdate decodes scaledPrice correctly");
    expect(parsedUpdate->qty == 50u, "parseLevelUpdate decodes qty correctly");

    const auto invalidUpdate = parseLevelUpdate(updateBuffer.data(), updateBuffer.size() - 1);
    expect(!invalidUpdate.has_value(), "parseLevelUpdate rejects too-short payload");

    const int64_t expectedValue = -123456789012345LL;
    const ExchangeAInternalMessage outbound = makeExchangeAInternalMessage(0xAABBCCDDu, expectedValue);
    expect(ntohl(outbound.securityId) == 0xAABBCCDDu, "makeExchangeAInternalMessage encodes securityId in network order");
    expect(static_cast<int64_t>(net::ntoh64(static_cast<uint64_t>(outbound.scaledMicroPrice))) == expectedValue,
           "makeExchangeAInternalMessage encodes scaledMicroPrice in network order");
}

int main() {
    testExchangeBOrderBookUpdate();
    testExchangeBOrderBookInvalidSide();
    testMicroPriceCalculator();
    testMicroPriceCalculatorNoLiquidity();
    testMicroPriceCalculatorSingleSide();
    testNetworkUtilsPortValidation();
    testNetworkUtilsMulticastAddress();
    testNetworkUtilsHostOrderConversions();
    testMessageProtocolParsing();

    std::cout << testsRun << " tests run, " << testsFailed << " failed.\n";
    return testsFailed == 0 ? 0 : 1;
}
