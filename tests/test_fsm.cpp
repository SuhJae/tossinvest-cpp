// Replay unit tests for the pure ProjectedState fold (libs/state).
//
// These program against the documented contract in docs/spec/fsm.md §1-§6 and the
// public headers in toss/state/{projected_state,view,event}.hpp. Each test folds a
// deterministic stream of observations/commands and asserts on the Deltas produced,
// the resulting OrderView/snapshot, and the generation counter. Mirrors the
// Catch2 style of tests/test_decimal.cpp.
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"
#include "toss/model/holdings.hpp"
#include "toss/model/market_data.hpp"
#include "toss/model/order.hpp"
#include "toss/state/event.hpp"
#include "toss/state/projected_state.hpp"
#include "toss/state/view.hpp"

using toss::Currency;
using toss::Decimal;
using toss::HoldingsOverview;
using toss::Order;
using toss::OrderStatus;
using toss::PriceResponse;
using toss::Side;
using toss::state::ClosedReason;
using toss::state::Delta;
using toss::state::Lifecycle;
using toss::state::OpKind;
using toss::state::OrderKey;
using toss::state::OrderView;
using toss::state::ProjectedState;

namespace {

// Build an Order directly per the model types (no JSON round-trip). `filled` is the
// exact execution.filled_quantity string; fills are read from execution, never
// inferred from status (fsm.md §5).
Order make_order(std::string id, std::string status, std::string qty, std::string filled,
                 Side side = Side::Buy, std::string symbol = "005930") {
    Order o;
    o.order_id = std::move(id);
    o.symbol = std::move(symbol);
    o.side = side;
    o.status = OrderStatus{std::move(status)};
    o.quantity = *Decimal::parse(qty);
    o.execution.filled_quantity = *Decimal::parse(filled);
    o.currency = Currency::Krw;
    return o;
}

PriceResponse make_price(std::string symbol, std::string last) {
    PriceResponse p;
    p.symbol = std::move(symbol);
    p.last_price = *Decimal::parse(last);
    p.currency = Currency::Krw;
    return p;
}

// Count Deltas of a given tag in a produced list.
int count(const std::vector<Delta>& ds, Delta::Tag tag) {
    int n = 0;
    for (const auto& d : ds) {
        if (d.tag == tag) ++n;
    }
    return n;
}

// First Delta of a given tag, or nullptr.
const Delta* find(const std::vector<Delta>& ds, Delta::Tag tag) {
    for (const auto& d : ds) {
        if (d.tag == tag) return &d;
    }
    return nullptr;
}

}  // namespace

// ── PENDING → PARTIAL_FILLED → FILLED lifecycle, with fill deltas ──────────────

TEST_CASE("PENDING observed then PARTIAL_FILLED then FILLED folds correctly", "[fsm]") {
    ProjectedState st;
    const std::string sid = "ord-1";
    const OrderKey skey = OrderKey::from_server(sid);

    // First sighting: PENDING, no fills. Always emits at least OrderUpserted (fsm.md §2).
    auto d0 = st.observe_order(make_order(sid, "PENDING", "10", "0"));
    REQUIRE(count(d0, Delta::Tag::OrderUpserted) == 1);
    CHECK(count(d0, Delta::Tag::FillAdded) == 0);
    CHECK(count(d0, Delta::Tag::OrderClosed) == 0);
    CHECK(st.generation == 1);

    const OrderView& v0 = st.orders.at(skey.str());
    CHECK(v0.lifecycle.tag == Lifecycle::Tag::Working);
    CHECK(v0.is_working());
    CHECK_FALSE(v0.is_terminal());
    CHECK_FALSE(v0.has_fills());
    CHECK(v0.server_id.has_value());
    CHECK(*v0.server_id == sid);

    // Partial fill 0 → 4: status changes to PARTIAL_FILLED, so FillAdded + OrderUpserted.
    auto d1 = st.observe_order(make_order(sid, "PARTIAL_FILLED", "10", "4"));
    REQUIRE(count(d1, Delta::Tag::FillAdded) == 1);
    CHECK(count(d1, Delta::Tag::OrderUpserted) == 1);  // status changed PENDING→PARTIAL_FILLED
    CHECK(count(d1, Delta::Tag::OrderClosed) == 0);
    const Delta* fill1 = find(d1, Delta::Tag::FillAdded);
    REQUIRE(fill1 != nullptr);
    CHECK(fill1->key == skey);
    CHECK(fill1->delta == "4");       // new − prev = 4 − 0
    CHECK(fill1->cumulative == "4");  // new
    CHECK(st.generation == 2);

    const OrderView& v1 = st.orders.at(skey.str());
    CHECK(v1.lifecycle.tag == Lifecycle::Tag::Working);
    CHECK(v1.has_fills());
    CHECK_FALSE(v1.is_terminal());

    // Full fill 4 → 10 with terminal FILLED: FillAdded, then OrderUpserted, then OrderClosed.
    auto d2 = st.observe_order(make_order(sid, "FILLED", "10", "10"));
    REQUIRE(count(d2, Delta::Tag::FillAdded) == 1);
    REQUIRE(count(d2, Delta::Tag::OrderClosed) == 1);
    const Delta* fill2 = find(d2, Delta::Tag::FillAdded);
    REQUIRE(fill2 != nullptr);
    CHECK(fill2->delta == "6");        // 10 − 4
    CHECK(fill2->cumulative == "10");  // new
    const Delta* closed = find(d2, Delta::Tag::OrderClosed);
    REQUIRE(closed != nullptr);
    CHECK(closed->key == skey);
    CHECK(closed->status.wire == "FILLED");
    CHECK(st.generation == 3);

    const OrderView& v2 = st.orders.at(skey.str());
    CHECK(v2.lifecycle.tag == Lifecycle::Tag::Closed);
    CHECK(v2.lifecycle.reason == ClosedReason::Filled);
    CHECK(v2.is_terminal());
    CHECK_FALSE(v2.is_working());
    CHECK(st.closed_reason_of(skey) == ClosedReason::Filled);

    // A working, non-optimistic, server-keyed order leaves the set once terminal.
    CHECK(st.open_server_ids().count(sid) == 0);
}

