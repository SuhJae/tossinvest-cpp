// toss::state — pure projection fold (port of core/state.rs; fsm.md §2-6).
//
// Each mutator is PURE (no I/O, no threads, deterministic), idempotent, and
// TERMINAL-LATCHED; it returns the Deltas it produced and bumps `generation` by 1
// iff that list is non-empty. The reconciler thread is the sole caller (single
// writer). Because the fold is a pure function of (prior state, observation), it is
// replay-testable: feeding the same observation stream always yields the same
// snapshot + delta sequence.
#include "toss/state/projected_state.hpp"

namespace toss::state {

namespace {

// fsm.md §5: `filled` is ALWAYS order.execution.filled_quantity, parsed exactly,
// never inferred from status or quantity−remaining.
Decimal filled_of(const Order& order) { return order.execution.filled_quantity; }

// Populate the renderer-facing fields of `view` from a freshly observed `order`.
// Mirrors OrderView::from_order / OrderView::absorb (view.rs): the key/optimistic
// flag are owned by the store and preserved by the caller, everything else is the
// projection of the wire Order. `optimistic` controls lifecycle_for.
void absorb(OrderView& view, const Order& order, bool optimistic) {
    view.server_id = order.order_id;
    view.symbol = order.symbol;
    view.side = order.side;
    view.status = order.status;
    view.lifecycle = lifecycle_for(order.status, optimistic);
    view.ordered_quantity = order.quantity;
    view.filled_quantity = filled_of(order);  // fsm.md §5
    view.price = order.price;
    view.currency = order.currency;
}

Delta upserted(const OrderKey& key) {
    Delta d;
    d.tag = Delta::Tag::OrderUpserted;
    d.key = key;
    return d;
}

Delta fill_added(const OrderKey& key, const Decimal& delta, const Decimal& cumulative) {
    Delta d;
    d.tag = Delta::Tag::FillAdded;
    d.key = key;
    d.delta = delta.str();
    d.cumulative = cumulative.str();
    return d;
}

Delta closed(const OrderKey& key, const OrderStatus& status) {
    Delta d;
    d.tag = Delta::Tag::OrderClosed;
    d.key = key;
    d.status = status;
    return d;
}

}  // namespace

std::vector<Delta> ProjectedState::observe_order(const Order& order) {
    const std::string& sid = order.order_id;

    // Resolve any existing routing for this server id (re-key / op resolution).
    auto idx_it = server_index_.find(sid);
    if (idx_it != server_index_.end()) {
        const OrderKey key = idx_it->second;
        auto ord_it = orders.find(key.str());
        if (ord_it != orders.end()) {
            OrderView& view = ord_it->second;

            // fsm.md §2 monotone terminal latch: a tracked order whose view is
            // already terminal drops late/duplicate closed observations — no
            // deltas, no generation bump. Makes sweep-drop vs op-fetch vs
            // sync-error races order-independent no-ops.
            if (view.is_terminal()) {
                return {};
            }

            const OrderStatus prev_status = view.status;
            const Decimal prev_filled = view.filled_quantity;

            // Absorb the new wire Order (revision bumps only if observable change).
            const Decimal new_filled = filled_of(order);
            const bool fill_grew = new_filled > prev_filled;
            const bool status_changed = order.status.wire != prev_status.wire;

            if (!fill_grew && !status_changed) {
                // No observable change: no deltas, no generation bump (fsm.md §2).
                return {};
            }

            // Preserve the store-owned key/optimistic flag while refreshing the
            // projection. A tracked, server-indexed row is never optimistic.
            absorb(view, order, /*optimistic=*/false);
            view.revision += 1;

            std::vector<Delta> deltas;
            // Emission order (fsm.md §4 notes): FillAdded, then OrderUpserted,
            // then (if terminal) OrderClosed.
            if (fill_grew) {
                deltas.push_back(fill_added(key, new_filled - prev_filled, new_filled));
            }
            if (status_changed) {
                deltas.push_back(upserted(key));
                if (view.is_terminal()) {
                    deltas.push_back(closed(key, order.status));
                }
            }
            generation += 1;  // non-empty by construction
            return deltas;
        }
        // Stale index entry without a row: fall through to first-sight insert.
    }

    // First-ever sighting of this server id: insert a new server-keyed OrderView,
    // index it, always emit OrderUpserted; if already terminal, also OrderClosed.
    const OrderKey key = OrderKey::from_server(sid);
    OrderView view;
    view.key = key;
    view.optimistic = false;
    view.revision = 0;
    absorb(view, order, /*optimistic=*/false);

    const bool terminal = view.is_terminal();

    orders.emplace(key.str(), std::move(view));
    server_index_[sid] = key;

    std::vector<Delta> deltas;
    // fsm.md §2/§4: the first sighting NEVER emits FillAdded — there is no prior
    // view to diff against, so no fill *delta* is computed (the absorbed
    // filled_quantity is part of the upserted view itself). FillAdded is produced
    // exclusively in the tracked-order branch on `new_filled > prev_filled`. So a
    // pre-filled first sight (e.g. an OPEN sweep returning a PARTIAL_FILLED order,
    // or a get_order returning a FILLED order) emits OrderUpserted (+ OrderClosed
    // if terminal) only — matching the reference's replayable delta sequence.
    deltas.push_back(upserted(key));
    if (terminal) {
        deltas.push_back(closed(key, order.status));
    }
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::submit_optimistic(std::uint64_t local_id,
                                                     const Order& intent) {
    // fsm.md §4: insert a provisional Local-keyed optimistic row. lifecycle_for
    // with optimistic=true forces SubmittingPending; no server_id yet.
    const OrderKey key = OrderKey::from_local(local_id);

    OrderView view;
    view.key = key;
    view.optimistic = true;
    view.revision = 0;
    absorb(view, intent, /*optimistic=*/true);
    view.server_id = std::nullopt;  // not server-issued yet

    orders[key.str()] = std::move(view);

    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::OrderSubmitted;
    d.key = key;
    deltas.push_back(d);
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::confirm(std::uint64_t local_id, std::string server_id) {
    const OrderKey local_key = OrderKey::from_local(local_id);
    const OrderKey server_key = OrderKey::from_server(server_id);

    // Case 1 (fsm.md §3): the server id already exists (a sweep arrived first).
    // Drop the duplicate optimistic placeholder; emit OrderConfirmed{Server}.
    if (server_index_.find(server_id) != server_index_.end()) {
        orders.erase(local_key.str());
        std::vector<Delta> deltas;
        Delta d;
        d.tag = Delta::Tag::OrderConfirmed;
        d.key = server_key;
        deltas.push_back(d);
        generation += 1;
        return deltas;
    }

    // Case 2: re-key the Local row Local→Server.
    auto local_it = orders.find(local_key.str());
    if (local_it == orders.end()) {
        // Case 3: no local row → no-op.
        return {};
    }

    OrderView view = std::move(local_it->second);
    orders.erase(local_it);

    view.key = server_key;
    view.server_id = server_id;
    view.optimistic = false;
    // Recompute lifecycle now that optimistic is cleared (fsm.md §3 step 2).
    view.lifecycle = lifecycle_for(view.status, /*optimistic=*/false);
    view.revision += 1;

    server_index_[server_id] = server_key;
    orders[server_key.str()] = std::move(view);

    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::OrderConfirmed;
    d.key = server_key;
    deltas.push_back(d);
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::submit_failed(OrderKey key, std::string message) {
    // fsm.md §4: server rejected the submission outright. Set the row (if present)
    // to Lifecycle::SubmitRejected{message}; always emit SubmitFailed{key, message}.
    auto it = orders.find(key.str());
    if (it != orders.end()) {
        OrderView& view = it->second;
        view.lifecycle = Lifecycle{};
        view.lifecycle.tag = Lifecycle::Tag::SubmitRejected;
        view.lifecycle.message = message;
        view.optimistic = false;
        view.revision += 1;
    }

    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::SubmitFailed;
    d.key = std::move(key);
    d.message = std::move(message);
    deltas.push_back(std::move(d));
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::op_submitted(const std::string& server_id, OpKind kind) {
    // fsm.md §4: record an in-flight cancel/modify against a working order. If the
    // resolved order is non-terminal, optimistically set Lifecycle::Closing{kind}
    // before the next observe confirms PENDING_CANCEL/PENDING_REPLACE.
    auto idx_it = server_index_.find(server_id);
    OrderKey key = OrderKey::from_server(server_id);
    if (idx_it != server_index_.end()) {
        key = idx_it->second;
        auto ord_it = orders.find(key.str());
        if (ord_it != orders.end()) {
            OrderView& view = ord_it->second;
            if (!view.is_terminal()) {
                view.lifecycle = Lifecycle{};
                view.lifecycle.tag = Lifecycle::Tag::Closing;
                view.lifecycle.op = kind;
                view.revision += 1;
            }
        }
    }

    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::OpSubmitted;
    d.key = std::move(key);
    d.kind = kind;
    deltas.push_back(std::move(d));
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::update_holdings(HoldingsOverview new_holdings) {
    holdings = std::move(new_holdings);
    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::HoldingsUpdated;
    deltas.push_back(d);
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::price_tick(PriceResponse price) {
    std::string symbol = price.symbol;
    prices[symbol] = std::move(price);
    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::PriceUpdated;
    d.symbol = std::move(symbol);
    deltas.push_back(std::move(d));
    generation += 1;
    return deltas;
}

std::vector<Delta> ProjectedState::stop() {
    // fsm.md §4: idempotent — only the first call emits Stopped and bumps generation.
    if (stopped) {
        return {};
    }
    stopped = true;
    std::vector<Delta> deltas;
    Delta d;
    d.tag = Delta::Tag::Stopped;
    deltas.push_back(d);
    generation += 1;
    return deltas;
}

std::unordered_set<std::string> ProjectedState::open_server_ids() const {
    // fsm.md §3: non-terminal AND non-optimistic AND has a server_id.
    std::unordered_set<std::string> out;
    for (const auto& [_, view] : orders) {
        if (!view.is_terminal() && !view.optimistic && view.server_id.has_value()) {
            out.insert(*view.server_id);
        }
    }
    return out;
}

std::optional<ClosedReason> ProjectedState::closed_reason_of(const OrderKey& key) const {
    auto it = orders.find(key.str());
    if (it == orders.end()) {
        return std::nullopt;
    }
    const OrderView& view = it->second;
    if (view.lifecycle.tag != Lifecycle::Tag::Closed) {
        return std::nullopt;
    }
    return view.lifecycle.reason;
}

}  // namespace toss::state
