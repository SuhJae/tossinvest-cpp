#pragma once
// MARKET GROUP. OHLCV candles + paging. Wire-exact reference: docs/spec/market.md.
#include <optional>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// Candle bar interval. Request-only; not JSON — emitted as a query value via as_wire().
enum class CandleInterval { OneMinute, OneDay };

constexpr std::string_view to_string(CandleInterval i) noexcept {
    return i == CandleInterval::OneMinute ? "1m" : "1d";
}

/// One OHLCV bar; `timestamp` is the bar open time.
struct Candle {
    DateTime timestamp;     // wire: timestamp (bar start)
    Decimal open_price;     // wire: openPrice
    Decimal high_price;     // wire: highPrice
    Decimal low_price;      // wire: lowPrice
    Decimal close_price;    // wire: closePrice
    Decimal volume;         // wire: volume
    Currency currency = Currency::Krw;  // wire: currency
};

/// A page of candles; feed next_before back as the `before` cursor for older bars.
struct CandlePageResponse {
    std::vector<Candle> candles;          // wire: candles (descending in time, up to 200)
    std::optional<DateTime> next_before;  // wire: nextBefore (null/absent on last page)
};

void from_json(const nlohmann::json& j, Candle& v);
void from_json(const nlohmann::json& j, CandlePageResponse& v);

}  // namespace toss
