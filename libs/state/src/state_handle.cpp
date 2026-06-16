// toss::state — StateHandle reconciler (docs/spec/reconciler.md §1-11, docs/CONTRACT-state.md).
//
// Threading / ownership model (single-writer, publish-before-notify):
//
//   * Impl owns the moved-in TossClient (so the borrowed AccountClient's parent
//     always outlives every call), the account-scoped AccountClient, account_seq,
//     the watch_symbols set, the published Snapshot, the command queue, the
//     drained-delta buffer, and the one reconciler std::jthread.
//   * EXACTLY ONE writer: only the reconciler thread mutates `write_`
//     (the private mutable Projected/Market/Snapshot working copies) and calls
//     `publish()`. UI threads only enqueue Commands and `load()` the snapshot.
//   * READ PATH IS WAIT-FREE: snapshot() is one atomic acquire-load of a
//     shared_ptr<const Snapshot> + a refcount bump. No lock on the read path.
//   * PUBLISH BEFORE NOTIFY: publish() bumps generation, atomically stores the new
//     immutable Snapshot (release), THEN appends the produced deltas to the drain
//     buffer. A delta consumer that lags just re-pulls snapshot() and is exactly
//     consistent (generation == sequence).
//   * Network I/O is inline on the reconciler thread. Because AccountClient is
//     blocking, a slow sweep can only delay the next command drain, never a UI
//     thread. cv.wait_until is interruptible so a fresh urgent command (submit /
//     cancel / refresh / select) wakes the thread immediately.
//
// submit/cancel flow:
//   submit_order(req) → enqueue Command{Submit, local_id, req}. On drain the
//     reconciler: (1) apply(submit_optimistic) inserts a Local provisional row NOW
//     (publish → UI sees a spinner); (2) inline account.create_order(req); on
//     success apply(confirm) rekeys Local→Server (post-mutation auto-kick re-polls),
//     on failure apply(submit_failed)→SubmitRejected. A create is never auto-retried.
//   cancel_order(id) → enqueue Command{Cancel, server_id}. On drain: (1)
//     apply(op_submitted{Cancel}) optimistic Closing spinner (publish); (2) inline
//     account.cancel_order(id); (3) immediately account.get_order(id) and fold it
//     (post-mutation auto-kick) so PENDING_CANCEL→CANCELED/revert lands at once.
#include "toss/state/state_handle.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace toss::state {

namespace {

using clock = std::chrono::steady_clock;

// Build an optimistic intent Order from a create request so the fold's
// submit_optimistic(local_id, const Order&) can mint a provisional Local row that
// renders identically to a confirmed one (symbol/side/qty/price). The status is the
// store-side "submitting" marker; the fold marks the row optimistic regardless.
Order intent_from_request(const OrderCreateRequest& req) {
    Order o;
    o.status = OrderStatus{"PENDING"};  // provisional; optimistic flag drives Lifecycle
    std::visit(
        [&](const auto& v) {
            o.symbol = v.symbol;
            o.side = v.side;
            o.order_type = v.order_type;
            o.currency = Currency::Krw;
            if constexpr (std::is_same_v<std::decay_t<decltype(v)>, OrderCreateQuantityBased>) {
                o.quantity = v.quantity;
                o.price = v.price;
            } else {
                o.order_amount = v.order_amount;
            }
        },
        req);
    return o;
}

}  // namespace

struct StateHandle::Impl {
    // ── ownership: the moved-in client outlives the borrowed AccountClient ──
    TossClient client;
    AccountClient account;
    std::int64_t account_seq = 0;
    std::vector<std::string> watch_symbols;
    SchedulerConfig cfg;

    // ── published immutable snapshot (the ArcSwap analog, reconciler.md §2) ──
    // Wait-free read: snapshot() does an atomic acquire-load + refcount bump.
    // Reconciler thread is the SOLE writer (release-store in publish()).
    //
    // NOTE: this toolchain's libc++ does not yet provide the C++20
    // std::atomic<std::shared_ptr<T>> specialization (it requires a trivially
    // copyable T). We hold a plain shared_ptr and use the free-function atomic
    // shared_ptr operations (std::atomic_load_explicit/atomic_store_explicit),
    // which are the lock-free ArcSwap analog and keep the read path wait-free.
    std::shared_ptr<const Snapshot> published{std::make_shared<const Snapshot>()};