// ── Optimistic submit → confirm re-keys Local→Server ──────────────────────────

TEST_CASE("submit_optimistic then confirm re-keys Local to Server", "[fsm]") {
    ProjectedState st;
    const std::uint64_t local = 7;
    const OrderKey lkey = OrderKey::from_local(local);

    auto sub = st.submit_optimistic(local, make_order("", "PENDING", "5", "0"));
    REQUIRE(count(sub, Delta::Tag::OrderSubmitted) == 1);
    const Delta* sdelta = find(sub, Delta::Tag::OrderSubmitted);
    REQUIRE(sdelta != nullptr);
    CHECK(sdelta->key == lkey);  // OrderSubmitted carries the Local key
    CHECK(st.generation == 1);

    const OrderView& opt = st.orders.at(lkey.str());
    CHECK(opt.optimistic);
    CHECK(opt.lifecycle.tag == Lifecycle::Tag::SubmittingPending);
    CHECK_FALSE(opt.server_id.has_value());
    // Optimistic rows are excluded from the open-id drop-detection set (fsm.md §3).
    CHECK(st.open_server_ids().empty());

    // Confirm: Local row moves to a Server key; OrderConfirmed carries the Server key.
    const std::string sid = "srv-99";
    const OrderKey skey = OrderKey::from_server(sid);
    auto conf = st.confirm(local, sid);
    REQUIRE(count(conf, Delta::Tag::OrderConfirmed) == 1);
    const Delta* cdelta = find(conf, Delta::Tag::OrderConfirmed);
    REQUIRE(cdelta != nullptr);
    CHECK(cdelta->key == skey);  // re-key encoded by the key being Server (fsm.md §4)
    CHECK(st.generation == 2);

    // The Local row is gone; the Server row exists, no longer optimistic.
    CHECK(st.orders.count(lkey.str()) == 0);
    const OrderView& srv = st.orders.at(skey.str());
    CHECK_FALSE(srv.optimistic);
    CHECK(srv.server_id.has_value());
    CHECK(*srv.server_id == sid);
    CHECK(srv.lifecycle.tag == Lifecycle::Tag::Working);  // recomputed with optimistic=false
    // Now non-terminal, non-optimistic, server-keyed → visible to drop detection.
    CHECK(st.open_server_ids().count(sid) == 1);

    // confirm with no matching local row is a no-op.
    auto noop = st.confirm(12345, "ghost");
    CHECK(noop.empty());
    CHECK(st.generation == 2);
}

// ── CANCELED terminal latch: late / duplicate observation emits no delta ──────

