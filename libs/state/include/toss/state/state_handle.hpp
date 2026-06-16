#pragma once
// toss::state — the public StateHandle facade (docs/spec/reconciler.md §1, §9, §10).
//
// StateHandle spawns and owns exactly ONE reconciler std::jthread that centralizes all
// polling on the synchronous toss::client. The UI never polls: it reads the atomic
// Snapshot per frame (wait-free) and drains the Delta stream for "what changed".
// Pimpl idiom: Impl owns the jthread + TossClient/AccountClient + the atomic snapshot
// + the command/delta queues. The destructor requests stop and joins (no leaked thread).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "toss/client/client.hpp"        // TossClient
#include "toss/model/order_request.hpp"  // OrderCreateRequest
#include "toss/state/event.hpp"          // Delta
#include "toss/state/snapshot.hpp"       // Snapshot

namespace toss::state {

/// Adaptive cadence config (reconciler.md §7, §10). One interval per scheduler tier;
/// the reconciler clamps the picked interval up to a bucket-feasible floor so the
/// sweep never demands faster than the (possibly throttled-down) effective TPS of the
/// shared order-history bucket permits.
struct SchedulerConfig {
    std::uint32_t in_flight_ms = 400;  // Hot: op in flight or PARTIAL_FILLED
    std::uint32_t open_ms = 1000;      // Working: ≥1 open order, none mid-op
    std::uint32_t idle_ms = 5000;      // Idle: nothing tracked, demand exists

    // Effective TPS of the order-history bucket the sweep shares (reconciler.md §7).
    // The sweep reserves ~half the budget for its per-id drop fetches / op resolution.
    // Defaults to the conservative client-wide ClientConfig::rate_per_sec (8 req/s).
    double eff_tps = 8.0;
    // Absolute floor (reconciler.md §10); the as-applied interval is never below this.
    std::uint32_t hard_min_ms = 50;
};

/// Owns the reconciler thread and the account-scoped client. Move-only; the
/// reconciler runs until the handle is destroyed (request_stop + join).
class StateHandle {
public:
    /// Spawn the reconciler jthread on an account-scoped view of `client`. The
    /// handle takes the TossClient by value (moves it in) so the borrowed
    /// AccountClient's parent outlives every call. `watch_symbols` seeds the
    /// initial price-watch set.
    static StateHandle spawn(TossClient client, std::int64_t account_seq,
                             std::vector<std::string> watch_symbols, SchedulerConfig cfg = {});

    StateHandle(StateHandle&&) noexcept;
    StateHandle& operator=(StateHandle&&) noexcept;
    StateHandle(const StateHandle&) = delete;
    StateHandle& operator=(const StateHandle&) = delete;
    /// Requests stop and joins the reconciler thread.
    ~StateHandle();

    /// Wait-free read — the UI reads this every frame (one atomic load + refcount bump).
    std::shared_ptr<const Snapshot> snapshot() const;

    /// Change the focused symbol (drives book/tape/chart in MarketView).
    void set_selected(std::string symbol);

    /// Optimistic create: a provisional row appears immediately; the real request
    /// runs inline on the reconciler thread and confirms or fails the row.
    void submit_order(OrderCreateRequest req);

    /// Optimistic cancel: the row goes Closing until observed; the reconciler
    /// re-polls it (post-mutation auto-kick).
    void cancel_order(std::string order_id);

    /// Pull the next poll forward to the next rate-limiter admission.
    void refresh();

    /// Drain and return the deltas accumulated since the last drain (FIFO).
    std::vector<Delta> drain_deltas();

    /// Gracefully stop the reconciler and join its thread (also done by the dtor).
    void shutdown();

private:
    StateHandle();  // constructed via spawn()
    struct Impl;    // owns the jthread + TossClient + atomic snapshot + queues
    std::unique_ptr<Impl> impl_;
};

}  // namespace toss::state
