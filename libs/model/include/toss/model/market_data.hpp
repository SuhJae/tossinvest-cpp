#pragma once
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// One price level in the order book.
struct OrderbookEntry {
    Decimal price;
    Decimal volume;  // resting quantity at this price
};

/// Bid/ask book. `asks` ascend (lowest first); `bids` descend (highest first).
struct OrderbookResponse {
    std::optional<DateTime> timestamp;
    Currency currency = Currency::Krw;
    std::vector<OrderbookEntry> asks;
    std::vector<OrderbookEntry> bids;
};

/// Current / last traded price for one symbol.
struct PriceResponse {
    std::string symbol;
    std::optional<DateTime> timestamp;
    Decimal last_price;
    Currency currency = Currency::Krw;
};

/// One recent execution print.
struct Trade {
    Decimal price;
    Decimal volume;
    DateTime timestamp;
    Currency currency = Currency::Krw;
};

// nlohmann ADL hooks (defined in market_data.cpp). These read the inner DTO
// object; the client layer unwraps the API envelope and maps exceptions to
// toss::Error. Wire field names are validated against golden fixtures.
void from_json(const nlohmann::json& j, OrderbookEntry& v);
void from_json(const nlohmann::json& j, OrderbookResponse& v);
void from_json(const nlohmann::json& j, PriceResponse& v);
void from_json(const nlohmann::json& j, Trade& v);

}  // namespace toss
