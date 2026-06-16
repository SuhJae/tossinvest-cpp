#include "toss/model/price_limits.hpp"

#include <nlohmann/json.hpp>

namespace toss {
namespace {

// Decimals arrive as either JSON strings ("8.27") or numbers (8.27). Parse both
// exactly via the textual form so we never route money through a double.
std::optional<Decimal> opt_decimal_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    const auto& v = j.at(key);
    const std::string text = v.is_string() ? v.get<std::string>() : v.dump();
    auto parsed = Decimal::parse(text);
    if (!parsed) return std::nullopt;
    return *parsed;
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

void from_json(const nlohmann::json& j, PriceLimitResponse& v) {
    v.timestamp = timestamp_at(j, "timestamp");
    v.upper_limit_price = opt_decimal_at(j, "upperLimitPrice");
    v.lower_limit_price = opt_decimal_at(j, "lowerLimitPrice");
    v.currency = currency_at(j, "currency");
}

}  // namespace toss
