#include "toss/model/stock.hpp"

#include <nlohmann/json.hpp>

namespace toss {
namespace {

Decimal decimal_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return Decimal{};
    const auto& v = j.at(key);
    const std::string text = v.is_string() ? v.get<std::string>() : v.dump();
    auto parsed = Decimal::parse(text);
    return parsed ? *parsed : Decimal{};
}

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

bool bool_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_boolean()) return false;
    return j.at(key).get<bool>();
}

std::optional<bool> opt_bool_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    if (!j.at(key).is_boolean()) return std::nullopt;
    return j.at(key).get<bool>();
}

std::optional<std::string> opt_string_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    if (!j.at(key).is_string()) return std::nullopt;
    return j.at(key).get<std::string>();
}

}  // namespace

// Open enums: preserve the raw wire string verbatim (tolerate unknown values).
void from_json(const nlohmann::json& j, Market& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, SecurityType& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, ListingStatus& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, WarningType& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, KrMarketDetail& v) {
    v.liquidation_trading = bool_at(j, "liquidationTrading");
    v.nxt_supported = bool_at(j, "nxtSupported");
    v.krx_trading_suspended = bool_at(j, "krxTradingSuspended");
    v.nxt_trading_suspended = opt_bool_at(j, "nxtTradingSuspended");
}

void from_json(const nlohmann::json& j, StockInfo& v) {
    v.symbol = j.value("symbol", std::string{});
    v.name = j.value("name", std::string{});
    v.english_name = j.value("englishName", std::string{});
    v.isin_code = j.value("isinCode", std::string{});
    if (j.contains("market")) v.market = j.at("market").get<Market>();
    if (j.contains("securityType")) v.security_type = j.at("securityType").get<SecurityType>();
    v.is_common_share = bool_at(j, "isCommonShare");
    if (j.contains("status")) v.status = j.at("status").get<ListingStatus>();
    v.currency = currency_at(j, "currency");
    v.list_date = opt_string_at(j, "listDate");
    v.delist_date = opt_string_at(j, "delistDate");
    v.shares_outstanding = decimal_at(j, "sharesOutstanding");
    v.leverage_factor = opt_decimal_at(j, "leverageFactor");
    if (j.contains("koreanMarketDetail") && !j.at("koreanMarketDetail").is_null()) {
        v.korean_market_detail = j.at("koreanMarketDetail").get<KrMarketDetail>();
    } else {
        v.korean_market_detail = std::nullopt;
    }
}

void from_json(const nlohmann::json& j, StockWarning& v) {
    if (j.contains("warningType")) v.warning_type = j.at("warningType").get<WarningType>();
    v.exchange = opt_string_at(j, "exchange");
    v.start_date = opt_string_at(j, "startDate");
    v.end_date = opt_string_at(j, "endDate");
}

}  // namespace toss
