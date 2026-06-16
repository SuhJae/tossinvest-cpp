#pragma once
// toss::state — the bundled per-frame Snapshot the UI reads (docs/spec/reconciler.md §3).
//
// snapshot() returns one immutable Snapshot the UI reads each frame: the portfolio
// projection (orders/holdings/prices), the market view for the selected symbol
// (watchlist, book, tape, chart), plus connection/status. Published wait-free via
// std::atomic<std::shared_ptr<const Snapshot>>; immutable once published.
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "toss/model/candle.hpp"        // Candle
#include "toss/model/decimal.hpp"       // Decimal
#include "toss/model/enums.hpp"         // Currency
#include "toss/model/market_data.hpp"   // OrderbookResponse, Trade
#include "toss/state/projected_state.hpp"

namespace toss::state {

/// One watchlist row: symbol, last and session-open price, and the row's currency.
/// `open` is the first observed last-price of the session (the reference for the
/// day-change). `open_seeded` distinguishes "not yet seeded" from a legitimate
/// price of exactly 0, so a real 0 last-price is never mistaken for unseeded.
struct WatchRow {
    std::string symbol;
    Decimal last;
    Decimal open;
    Currency currency = Currency::Krw;
    bool open_seeded = false;
};

/// The market-data view for the currently selected symbol plus the watchlist.
struct MarketView {
    std::vector<WatchRow> watch;            // the watchlist
    std::string selected_symbol;            // currently focused symbol
    std::optional<OrderbookResponse> book;  // bid/ask book for the selection
    std::deque<Trade> trades;               // time & sales tape (newest pushed front)
    std::vector<Candle> chart;              // OHLCV bars for the selection
};

/// The bundled immutable per-frame snapshot. `generation` mirrors
/// ProjectedState::generation (== Store sequence). `connected`/`status` describe the
/// reconciler's link health.
struct Snapshot {
    ProjectedState portfolio;
    MarketView market;
    bool connected = false;
    std::string status;
    std::uint64_t generation = 0;
};

}  // namespace toss::state
