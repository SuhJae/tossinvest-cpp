#include "toss/model/market_info.hpp"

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

Currency currency_at(const nlohmann::json& j, const char* key, Currency fallback) {
    if (!j.contains(key) || !j.at(key).is_string()) return fallback;
    return currency_from(j.at(key).get<std::string>());
}

DateTime datetime_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null() || !j.at(key).is_string()) return DateTime{};
    auto dt = DateTime::parse_iso8601(j.at(key).get<std::string>());
    return dt ? *dt : DateTime{};
}

std::optional<DateTime> opt_datetime_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null() || !j.at(key).is_string()) return std::nullopt;
    return DateTime::parse_iso8601(j.at(key).get<std::string>());
}

std::string string_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return std::string{};
    return j.at(key).get<std::string>();
}

}  // namespace

// Open enum: preserve the raw wire string verbatim (tolerate unknown values).
void from_json(const nlohmann::json& j, RateChangeType& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, ExchangeRateResponse& v) {
    v.base_currency = currency_at(j, "baseCurrency", Currency::Krw);
    v.quote_currency = currency_at(j, "quoteCurrency", Currency::Usd);
    v.rate = decimal_at(j, "rate");
    v.mid_rate = decimal_at(j, "midRate");
    v.basis_point = decimal_at(j, "basisPoint");
    if (j.contains("rateChangeType")) v.rate_change_type = j.at("rateChangeType").get<RateChangeType>();
    v.valid_from = datetime_at(j, "validFrom");
    v.valid_until = datetime_at(j, "validUntil");
}

void from_json(const nlohmann::json& j, PreMarketSession& v) {
    v.start_time = datetime_at(j, "startTime");
    v.single_price_auction_start_time = opt_datetime_at(j, "singlePriceAuctionStartTime");
    v.end_time = datetime_at(j, "endTime");
}

void from_json(const nlohmann::json& j, RegularMarketSession& v) {
    v.start_time = datetime_at(j, "startTime");
    v.single_price_auction_start_time = opt_datetime_at(j, "singlePriceAuctionStartTime");
    v.end_time = datetime_at(j, "endTime");
}

void from_json(const nlohmann::json& j, AfterMarketSession& v) {
    v.start_time = datetime_at(j, "startTime");
    v.single_price_auction_end_time = opt_datetime_at(j, "singlePriceAuctionEndTime");
    v.end_time = datetime_at(j, "endTime");
}

void from_json(const nlohmann::json& j, IntegratedHour& v) {
    if (j.contains("preMarket") && !j.at("preMarket").is_null()) {
        v.pre_market = j.at("preMarket").get<PreMarketSession>();
    } else {
        v.pre_market = std::nullopt;
    }
    if (j.contains("regularMarket") && !j.at("regularMarket").is_null()) {
        v.regular_market = j.at("regularMarket").get<RegularMarketSession>();
    } else {
        v.regular_market = std::nullopt;
    }
    if (j.contains("afterMarket") && !j.at("afterMarket").is_null()) {
        v.after_market = j.at("afterMarket").get<AfterMarketSession>();
    } else {
        v.after_market = std::nullopt;
    }
}

void from_json(const nlohmann::json& j, KrMarketDay& v) {
    v.date = string_at(j, "date");
    if (j.contains("integrated") && !j.at("integrated").is_null()) {
        v.integrated = j.at("integrated").get<IntegratedHour>();
    } else {
        v.integrated = std::nullopt;
    }
}

void from_json(const nlohmann::json& j, KrMarketCalendarResponse& v) {
    if (j.contains("today")) v.today = j.at("today").get<KrMarketDay>();
    if (j.contains("previousBusinessDay"))
        v.previous_business_day = j.at("previousBusinessDay").get<KrMarketDay>();
    if (j.contains("nextBusinessDay"))
        v.next_business_day = j.at("nextBusinessDay").get<KrMarketDay>();
}

void from_json(const nlohmann::json& j, UsSession& v) {
    v.start_time = datetime_at(j, "startTime");
    v.end_time = datetime_at(j, "endTime");
}

void from_json(const nlohmann::json& j, UsMarketDay& v) {
    v.date = string_at(j, "date");
    if (j.contains("dayMarket") && !j.at("dayMarket").is_null()) {
        v.day_market = j.at("dayMarket").get<UsSession>();
    } else {
        v.day_market = std::nullopt;
    }
    if (j.contains("preMarket") && !j.at("preMarket").is_null()) {
        v.pre_market = j.at("preMarket").get<UsSession>();
    } else {
        v.pre_market = std::nullopt;
    }
    if (j.contains("regularMarket") && !j.at("regularMarket").is_null()) {
        v.regular_market = j.at("regularMarket").get<UsSession>();
    } else {
        v.regular_market = std::nullopt;
    }
    if (j.contains("afterMarket") && !j.at("afterMarket").is_null()) {
        v.after_market = j.at("afterMarket").get<UsSession>();
    } else {
        v.after_market = std::nullopt;
    }
}

void from_json(const nlohmann::json& j, UsMarketCalendarResponse& v) {
    if (j.contains("today")) v.today = j.at("today").get<UsMarketDay>();
    if (j.contains("previousBusinessDay"))
        v.previous_business_day = j.at("previousBusinessDay").get<UsMarketDay>();
    if (j.contains("nextBusinessDay"))
        v.next_business_day = j.at("nextBusinessDay").get<UsMarketDay>();
}

}  // namespace toss