    // ── command queue (MPSC: many UI producers, one reconciler consumer) ──
    struct Command {
        enum class Tag {
            Submit,
            Cancel,
            SelectSymbol,
            Refresh,
            Wake,
        } tag = Tag::Wake;
        std::uint64_t local_id = 0;            // Submit
        OrderCreateRequest req;                // Submit
        std::string arg;                       // Cancel: server_id / SelectSymbol: symbol
    };
    std::mutex cmd_mu;
    std::condition_variable cmd_cv;
    std::deque<Command> commands;

    // ── drained-delta buffer (reconciler appends, UI drains FIFO) ──
    std::mutex delta_mu;
    std::deque<Delta> deltas;

    // ── reconciler-thread-private working copies (the single writer's state) ──
    ProjectedState write_;
    MarketView market_;
    std::string selected_;
    bool connected_ = false;
    std::string status_;
    std::uint64_t sequence_ = 0;
    // Cross-resource invalidation: a fill/close marks holdings dirty; the next tick
    // refetches once. We always have an implicit holdings lease here (single account).
    bool holdings_dirty_ = true;

    std::uint64_t next_local_id_ = 1;

    // The single reconciler thread — declared LAST so jthread::~jthread (request_stop
    // + join) runs first on destruction, before the queues/client it touches die.
    std::jthread reconciler;

    Impl(TossClient&& c, std::int64_t seq, std::vector<std::string> syms, SchedulerConfig sc)
        : client(std::move(c)),
          account(client.account(seq)),
          account_seq(seq),
          watch_symbols(std::move(syms)),
          cfg(sc) {
        if (!watch_symbols.empty()) selected_ = watch_symbols.front();
        market_.selected_symbol = selected_;
        market_.watch.reserve(watch_symbols.size());
        for (auto& s : watch_symbols) market_.watch.push_back(WatchRow{s, Decimal{}, Decimal{}, Currency::Krw});
        reconciler = std::jthread([this](std::stop_token st) { run(st); });
    }

    // ── wait-free read ──
    std::shared_ptr<const Snapshot> snapshot() const {
        return std::atomic_load_explicit(&published, std::memory_order_acquire);
    }

    // ── producers: enqueue + wake (UI threads) ──
    void enqueue(Command cmd) {
        {
            std::scoped_lock lk(cmd_mu);
            commands.push_back(std::move(cmd));
        }
        cmd_cv.notify_one();
    }

    std::uint64_t mint_local_id() {
        std::scoped_lock lk(cmd_mu);
        return next_local_id_++;
    }

    // ── publish-before-notify (reconciler thread ONLY) ──
    // Folds `deltas` into the working copy already done by caller; here we bump
    // generation, assemble the immutable Snapshot, store it (release) FIRST, then
    // append the deltas to the drain buffer. No-op fold (empty deltas) still allows
    // a forced republish (e.g. connection/status change) when force == true.
    void publish(const std::vector<Delta>& produced, bool force) {
        if (produced.empty() && !force) return;
        ++sequence_;
        write_.generation = sequence_;
        auto snap = std::make_shared<Snapshot>();
        snap->portfolio = write_;          // copy of the projection
        snap->market = market_;            // copy of the market view
        snap->connected = connected_;
        snap->status = status_;
        snap->generation = sequence_;
        // 1. PUBLISH the snapshot FIRST (release) — wait-free readers see it now.
        std::shared_ptr<const Snapshot> immutable = std::move(snap);
        std::atomic_store_explicit(&published, std::move(immutable), std::memory_order_release);
        // 2. THEN notify: append facts to the drain buffer.
        if (!produced.empty()) {
            std::scoped_lock lk(delta_mu);
            for (auto& d : produced) deltas.push_back(d);
        }
    }

    // Apply a pure fold on the private write copy and publish the deltas it produced.
    template <class Fold>
    std::vector<Delta> apply(Fold&& fold) {
        std::vector<Delta> produced = fold(write_);
        // Cross-resource invalidation: a fill or close staled holdings.
        for (const auto& d : produced) {
            if (d.tag == Delta::Tag::FillAdded || d.tag == Delta::Tag::OrderClosed)
                holdings_dirty_ = true;
        }
        publish(produced, /*force=*/false);
        return produced;
    }