TEST_CASE("CANCELED latches; duplicate or late observation emits no further delta", "[fsm]") {
    ProjectedState st;
    const std::string sid = "ord-cxl";
    const OrderKey skey = OrderKey::from_server(sid);

    // First sighting already terminal: OrderUpserted + OrderClosed.
    auto d0 = st.observe_order(make_order(sid, "CANCELED", "8", "3"));
    REQUIRE(count(d0, Delta::Tag::OrderClosed) == 1);
    CHECK(count(d0, Delta::Tag::OrderUpserted) == 1);
    const Delta* closed = find(d0, Delta::Tag::OrderClosed);
    REQUIRE(closed != nullptr);
    CHECK(closed->status.wire == "CANCELED");
    CHECK(st.generation == 1);

    const OrderView& v = st.orders.at(skey.str());
    CHECK(v.lifecycle.tag == Lifecycle::Tag::Closed);
    CHECK(v.lifecycle.reason == ClosedReason::Canceled);
    CHECK(v.is_terminal());
    CHECK(v.has_fills());  // CANCELED retains its 3 partial fills (fills orthogonal to status)
    CHECK(st.closed_reason_of(skey) == ClosedReason::Canceled);

    const std::uint64_t gen_after_close = st.generation;

    // Duplicate of the exact same terminal order: monotone terminal latch → no deltas.
    auto dup = st.observe_order(make_order(sid, "CANCELED", "8", "3"));
    CHECK(dup.empty());
    CHECK(st.generation == gen_after_close);

    // Late, contradictory observation (a stale sweep showing it still working, or a
    // racing fill): a tracked terminal view latches and drops it → no deltas.
    auto late_working = st.observe_order(make_order(sid, "PARTIAL_FILLED", "8", "5"));
    CHECK(late_working.empty());
    auto late_filled = st.observe_order(make_order(sid, "FILLED", "8", "8"));
    CHECK(late_filled.empty());
    CHECK(st.generation == gen_after_close);

    // The latched view is unchanged: still CANCELED with its original fills.
    const OrderView& v2 = st.orders.at(skey.str());
    CHECK(v2.lifecycle.reason == ClosedReason::Canceled);
    CHECK(st.closed_reason_of(skey) == ClosedReason::Canceled);
}

// ── No-op: a tracked non-terminal observation that changes nothing observable ──

TEST_CASE("Unchanged non-terminal observation emits no delta", "[fsm]") {
    ProjectedState st;
    const std::string sid = "ord-quiet";

    auto first = st.observe_order(make_order(sid, "PENDING", "10", "0"));
    REQUIRE(count(first, Delta::Tag::OrderUpserted) == 1);
    CHECK(st.generation == 1);

    // Same status, same fills → no observable change → empty, no generation bump (fsm.md §2).
    auto again = st.observe_order(make_order(sid, "PENDING", "10", "0"));
    CHECK(again.empty());
    CHECK(st.generation == 1);
}

// ── Holdings + price ticks emit their deltas ──────────────────────────────────

TEST_CASE("update_holdings emits HoldingsUpdated and stores the overview", "[fsm]") {
    ProjectedState st;
    CHECK_FALSE(st.holdings.has_value());

    HoldingsOverview ov;  // empty portfolio is a valid overview (items == [])
    auto d = st.update_holdings(ov);
    REQUIRE(count(d, Delta::Tag::HoldingsUpdated) == 1);
    CHECK(st.generation == 1);
    CHECK(st.holdings.has_value());
}

TEST_CASE("price_tick emits PriceUpdated carrying the symbol", "[fsm]") {
    ProjectedState st;
    auto d = st.price_tick(make_price("005930", "71500"));
    REQUIRE(count(d, Delta::Tag::PriceUpdated) == 1);
    const Delta* pd = find(d, Delta::Tag::PriceUpdated);
    REQUIRE(pd != nullptr);
    CHECK(pd->symbol == "005930");
    CHECK(st.generation == 1);

    REQUIRE(st.prices.count("005930") == 1);
    CHECK(st.prices.at("005930").last_price == *Decimal::parse("71500"));
}

// ── stop() is emitted once and is idempotent ──────────────────────────────────

TEST_CASE("stop emits Stopped once and is idempotent", "[fsm]") {
    ProjectedState st;
    auto first = st.stop();
    REQUIRE(count(first, Delta::Tag::Stopped) == 1);
    CHECK(st.stopped);
    CHECK(st.generation == 1);

    auto second = st.stop();
    CHECK(second.empty());
    CHECK(st.stopped);
    CHECK(st.generation == 1);
}

