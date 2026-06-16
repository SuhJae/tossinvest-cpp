// MARKET GROUP. TossClient market-data extras / reference-data endpoints.
// Wire query keys per docs/spec/market.md §4.
#include "client_impl.hpp"

namespace toss {

using detail::decode;
using detail::join_csv;

Result<PriceLimitResponse> TossClient::price_limits(const std::string& symbol) {
    return decode<PriceLimitResponse>(
        impl_->get_result("/api/v1/price-limits", cpr::Parameters{{"symbol", symbol}}),
        "price_limits");
}

Result<CandlePageResponse> TossClient::candles(const std::string& symbol, CandleInterval interval,
                                               std::optional<int> count,
                                               std::optional<std::string> before) {
    cpr::Parameters params{{"symbol", symbol},
                           {"interval", std::string(to_string(interval))}};
    if (count) params.Add({"count", std::to_string(*count)});
    if (before) params.Add({"before", *before});
    return decode<CandlePageResponse>(impl_->get_result("/api/v1/candles", params), "candles");
}

Result<std::vector<StockInfo>> TossClient::stocks(const std::vector<std::string>& symbols) {
    return decode<std::vector<StockInfo>>(
        impl_->get_result("/api/v1/stocks", cpr::Parameters{{"symbols", join_csv(symbols)}}),
        "stocks");
}

Result<std::vector<StockWarning>> TossClient::stock_warnings(const std::string& symbol) {
    return decode<std::vector<StockWarning>>(
        impl_->get_result("/api/v1/stocks/" + symbol + "/warnings", cpr::Parameters{}),
        "stock_warnings");
}

Result<ExchangeRateResponse> TossClient::exchange_rate(Currency base_currency,
                                                       Currency quote_currency,
                                                       std::optional<std::string> date_time) {
    cpr::Parameters params{{"baseCurrency", std::string(to_string(base_currency))},
                           {"quoteCurrency", std::string(to_string(quote_currency))}};
    if (date_time) params.Add({"dateTime", *date_time});
    return decode<ExchangeRateResponse>(impl_->get_result("/api/v1/exchange-rate", params),
                                        "exchange_rate");
}

Result<KrMarketCalendarResponse> TossClient::kr_market_calendar(std::optional<std::string> date) {
    cpr::Parameters params{};
    if (date) params.Add({"date", *date});
    return decode<KrMarketCalendarResponse>(
        impl_->get_result("/api/v1/market-calendar/KR", params), "kr_market_calendar");
}

Result<UsMarketCalendarResponse> TossClient::us_market_calendar(std::optional<std::string> date) {
    cpr::Parameters params{};
    if (date) params.Add({"date", *date});
    return decode<UsMarketCalendarResponse>(
        impl_->get_result("/api/v1/market-calendar/US", params), "us_market_calendar");
}

}  // namespace toss