    // ── drain all pending commands at the top of a loop turn ──
    void drain_commands(const std::stop_token& st) {
        std::deque<Command> batch;
        {
            std::scoped_lock lk(cmd_mu);
            batch.swap(commands);
        }
        for (auto& cmd : batch) {
            if (st.stop_requested()) return;
            switch (cmd.tag) {
                case Command::Tag::Submit:
                    do_submit(cmd.local_id, cmd.req);
                    break;
                case Command::Tag::Cancel:
                    do_cancel(cmd.arg);
                    break;
                case Command::Tag::SelectSymbol:
                    do_select(cmd.arg);
                    break;
                case Command::Tag::Refresh:
                case Command::Tag::Wake:
                    break;  // edge-triggers an immediate poll below; no extra work
            }
        }
    }

    // Submit: optimistic Local row NOW, then inline create_order → confirm / fail.
    void do_submit(std::uint64_t local_id, const OrderCreateRequest& req) {
        Order intent = intent_from_request(req);
        apply([&](ProjectedState& s) { return s.submit_optimistic(local_id, intent); });

        Result<OrderResponse> resp = account.create_order(req);
        if (resp) {
            apply([&](ProjectedState& s) { return s.confirm(local_id, resp->order_id); });
            // Post-mutation auto-kick: re-poll the just-created order to latch its
            // server-side status immediately rather than waiting for the next sweep.
            if (auto fresh = account.get_order(resp->order_id))
                apply([&](ProjectedState& s) { return s.observe_order(*fresh); });
        } else {
            // A create without clientOrderId is non-idempotent → NEVER auto-retried;
            // surface the failure for the user to decide (SubmitRejected).
            apply([&](ProjectedState& s) {
                return s.submit_failed(OrderKey::from_local(local_id), resp.error().message);
            });
        }
    }

    // Cancel: optimistic Closing spinner, inline cancel_order, then auto-kick get_order.
    void do_cancel(const std::string& server_id) {
        apply([&](ProjectedState& s) { return s.op_submitted(server_id, OpKind::Cancel); });

        Result<OrderOperationResponse> resp = account.cancel_order(server_id);
        // Mirror runtime.rs: re-fetch and fold ONLY when the cancel HTTP call
        // succeeded (the server accepted the op and is the authority on the
        // resulting PENDING_CANCEL→CANCELED / fill-wins-race / revert; the monotone
        // terminal latch makes it order-independent).
        if (resp) {
            if (auto fresh = account.get_order(server_id))
                apply([&](ProjectedState& s) { return s.observe_order(*fresh); });
            return;
        }
        // Transient cancel failure (rate-limit / network): the op never reached the
        // server, so the optimistic Closing{Cancel} spinner is bogus. Don't kick a
        // get_order (the unchanged still-PENDING order would produce no delta and
        // leave the spinner stuck). Instead force-reabsorb the last-known wire view
        // to recompute its lifecycle back to Working, clearing the sticky Closing.
        // The next OPEN sweep re-confirms; a real cancel can be retried by the user.
        revert_optimistic_op(server_id);
    }

    // Clear an optimistic Closing op that never landed on the server. Reabsorbs the
    // row's own last-known wire status so lifecycle_for recomputes (PENDING/
    // PARTIAL_FILLED → Working), bumps revision, and republishes. No-op if the order
    // is unknown or already terminal (the latch owns terminal rows).
    void revert_optimistic_op(const std::string& server_id) {
        auto it = write_.orders.find(OrderKey::from_server(server_id).str());
        if (it == write_.orders.end()) return;
        OrderView& view = it->second;
        if (view.is_terminal() || view.lifecycle.tag != Lifecycle::Tag::Closing) return;
        // The wire status is unchanged from the pre-op view (the op never landed), so
        // observe_order would no-op on equality. Recompute the lifecycle directly off
        // the row's own status (PENDING/PARTIAL_FILLED → Working) without a network
        // call, bump the revision, and republish via the single-writer publish path
        // (which bumps generation == sequence for the non-empty delta list).
        view.lifecycle = lifecycle_for(view.status, /*optimistic=*/false);
        view.revision += 1;
        Delta d;
        d.tag = Delta::Tag::OrderUpserted;
        d.key = view.key;
        publish(std::vector<Delta>{d}, /*force=*/false);
    }

    // Select: change the focused symbol; the next tick polls its book/tape/chart.
    void do_select(const std::string& symbol) {
        if (symbol == selected_) return;
        selected_ = symbol;
        market_.selected_symbol = symbol;
        market_.book.reset();
        market_.trades.clear();
        market_.chart.clear();
        // Ensure the selection is in the watch set so it is price-polled too.
        if (std::find(watch_symbols.begin(), watch_symbols.end(), symbol) == watch_symbols.end() &&
            !symbol.empty()) {
            watch_symbols.push_back(symbol);
            market_.watch.push_back(WatchRow{symbol, Decimal{}, Decimal{}, Currency::Krw});
        }
        publish({}, /*force=*/true);  // selection change is a UI-visible republish
    }

