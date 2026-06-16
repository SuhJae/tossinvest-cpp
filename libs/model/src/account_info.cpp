#include "toss/model/account_info.hpp"

#include <nlohmann/json.hpp>

namespace toss {
namespace {

// Decimals arrive as either JSON strings ("8.27") or numbers (8.27); parse the
// textual form so money never routes through a double.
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

// Optional KstDate string (YYYY-MM-DD): absent/null -> std::nullopt.
std::optional<std::string> opt_string_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return std::nullopt;
    return j.at(key).get<std::string>();
}

}  // namespace

void from_json(const nlohmann::json& j, AccountType& v) {
    if (j.is_string()) {
        v.wire = j.get<std::string>();
    } else {
        v.wire.clear();
    }
}

void from_json(const nlohmann::json& j, BuyingPowerResponse& v) {
    v.currency = currency_at(j, "currency");
    v.cash_buying_power = decimal_at(j, "cashBuyingPower");
}

void from_json(const nlohmann::json& j, SellableQuantityResponse& v) {
    v.sellable_quantity = decimal_at(j, "sellableQuantity");
}

void from_json(const nlohmann::json& j, Commission& v) {
    if (j.contains("marketCountry")) j.at("marketCountry").get_to(v.market_country);
    v.commission_rate = decimal_at(j, "commissionRate");
    v.start_date = opt_string_at(j, "startDate");  // #[serde(default)]
    v.end_date = opt_string_at(j, "endDate");       // #[serde(default)]
}

}  // namespace toss
