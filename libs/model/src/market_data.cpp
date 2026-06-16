#include "toss/model/market_data.hpp"

#include <nlohmann/json.hpp>

namespace toss {
namespace {

// Decimals arrive as either JSON strings ("8.27") or numbers (8.27). Parse both
// exactly via the textual form so we never route money through a double.
Decimal decimal_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return Decimal{};
    const auto& v = j.at(key);
    const std::string text = v.is_string() ? v.get<std::string>() : v.dump();
    auto parsed = Decimal::parse(text);
    return parsed ? *parsed : Decimal{};
}

Currency currency_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return Currency::Krw;
    return currency_from(j.at(key).get<std::string>());
}

std::optional<DateTime> timestamp_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    if (!j.at(key).is_string()) return std::nullopt;
    return DateTime::parse_iso8601(j.at(key).get<std::string>());
}

}  // namespace

void from_json(const nlohmann::json& j, OrderbookEntry& v) {
    v.price = decimal_at(j, "price");
    v.volume = decimal_at(j, "volume");
}

void from_json(const nlohmann::json& j, OrderbookResponse& v) {
    v.timestamp = timestamp_at(j, "timestamp");
    v.currency = currency_at(j, "currency");
    v.asks.clear();
    v.bids.clear();
    if (j.contains("asks")) {
        for (const auto& e : j.at("asks")) v.asks.push_back(e.get<OrderbookEntry>());
    }
    if (j.contains("bids")) {
        for (const auto& e : j.at("bids")) v.bids.push_back(e.get<OrderbookEntry>());
    }
}

void from_json(const nlohmann::json& j, PriceResponse& v) {
    v.symbol = j.value("symbol", std::string{});
    v.timestamp = timestamp_at(j, "timestamp");
    v.last_price = decimal_at(j, "lastPrice");  // API is camelCase
    v.currency = currency_at(j, "currency");
}

void from_json(const nlohmann::json& j, Trade& v) {
    v.price = decimal_at(j, "price");
    v.volume = decimal_at(j, "volume");
    if (auto ts = timestamp_at(j, "timestamp")) v.timestamp = *ts;
    v.currency = currency_at(j, "currency");
}

}  // namespace toss