    // ── the OPEN sweep + drop-detection (reconciler.md §5) ──
    // The OPEN sweep is the SOLE authority for "is open"; drop-from-sweep is the ONLY
    // terminal-fetch trigger. status=CLOSED is unsupported by the API.
    void sweep() {
        std::unordered_set<std::string> before = write_.open_server_ids();

        Result<PaginatedOrderResponse> page =
            account.orders(OrderListFilter::Open, std::nullopt, std::nullopt, std::nullopt);
        if (!page) {
            // Transient: leave state, retry next tick. Mark link unhealthy.
            set_connected(false, page.error().message);
            return;
        }
        set_connected(true, "ok");

        std::unordered_set<std::string> present;
        present.reserve(page->orders.size());
        for (const auto& o : page->orders) present.insert(o.order_id);

        // 1. Fold every still-open order (fills, op transitions, status changes).
        for (const auto& o : page->orders)
            apply([&](ProjectedState& s) { return s.observe_order(o); });

        // 2. Drop-detection: (before \ present) is the ONLY terminal-fetch trigger.
        for (const auto& id : before) {
            if (!present.contains(id)) {
                if (auto o = account.get_order(id))
                    apply([&](ProjectedState& s) { return s.observe_order(*o); });
                // If get_order fails, the monotone latch + last-seen guard make a
                // later retry safe — no spurious Closed.
            }
        }
    }

    // ── holdings poll (demand-gated, dirty-coalesced) ──
    void poll_holdings() {
        if (!holdings_dirty_) return;
        if (auto h = account.holdings()) {
            holdings_dirty_ = false;
            apply([&](ProjectedState& s) { return s.update_holdings(*h); });
        }
        // On failure leave the dirty flag set so the next tick retries once.
    }

    // ── prices poll for the watch set (demand-driven batch) ──
    void poll_prices() {
        if (watch_symbols.empty()) return;
        Result<std::vector<PriceResponse>> resp = client.prices(watch_symbols);
        if (!resp) return;
        for (const auto& pr : *resp) {
            apply([&](ProjectedState& s) { return s.price_tick(pr); });
            // Reflect into the watch row's `last` (session-open `open` seeded once).
            for (auto& row : market_.watch) {
                if (row.symbol == pr.symbol) {
                    row.last = pr.last_price;
                    row.currency = pr.currency;
                    if (!row.open_seeded) {  // session-open reference, seeded exactly once
                        row.open = pr.last_price;
                        row.open_seeded = true;
                    }
                }
            }
        }
        publish({}, /*force=*/true);  // watch rows changed → republish the market view
    }

    // ── selected-symbol market data (book + trades + daily candles) ──
    void poll_market() {
        if (selected_.empty()) return;
        bool changed = false;
        if (auto book = client.orderbook(selected_)) {
            market_.book = std::move(*book);
            changed = true;
        }
        if (auto trades = client.trades(selected_)) {
            // Tape newest-first.
            std::deque<Trade> tape;
            for (auto& t : *trades) tape.push_back(std::move(t));
            std::reverse(tape.begin(), tape.end());
            market_.trades = std::move(tape);
            changed = true;
        }
        if (auto candles = client.candles(selected_, CandleInterval::OneDay)) {
            // candles arrive descending in time; chart wants ascending (oldest first).
            std::vector<Candle> chart = std::move(candles->candles);
            std::reverse(chart.begin(), chart.end());
            market_.chart = std::move(chart);
            changed = true;
        }
        if (changed) publish({}, /*force=*/true);
    }

    void set_connected(bool ok, std::string status) {
        if (connected_ == ok && status_ == status) return;
        connected_ = ok;
        status_ = std::move(status);
        publish({}, /*force=*/true);
    }

