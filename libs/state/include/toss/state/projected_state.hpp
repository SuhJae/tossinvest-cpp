#pragma once
// toss::state — the pure, replay-testable projection (port of core/state.rs + core/project.rs).
//
// Spec: docs/spec/fsm.md §2 (transition table), §3 (re-key on confirm), §4 (deltas),
//       §6 (ProjectedState surface); docs/spec/reconciler.md §2 (publish-before-notify).
//
// ProjectedState is the replay-testable centerpiece: a deterministic fold over a
// stream of observations/commands. Each mutator is PURE, idempotent, and
// TERMINAL-LATCHED — once an OrderView is Closed, later/duplicate terminal
// observations are ignored, so sweep-drop vs op-fetch vs refresh races are
// order-independent no-ops. Each mutator returns the Deltas it produced and bumps
// `generation` by 1 iff that list is non-empty.
//
// The reconciler thread is the SOLE caller of these mutators (single writer); it
// folds onto a private write copy, then publishes an immutable shared_ptr<const>.
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "toss/model/holdings.hpp"      // HoldingsOverview
#include "toss/model/market_data.hpp"   // PriceResponse
#include "toss/model/order.hpp"         // Order
#include "toss/state/event.hpp"         // Delta, OpKind
#include "toss/state/view.hpp"          // OrderKey, OrderView

namespace toss::state {

/// The immutable snapshot the UI reads (fsm.md §6). Published via
/// std::atomic<std::shared_ptr<const ProjectedState>>; immutable once published.
///
/// `orders` is keyed by the stringified OrderKey (OrderKey::str()) so both Local and
/// Server rows coexist in one map. `server_index_` is a private routing table from any
/// server id to its OrderKey (re-key on confirm, op-id resolution).
struct ProjectedState {
    std::unordered_map<std::string, OrderView> orders;  // key == OrderKey::str()
    std::optional<HoldingsOverview> holdings;
    std::unordered_map<std::string, PriceResponse> prices;  // symbol → last price
    std::uint64_t generation = 0;  // == count of applied (delta-producing) changes
    bool stopped = false;

    // ── pure fold mutators (fsm.md §6). Each returns the Deltas it produced and
    //    bumps `generation` iff non-empty. The reconciler thread is the sole caller. ──

    /// Observe one Order from the OPEN sweep or a get_order. First sighting upserts;
    /// a fill increase emits FillAdded; a terminal status emits OrderClosed. A
    /// tracked terminal order latches (returns {} — fsm.md §2 monotone terminal latch).
    std::vector<Delta> observe_order(const Order& order);

    /// Insert an optimistic Local row before the network responds. Returns the
    /// minted Local key inside an OrderSubmitted delta (fsm.md §4).
    std::vector<Delta> submit_optimistic(std::uint64_t local_id, const Order& intent);

    /// Re-key a Local row to Server on create success (fsm.md §3). If the server id
    /// already exists (a sweep beat the confirm), drops the duplicate Local row.
    std::vector<Delta> confirm(std::uint64_t local_id, std::string server_id);

    /// Mark a submission as rejected by the server: sets Lifecycle::SubmitRejected.
    std::vector<Delta> submit_failed(OrderKey key, std::string message);

    /// Record an in-flight cancel/modify; if the resolved order is non-terminal,
    /// sets Lifecycle::Closing{kind} optimistically (fsm.md §4).
    std::vector<Delta> op_submitted(const std::string& server_id, OpKind kind);

    /// Replace the holdings overview (HoldingsUpdated).
    std::vector<Delta> update_holdings(HoldingsOverview holdings);

    /// Fold one price tick (PriceUpdated{symbol}).
    std::vector<Delta> price_tick(PriceResponse price);

    /// Mark the reconciler stopped (Stopped, emitted once; idempotent).
    std::vector<Delta> stop();

    // ── read helpers (fsm.md §3) ──

    /// Server ids of tracked orders that are non-terminal AND non-optimistic AND have
    /// a server_id — the driver diffs this against an OPEN sweep for drop-detection.
    std::unordered_set<std::string> open_server_ids() const;

    /// Closed reason of the order under `key`, if it is Closed.
    std::optional<ClosedReason> closed_reason_of(const OrderKey& key) const;

private:
    // Private routing table: any server id → its OrderKey (re-key, op resolution).
    std::unordered_map<std::string, OrderKey> server_index_;
};

}  // namespace toss::state
