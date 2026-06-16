#pragma once
// MARKET GROUP. FX + market calendars. Wire-exact reference: docs/spec/market.md.
#include <optional>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// Open enum: FX rate change direction. Wire UP/EQUAL/DOWN.
struct RateChangeType {
    std::string wire;
};

/// KRW<->USD reference FX rate with a validity window. All fields required.
struct ExchangeRateResponse {
    Currency base_currency = Currency::Krw;   // wire: baseCurrency
    Currency quote_currency = Currency::Usd;  // wire: quoteCurrency
    Decimal rate;            // wire: rate (buy rate)
    Decimal mid_rate;        // wire: midRate
    Decimal basis_point;     // wire: basisPoint (may be negative)
    RateChangeType rate_change_type;  // wire: rateChangeType
    DateTime valid_from;     // wire: validFrom
    DateTime valid_until;    // wire: validUntil
};

// ── KR calendar ──

/// One trading session (KR pre-market): single-price auction may be absent.
struct PreMarketSession {
    DateTime start_time;                                    // wire: startTime
    std::optional<DateTime> single_price_auction_start_time;  // wire: singlePriceAuctionStartTime
    DateTime end_time;                                      // wire: endTime
};

struct RegularMarketSession {
    DateTime start_time;                                    // wire: startTime
    std::optional<DateTime> single_price_auction_start_time;  // wire: singlePriceAuctionStartTime
    DateTime end_time;                                      // wire: endTime
};

struct AfterMarketSession {
    DateTime start_time;                                  // wire: startTime
    std::optional<DateTime> single_price_auction_end_time;  // wire: singlePriceAuctionEndTime
    DateTime end_time;                                    // wire: endTime
};

/// KR integrated trading hours; each session independently nullable.
struct IntegratedHour {
    std::optional<PreMarketSession> pre_market;          // wire: preMarket
    std::optional<RegularMarketSession> regular_market;  // wire: regularMarket
    std::optional<AfterMarketSession> after_market;      // wire: afterMarket
};

/// One KR market day. NOTE: this struct has NO camelCase rename (lowercase fields).
struct KrMarketDay {
    std::string date;                       // wire: date (YYYY-MM-DD)
    std::optional<IntegratedHour> integrated;  // wire: integrated (null/absent on full holiday)
};

struct KrMarketCalendarResponse {
    KrMarketDay today;                  // wire: today
    KrMarketDay previous_business_day;  // wire: previousBusinessDay
    KrMarketDay next_business_day;      // wire: nextBusinessDay
};

// ── US calendar ──

/// One US session (day/pre/regular/after share this shape). Times KST, may cross midnight.
struct UsSession {
    DateTime start_time;  // wire: startTime
    DateTime end_time;    // wire: endTime (may be next KST day)
};

/// One US market day. All four sessions are None on a full holiday.
struct UsMarketDay {
    std::string date;                       // wire: date (YYYY-MM-DD, US-local day)
    std::optional<UsSession> day_market;      // wire: dayMarket
    std::optional<UsSession> pre_market;      // wire: preMarket
    std::optional<UsSession> regular_market;  // wire: regularMarket
    std::optional<UsSession> after_market;    // wire: afterMarket
};

struct UsMarketCalendarResponse {
    UsMarketDay today;                  // wire: today
    UsMarketDay previous_business_day;  // wire: previousBusinessDay
    UsMarketDay next_business_day;      // wire: nextBusinessDay
};

void from_json(const nlohmann::json& j, RateChangeType& v);
void from_json(const nlohmann::json& j, ExchangeRateResponse& v);
void from_json(const nlohmann::json& j, PreMarketSession& v);
void from_json(const nlohmann::json& j, RegularMarketSession& v);
void from_json(const nlohmann::json& j, AfterMarketSession& v);
void from_json(const nlohmann::json& j, IntegratedHour& v);
void from_json(const nlohmann::json& j, KrMarketDay& v);
void from_json(const nlohmann::json& j, KrMarketCalendarResponse& v);
void from_json(const nlohmann::json& j, UsSession& v);
void from_json(const nlohmann::json& j, UsMarketDay& v);
void from_json(const nlohmann::json& j, UsMarketCalendarResponse& v);

}  // namespace toss