    // ── adaptive cadence (reconciler.md §7) ──
    std::chrono::milliseconds compute_cadence() const {
        bool hot = false, working = false;
        for (const auto& [_, v] : write_.orders) {
            if (v.optimistic || v.lifecycle.tag == Lifecycle::Tag::Closing) {
                hot = true;
                break;
            }
            if (v.lifecycle.tag == Lifecycle::Tag::Working) working = true;
            if (v.status.wire == "PARTIAL_FILLED") {
                hot = true;
                break;
            }
        }
        std::uint32_t picked = hot ? cfg.in_flight_ms : working ? cfg.open_ms : cfg.idle_ms;
        auto interval = std::chrono::milliseconds(picked);

        // Rate-limiter floor clamp (reconciler.md §7): a sweep is one list call but
        // also spawns per-id drop fetches and shares the order-history budget with
        // cancel/get-order work, so reserve ~half the effective TPS for it. Never
        // demand faster than that bucket-feasible floor, nor faster than hard_min.
        double sweep_budget = std::max(cfg.eff_tps * 0.5, 0.1);
        auto min_interval = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<double>(1.0 / sweep_budget));
        auto floor = std::max(min_interval, std::chrono::milliseconds(cfg.hard_min_ms));
        return std::max(interval, floor);
    }

    // ── the reconciler loop (single writer) ──
    void run(std::stop_token st) {
        // Wake the condvar promptly on stop request.
        std::stop_callback wake(st, [this] { cmd_cv.notify_all(); });

        while (!st.stop_requested()) {
            // 1. drain commands (submit/cancel/select/refresh).
            drain_commands(st);
            if (st.stop_requested()) break;

            // 2. perform due work INLINE.
            sweep();             // OPEN sweep + drop-detection
            poll_holdings();     // demand-gated, dirty-coalesced
            poll_prices();       // watch-set batch
            poll_market();       // book + trades + daily candles for the selection

            if (st.stop_requested()) break;

            // 3. wait for the next deadline OR a fresh command OR stop.
            auto interval = compute_cadence();
            auto deadline = clock::now() + interval;
            std::unique_lock lk(cmd_mu);
            cmd_cv.wait_until(lk, deadline, [&] {
                return st.stop_requested() || !commands.empty();
            });
        }

        // 4. on stop: publish a Stopped snapshot so readers see the terminal state.
        std::vector<Delta> stopped = write_.stop();
        connected_ = false;
        if (status_.empty() || status_ != "stopped") status_ = "stopped";
        publish(stopped, /*force=*/true);
    }
};

StateHandle::StateHandle() = default;
StateHandle::StateHandle(StateHandle&&) noexcept = default;
StateHandle& StateHandle::operator=(StateHandle&&) noexcept = default;

StateHandle::~StateHandle() {
    // jthread::~jthread requests stop and joins; Impl member order guarantees the
    // reconciler is joined before the queues/client it touches are destroyed.
}

StateHandle StateHandle::spawn(TossClient client, std::int64_t account_seq,
                               std::vector<std::string> watch_symbols, SchedulerConfig cfg) {
    StateHandle h;
    h.impl_ = std::make_unique<Impl>(std::move(client), account_seq, std::move(watch_symbols),
                                     cfg);
    return h;
}

std::shared_ptr<const Snapshot> StateHandle::snapshot() const {
    return impl_->snapshot();
}

void StateHandle::set_selected(std::string symbol) {
    Impl::Command cmd;
    cmd.tag = Impl::Command::Tag::SelectSymbol;
    cmd.arg = std::move(symbol);
    impl_->enqueue(std::move(cmd));
}

void StateHandle::submit_order(OrderCreateRequest req) {
    Impl::Command cmd;
    cmd.tag = Impl::Command::Tag::Submit;
    cmd.local_id = impl_->mint_local_id();
    cmd.req = std::move(req);
    impl_->enqueue(std::move(cmd));
}

void StateHandle::cancel_order(std::string order_id) {
    Impl::Command cmd;
    cmd.tag = Impl::Command::Tag::Cancel;
    cmd.arg = std::move(order_id);
    impl_->enqueue(std::move(cmd));
}

void StateHandle::refresh() {
    Impl::Command cmd;
    cmd.tag = Impl::Command::Tag::Refresh;
    impl_->enqueue(std::move(cmd));
}

std::vector<Delta> StateHandle::drain_deltas() {
    std::scoped_lock lk(impl_->delta_mu);
    std::vector<Delta> out(impl_->deltas.begin(), impl_->deltas.end());
    impl_->deltas.clear();
    return out;
}

void StateHandle::shutdown() {
    if (impl_) {
        impl_->reconciler.request_stop();
        if (impl_->reconciler.joinable()) impl_->reconciler.join();
    }
}

}  // namespace toss::state
