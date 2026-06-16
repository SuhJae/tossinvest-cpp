#include "toss/model/holdings.hpp"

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

// Optional decimal: absent/null -> std::nullopt (never coerced to zero).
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

}  // namespace

void from_json(const nlohmann::json& j, MarketCountry& v) {
    if (j.is_string()) {
        v.wire = j.get<std::string>();
    } else {
        v.wire.clear();
    }
}

void from_json(const nlohmann::json& j, CurrencyBucket& v) {
    // NO camelCase rename: literal fields krw / usd.
    v.krw = decimal_at(j, "krw");
    v.usd = opt_decimal_at(j, "usd");  // #[serde(default)] — absent if no overseas holdings
}

void from_json(const nlohmann::json& j, MarketValue& v) {
    v.purchase_amount = decimal_at(j, "purchaseAmount");
    v.amount = decimal_at(j, "amount");
    v.amount_after_cost = decimal_at(j, "amountAfterCost");
}

void from_json(const nlohmann::json& j, ProfitLoss& v) {
    v.amount = decimal_at(j, "amount");
    v.amount_after_cost = decimal_at(j, "amountAfterCost");
    v.rate = decimal_at(j, "rate");
    v.rate_after_cost = decimal_at(j, "rateAfterCost");
}

void from_json(const nlohmann::json& j, DailyProfitLoss& v) {
    v.amount = decimal_at(j, "amount");
    v.rate = decimal_at(j, "rate");
}

void from_json(const nlohmann::json& j, Cost& v) {
    // NO camelCase rename: literal fields commission / tax.
    v.commission = decimal_at(j, "commission");
    v.tax = opt_decimal_at(j, "tax");  // #[serde(default)] — absent when no tax (typically US)
}

void from_json(const nlohmann::json& j, HoldingsItem& v) {
    v.symbol = j.value("symbol", std::string{});
    v.name = j.value("name", std::string{});
    if (j.contains("marketCountry")) j.at("marketCountry").get_to(v.market_country);
    v.currency = currency_at(j, "currency");
    v.quantity = decimal_at(j, "quantity");
    v.last_price = decimal_at(j, "lastPrice");
    v.average_purchase_price = decimal_at(j, "averagePurchasePrice");
    if (j.contains("marketValue")) j.at("marketValue").get_to(v.market_value);
    if (j.contains("profitLoss")) j.at("profitLoss").get_to(v.profit_loss);
    if (j.contains("dailyProfitLoss")) j.at("dailyProfitLoss").get_to(v.daily_profit_loss);
    if (j.contains("cost")) j.at("cost").get_to(v.cost);
}

void from_json(const nlohmann::json& j, OverviewMarketValue& v) {
    if (j.contains("amount")) j.at("amount").get_to(v.amount);
    if (j.contains("amountAfterCost")) j.at("amountAfterCost").get_to(v.amount_after_cost);
}

void from_json(const nlohmann::json& j, OverviewProfitLoss& v) {
    if (j.contains("amount")) j.at("amount").get_to(v.amount);
    if (j.contains("amountAfterCost")) j.at("amountAfterCost").get_to(v.amount_after_cost);
    v.rate = decimal_at(j, "rate");
    v.rate_after_cost = decimal_at(j, "rateAfterCost");
}

void from_json(const nlohmann::json& j, OverviewDailyProfitLoss& v) {
    if (j.contains("amount")) j.at("amount").get_to(v.amount);
    v.rate = decimal_at(j, "rate");
}

void from_json(const nlohmann::json& j, HoldingsOverview& v) {
    if (j.contains("totalPurchaseAmount"))
        j.at("totalPurchaseAmount").get_to(v.total_purchase_amount);
    if (j.contains("marketValue")) j.at("marketValue").get_to(v.market_value);
    if (j.contains("profitLoss")) j.at("profitLoss").get_to(v.profit_loss);
    if (j.contains("dailyProfitLoss")) j.at("dailyProfitLoss").get_to(v.daily_profit_loss);
    v.items.clear();
    if (j.contains("items") && j.at("items").is_array()) {
        for (const auto& e : j.at("items")) v.items.push_back(e.get<HoldingsItem>());
    }
}

}  // namespace toss