// ── Lifecycle classification for representative statuses (fsm.md §1) ───────────

TEST_CASE("lifecycle_for maps representative statuses", "[fsm]") {
    using toss::state::lifecycle_for;

    // optimistic always wins.
    CHECK(lifecycle_for(OrderStatus{"PENDING"}, /*optimistic=*/true).tag ==
          Lifecycle::Tag::SubmittingPending);

    CHECK(lifecycle_for(OrderStatus{"PENDING"}, false).tag == Lifecycle::Tag::Working);
    CHECK(lifecycle_for(OrderStatus{"PARTIAL_FILLED"}, false).tag == Lifecycle::Tag::Working);

    auto cxl = lifecycle_for(OrderStatus{"PENDING_CANCEL"}, false);
    CHECK(cxl.tag == Lifecycle::Tag::Closing);
    CHECK(cxl.op == OpKind::Cancel);

    auto rep = lifecycle_for(OrderStatus{"PENDING_REPLACE"}, false);
    CHECK(rep.tag == Lifecycle::Tag::Closing);
    CHECK(rep.op == OpKind::Modify);

    CHECK(lifecycle_for(OrderStatus{"FILLED"}, false).reason == ClosedReason::Filled);
    CHECK(lifecycle_for(OrderStatus{"CANCELED"}, false).reason == ClosedReason::Canceled);
    CHECK(lifecycle_for(OrderStatus{"REJECTED"}, false).reason == ClosedReason::Rejected);
    CHECK(lifecycle_for(OrderStatus{"REPLACED"}, false).reason == ClosedReason::Replaced);
    CHECK(lifecycle_for(OrderStatus{"CANCEL_REJECTED"}, false).reason ==
          ClosedReason::OperationRejected);
    CHECK(lifecycle_for(OrderStatus{"REPLACE_REJECTED"}, false).reason ==
          ClosedReason::OperationRejected);

    for (const char* s : {"FILLED", "CANCELED", "REJECTED", "REPLACED", "CANCEL_REJECTED",
                          "REPLACE_REJECTED"}) {
        CHECK(lifecycle_for(OrderStatus{s}, false).tag == Lifecycle::Tag::Closed);
    }

    // Unknown wire status is preserved verbatim and kept polled.
    auto unk = lifecycle_for(OrderStatus{"WEIRD_NEW_STATUS"}, false);
    CHECK(unk.tag == Lifecycle::Tag::UnknownStatus);
}

TEST_CASE("OrderView is_working / is_terminal / has_fills for representative statuses",
          "[fsm]") {
    // Working: PENDING with no fills.
    {
        ProjectedState st;
        st.observe_order(make_order("w", "PENDING", "10", "0"));
        const OrderView& v = st.orders.at(OrderKey::from_server("w").str());
        CHECK(v.is_working());
        CHECK_FALSE(v.is_terminal());
        CHECK_FALSE(v.has_fills());
    }
    // Working + fills: PARTIAL_FILLED.
    {
        ProjectedState st;
        st.observe_order(make_order("p", "PARTIAL_FILLED", "10", "3"));
        const OrderView& v = st.orders.at(OrderKey::from_server("p").str());
        CHECK(v.is_working());
        CHECK_FALSE(v.is_terminal());
        CHECK(v.has_fills());
    }
    // Closing: PENDING_CANCEL is working (server may still transition) but not terminal.
    {
        ProjectedState st;
        st.observe_order(make_order("c", "PENDING_CANCEL", "10", "2"));
        const OrderView& v = st.orders.at(OrderKey::from_server("c").str());
        CHECK(v.lifecycle.tag == Lifecycle::Tag::Closing);
        CHECK(v.is_working());
        CHECK_FALSE(v.is_terminal());
        CHECK(v.has_fills());
    }
    // Terminal: FILLED is terminal, not working.
    {
        ProjectedState st;
        st.observe_order(make_order("f", "FILLED", "10", "10"));
        const OrderView& v = st.orders.at(OrderKey::from_server("f").str());
        CHECK(v.is_terminal());
        CHECK_FALSE(v.is_working());
        CHECK(v.has_fills());
    }
    // Terminal with no fills: REJECTED at entry.
    {
        ProjectedState st;
        st.observe_order(make_order("r", "REJECTED", "10", "0"));
        const OrderView& v = st.orders.at(OrderKey::from_server("r").str());
        CHECK(v.is_terminal());
        CHECK_FALSE(v.is_working());
        CHECK_FALSE(v.has_fills());
    }
}
