# Reconciler + Threading Model (`toss::state`)

A C++ port of the `tossinvest-state` L4 stateful/observable layer (DESIGN.md §4–5),
built on the existing **synchronous** `toss::client` (`TossClient` + `AccountClient`,
`libs/client/include/toss/client/client.hpp`). The UI does **not** poll. One background
reconciler thread centralizes all polling; N subscribers share that one loop.

This is a strictly **additive** layer: every `WorkItem` it performs is a 1:1 call into the
unchanged `AccountClient` (`orders`, `get_order`, `holdings`, `create_order`, `cancel_order`)
or `TossClient::prices`. Nothing here has a privileged network path — it shares the same
`TokenBucket` rate limiters.

---

## 0. Differences vs the Rust runtime (and why)

| Rust (`runtime.rs`) | C++ port | Rationale |
|---|---|---|
| `tokio::spawn` async tasks, pump `select!`s on a channel | one `std::jthread` reconciler that **blocks** on the synchronous client | `TossClient` is blocking (no exceptions cross its boundary; returns `Result<T>`). No async runtime in the project. |
| Pump spawns detached I/O tasks; results funnel back as `Command`s | the reconciler thread **performs I/O inline** between command drains | A single thread is the only writer *and* the only network caller — strictly simpler, still single-writer. Concurrency comes from the command queue + atomic snapshot, not from task fan-out. |
| `arc_swap::ArcSwap<ProjectedState>` | `std::atomic<std::shared_ptr<const ProjectedState>>` | C++20 gives lock-free atomic shared-ptr; this is the ArcSwap analog. State is **immutable once published**. |
| `broadcast::Sender<Delta>` | a `Subscriber` registry (callbacks) + an optional bounded SPMC delta queue per subscriber | Runtime-free fan-out (DESIGN §4.4). egui registers `request_repaint`; a TUI pushes to its own queue. |
| `flume::unbounded` command channel | a `std::mutex` + `std::condition_variable` + `std::deque<Command>` (an MPSC queue) | Standard-library only; the jthread waits on the condvar with a deadline (the cadence). |
| `CancellationToken` + last-handle-drop | `std::stop_token` from the `jthread` + `shared_ptr` refcount on the shared state | `jthread::request_stop()` on shutdown / last handle drop; the condvar is woken via `stop_callback`. |

The **load-bearing invariants are preserved verbatim**: OPEN sweep is the sole authority for
"is open"; drop-from-sweep is the only terminal-fetch trigger; terminal is a monotone latch;
publish-snapshot-**before**-notify; `generation == sequence`.

---

## 1. Threading model — one reconciler `std::jthread`

```
 UI handles ── enqueue(Command) ──►┌ ONE reconciler std::jthread (single writer) ───────────┐
 (StateHandle, copy = shared_ptr   │  loop while(!stop):                                     │
  refcount bump)                   │   1. drain command queue   (submit/cancel/select/refresh)│
   ├ create_order (optimistic)     │   2. perform due work INLINE via AccountClient ─────────┼─► toss::client (+ shared TokenBuckets)
   ├ cancel_order                  │        - OPEN sweep + drop-detection                    │
   ├ select_symbol / watch_price   │        - per-id get_order (drops, op-resolution)        │
   ├ watch_holdings                │        - holdings (demand-gated, dirty-coalesced)       │
   └ refresh(target)               │        - prices (demand-driven batch)                   │
                                   │   3. reconcile results → fold into ProjectedState       │
                                   │   4. publish(): seq++; atomic.store(new immutable snap) ─┼─► (a) snapshot()  wait-free, egui/iced
                                   │      ── publish FIRST ──                                 │
                                   │   5. notify(deltas) to Subscriber registry              ─┼─► (b) deltas      Tauri/SSE/TUI
                                   │   6. cv.wait_until(next_deadline OR queue non-empty OR    │
                                   │                    stop_requested)                       │
 last StateHandle drop ───────────┴► jthread.request_stop() → publish(Stopped) → join ───────┘  (no leaked thread)
```

Key points:

- **Exactly one writer.** Only the reconciler thread mutates `ProjectedState` and calls
  `atomic.store`. UI threads only `enqueue` commands and `load` snapshots — never touch the
  write copy. This removes all data races on the projection.
- **Network I/O is inline on the reconciler thread.** Because `AccountClient` is blocking, a
  slow sweep cannot stall a UI thread (which only reads the atomic snapshot). It *can* delay the
  next command drain; commands are therefore drained in a batch at the top of every loop turn,
  and the `cv.wait_until` is interruptible so a freshly-enqueued urgent command (refresh, submit,
  cancel) wakes the thread immediately rather than after the full cadence interval.
- **Wakeups.** `enqueue` notifies the condvar; `request_stop` triggers a `std::stop_callback`
  that also notifies it. The wait predicate is `!queue.empty() || stop_requested ||
  steady_clock::now() >= next_deadline`.
- **Reentrancy of the write copy.** The reconciler keeps a private mutable `ProjectedState
  write_;` (never shared). After folding, it makes an immutable copy
  (`std::make_shared<const ProjectedState>(write_)`) and publishes that. Sub-collections that are
  expensive to copy (`orders`, `prices`) are held as `shared_ptr`-shared immutable maps so the
  copy is structural-share-cheap; switch to a persistent map (e.g. `immer`) only if profiling
  shows pressure (no public API change).

---

## 2. Publish-before-notify (the ArcSwap analog)

```cpp
class Store {
public:
    // wait-free read (UI threads). C++20 atomic<shared_ptr> => one acquire-load + refcount bump.
    std::shared_ptr<const ProjectedState> snapshot() const {
        return state_.load(std::memory_order_acquire);
    }

    // reconciler thread ONLY. Returns the deltas the fold produced (drives invalidation).
    template <class Fold>  // Fold: void(ProjectedState&, std::vector<Delta>&)
    std::vector<Delta> apply(Fold&& fold) {
        std::vector<Delta> deltas;
        fold(write_, deltas);                       // 1. PURE fold on the private write copy
        if (deltas.empty()) return {};              //    no-op folds publish nothing
        write_.generation = ++sequence_;            // 2. seq == snapshot.generation (invariant)
        auto snap = std::make_shared<const ProjectedState>(write_);
        state_.store(snap, std::memory_order_release);  // 3. PUBLISH snapshot FIRST
        registry_.notify(deltas);                       // 4. THEN notify subscribers
        return deltas;
    }

private:
    std::atomic<std::shared_ptr<const ProjectedState>> state_{
        std::make_shared<const ProjectedState>()};
    ProjectedState write_;            // private to the reconciler thread
    std::uint64_t   sequence_ = 0;    // monotone; equals published generation
    SubscriberRegistry registry_;
};
```

**Recovery contract (unchanged from Rust):** a delta consumer that lags or drops just re-pulls
`snapshot()` and is exactly consistent, because the snapshot is always authoritative and
`generation == sequence`. The delta stream is an optimization, never the source of truth — but
deltas (`FillAdded{delta, cumulative}`, `CancelRejectedReverted`) carry facts a snapshot diff
destroys, so both primitives are exposed (DESIGN §4.4).

---

## 3. Both read primitives

| UI shape | Need | Primitive |
|---|---|---|
| egui / iced (immediate-mode, 60 fps) | "world *now*", zero-block, per frame | `snapshot()` — one atomic load + refcount bump |
| Tauri / SSE (event-driven) | "what *changed*" as discrete facts | delta stream (snapshot = lag fallback) |
| ratatui (TUI) | one "something changed → redraw" wake | delta stream as wake; snapshot to render |

```cpp
// Runtime-free subscription (DESIGN §4.4). egui registers [ctx]{ ctx.request_repaint(); }.
struct Subscriber { virtual ~Subscriber() = default; virtual void on_delta(const Delta&) = 0; };

class SubscriberRegistry {
public:
    // returns an RAII token; dropping it unsubscribes. notify() runs on the reconciler thread,
    // so callbacks must be cheap and non-blocking (push to your own queue / request a repaint).
    [[nodiscard]] Subscription subscribe(std::function<void(const Delta&)> cb);
    void notify(const std::vector<Delta>& deltas);   // reconciler thread only
private:
    std::mutex mu_;                                  // guards the callback table only
    std::unordered_map<std::uint64_t, std::function<void(const Delta&)>> subs_;
};
```

For consumers that want a queue rather than a callback, `subscribe_queue()` returns a
`DeltaReceiver` wrapping a bounded `std::deque<Delta>` + condvar; on overflow it sets a
`lagged` flag (the consumer then re-pulls `snapshot()`), mirroring `broadcast::Lagged`.

---

## 4. Core types (condensed)

One logical order spans many server ids over its life (DESIGN §4.5): a pre-confirm `Local` row
rekeys to a `Server` id on confirm; modify/cancel mint a *new* id (the op id / `*_REJECTED`
sibling / `REPLACED` replacement). The store stitches them.

```cpp
namespace toss::state {

// optimistic rows start Local, rekey to Server on confirm.
struct OrderKey {
    enum class Tag { Local, Server } tag;
    std::uint64_t local = 0;     // Tag::Local
    std::string   server;        // Tag::Server (Order::order_id)
    bool operator==(const OrderKey&) const = default;
};

// the flat enum renderers match on (DESIGN §4.5).
struct Lifecycle {
    enum class Tag {
        SubmittingPending,   // optimistic local row, not yet confirmed
        Working,             // PENDING / PARTIAL_FILLED, no op in flight
        Closing,             // PENDING_CANCEL / PENDING_REPLACE (carries OpKind)
        Closed,              // FILLED / CANCELED / REJECTED / REPLACED (carries ClosedReason)
        UnknownStatus,       // OrderStatus::group()==none — kept polled, shown verbatim
        SubmitRejected       // sync create/op failure (carries retryable + message)
    } tag;
    OpKind       op{};            // Closing
    ClosedReason reason{};        // Closed
    bool         retryable=false; // SubmitRejected
    std::string  message;         // UnknownStatus raw / SubmitRejected message
};

struct OrderView {
    OrderKey                   key;
    std::optional<std::string> server_id;
    std::string                symbol;
    Side                       side = Side::Buy;
    OrderStatus                status;       // toss::OrderStatus (open enum, raw wire preserved)
    Lifecycle                  lifecycle;
    Decimal                    quantity;
    Decimal                    filled;       // ALWAYS execution.filled_quantity
    std::optional<Decimal>     price;
    std::optional<PendingOp>   pending_op;   // spinner while Closing
    OrderLinks                 links;        // replaced_by / replaces / reject_siblings
    bool                       optimistic = false;
    std::chrono::steady_clock::time_point last_seen_open{};  // drop-detection guard
};

// every variant is a FACT, never a command (DESIGN §4.5). Drives notify() + invalidation.
struct Delta {
    enum class Tag {
        OrderSubmitted, OrderConfirmed, OrderObserved, OrderTransitioned,
        FillAdded /*{delta,cumulative}*/, OrderClosed /*{status,reason}*/, OrderEvicted,
        OpSubmitted, OpAccepted,
        CancelRejectedReverted, ReplaceRejectedReverted, ReplacedLinked,
        SubmitFailed, HoldingsUpdated, PriceTick, Stopped
    } tag;
    OrderKey key; /* + variant-specific payload fields */
};

// the immutable snapshot the UI reads (DESIGN §4.5). Published via atomic<shared_ptr<const>>.
struct ProjectedState {
    std::unordered_map<std::string, OrderView> orders;   // keyed by stringified OrderKey
    std::optional<HoldingsOverview>             holdings;
    std::unordered_map<std::string, PriceResponse> prices;
    std::uint64_t generation = 0;                        // == Store::sequence_
    bool          stopped    = false;

    // PURE, idempotent, TERMINAL-LATCHED. Mirrors core/project.rs::apply.
    void observe_order(const Order&, std::vector<Delta>&);
    OrderKey submit_optimistic(std::uint64_t local_id, const OptimisticOrder&, std::vector<Delta>&);
    void confirm(std::uint64_t local_id, std::string server_id, std::vector<Delta>&);
    void submit_failed(OrderKey, std::string msg, std::vector<Delta>&);
    void op_submitted(const std::string& server_id, OpKind, std::vector<Delta>&);
    void update_holdings(HoldingsOverview, std::vector<Delta>&);
    void price_tick(PriceResponse, std::vector<Delta>&);
    void stop(std::vector<Delta>&);

    // private indices for O(1) id resolution (server_id → key, op_id → root) + the open id set.
    std::unordered_set<std::string> open_server_ids() const;
};

} // namespace toss::state
```

`OrderStatus` predicates needed by the fold (added to `toss::model`, mirroring §3.2):
`is_open()` = `{PENDING, PARTIAL_FILLED, PENDING_CANCEL, PENDING_REPLACE}`; `is_terminal()` =
the rest; `group()` returns `nullopt` for unknown wire (never guess → `Lifecycle::UnknownStatus`,
kept polled). **Terminal is a monotone latch:** once an `OrderView` is `Closed`, later/duplicate
terminal observations are ignored, so sweep-drop vs op-fetch vs refresh races are
order-independent no-ops.

---

## 5. The OPEN sweep + drop-detection (the cheap engine, DESIGN §4.1)

`GET /orders?status=OPEN` returns **all** working orders in one unpaginated page → one periodic
call reveals every transition at once. `status=CLOSED` is `400` (unsupported), so a terminal
status is captured **only** when an order drops out of the sweep set:

```cpp
// runs inline on the reconciler thread.
void Reconciler::sweep() {
    auto before = store_.snapshot()->open_server_ids();           // prior committed open ids

    auto page = account_.orders(OrderListFilter::Open, std::nullopt, std::nullopt, std::nullopt);
    if (!page) { /* transient: warn, leave state, retry next tick (back off on RateLimited) */ return; }

    std::unordered_set<std::string> present;
    for (auto& o : page->orders) present.insert(o.order_id);

    // 1. fold every still-open order (PENDING→PARTIAL_FILLED→..., fills, op transitions).
    for (auto& o : page->orders)
        invalidate(store_.apply([&](auto& s, auto& d){ s.observe_order(o, d); }));

    // 2. DROP-DETECTION: set difference (before \ present) is the ONLY terminal-fetch trigger.
    for (const auto& id : before)
        if (!present.contains(id)) {
            auto o = account_.get_order(id);                      // one get_order to latch terminal
            if (o) invalidate(store_.apply([&](auto& s, auto& d){ s.observe_order(*o, d); }));
            // if get_order itself fails, the monotone latch + last_seen_open guard make a retry safe.
        }
}
```

Edge cases handled by the fold (DESIGN §4.7), all as pure `observe_order` no-ops/latches:
**cancel-rejected revert** (op id resolves `CANCEL_REJECTED` → attach sibling, root reverts to
`Working`, never finalized); **modify-accepted replacement** (finalize root `Closed{Replaced}`,
promote replacement id to a new root with `replaces=root`); **fill wins race**
(`PENDING_CANCEL`→`FILLED` finalizes `Closed{Filled}`, the later `already-filled` 409 is absorbed
by the latch — no "canceled" flicker); **stale/duplicate sweep** (drop gated on prior-committed
presence + `last_seen_open` + monotone latch → no spurious `Closed`); **app restart** (first OPEN
sweep warm-starts the whole working set as fresh `Working` roots; in-flight ops not reconstructed
— server is truth); **unknown status** (`group()==nullopt` → `UnknownStatus{raw}`, kept polled,
poller never wedges).

---

## 6. Command queue (drained on the reconciler thread)

All UI calls enqueue a `Command`; the reconciler is the sole consumer. Optimistic create/cancel
mutate the projection **immediately** (a provisional row before the network responds), then the
real call runs inline on the next drain.

```cpp
struct Command {
    enum class Tag { Submit, Cancel, SelectSymbol, DeselectSymbol, WatchHoldings,
                     UnwatchHoldings, Refresh, Wake } tag;
    // Submit:        local_id, OrderCreateRequest, OptimisticOrder intent
    // Cancel:        server_id
    // SelectSymbol:  symbol  (price-watch lease acquire; ++demand)
    // Refresh:       RefreshTarget + a promise<std::uint64_t> resolved with the resulting generation
    // ...
};
```

Drain semantics (DESIGN §4.3 single-writer):

- **Submit** — `apply(submit_optimistic)` inserts a `Local` provisional row *now* (UI sees a
  spinner immediately); then inline `account_.create_order(req)`; on success `apply(confirm)`
  rekeys `Local→Server` and the lane goes `Hot`; on failure `apply(submit_failed)` →
  `Lifecycle::SubmitRejected{retryable}`. **A create without `clientOrderId` is never
  auto-retried** (non-idempotent → double-order risk); the failure surfaces for the user to decide.
- **Cancel** — `apply(op_submitted{Cancel})` (optimistic `Closing` spinner); inline
  `account_.cancel_order(server_id)`; then immediately `account_.get_order(server_id)` to observe
  `PENDING_CANCEL → CANCELED` / revert and fold it (post-mutation auto-kick, DESIGN §5.1). A sync
  `409 already-filled` is classified `AlreadyTerminal` → drop the optimistic op, force
  `get_order(root)` → `Closed{Filled}`, no error shown.
- **SelectSymbol / DeselectSymbol** — adjust the ref-counted price-demand map; N selections of the
  same symbol coalesce to **one** batched `TossClient::prices(syms)` call. Polling for a symbol
  runs only while demand > 0.
- **WatchHoldings / UnwatchHoldings** — ref-counted holdings demand; sets the `holdings_dirty`
  flag so the next tick seeds an initial fetch.
- **Refresh** — see §8.

---

## 7. Adaptive cadence (DESIGN §4.6)

The reconciler picks the next deadline from the current snapshot, then **clamps** it so the sweep
never demands faster than the (possibly throttled-down) effective TPS of the order-history bucket
permits.

| Tier | When | Interval (default) |
|---|---|---|
| `Hot` | an op in flight (`PENDING_CANCEL`/`PENDING_REPLACE`/unconfirmed submit) **or** any `PARTIAL_FILLED` | `cfg.hot` ~400 ms (floor, TPS-capped) |
| `Working` | ≥1 OPEN order, none mid-op | `cfg.working` ~1 s |
| `Idle` | no tracked orders but subscribers/leases exist | `cfg.idle` ~5 s |
| `Stopped` | no demand at all | parked (condvar waits with no deadline) |

```cpp
std::chrono::milliseconds compute_cadence(const ProjectedState& s,
                                          const SchedulerConfig& cfg,
                                          double eff_tps) {
    bool hot = false, working = false;
    for (auto& [_, v] : s.orders) {
        if (v.optimistic || v.lifecycle.tag == Lifecycle::Tag::Closing) { hot = true; break; }
        if (v.status.is_open()) working = true;       // PENDING / PARTIAL_FILLED
        if (v.status.wire == "PARTIAL_FILLED") { hot = true; break; }
    }
    auto picked = hot ? cfg.hot : working ? cfg.working : cfg.idle;

    // Safeguard (DESIGN §5.2): a sweep is one list call but also spawns per-id drop fetches and
    // shares the ORDER_HISTORY budget with cancel/get-order work, so reserve ~half the budget.
    double sweep_budget = std::max(eff_tps * 0.5, 0.1);
    auto min_interval = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::duration<double>(1.0 / sweep_budget));
    return std::max(picked, min_interval);
}
```

AIMD-flavoured per DESIGN §4.6: decay toward the ceil on quiet sweeps, snap to the floor on
activity; add small per-deadline jitter to decorrelate processes. Urgent per-id fetches (terminal
capture, op-id resolution) and refreshes drain **before** the periodic sweep within the shared
order-history budget. Market data is demand-driven and runs its own cadence on the `MARKET_DATA`
bucket; a symbol that is also a `Hot` order's symbol coalesces to the faster cadence.

`eff_tps` comes from the shared rate limiter (`libs/client/.../rate_limiter.hpp`); when the limiter
is extended with a per-group dynamic effective rate (DESIGN §5.3), this clamp consumes it
unchanged.

---

## 8. On-demand refresh (DESIGN §5.1)

`refresh(target)` enqueues a `Command::Refresh`, wakes the thread (edge-triggered), and injects an
urgent work item ahead of the periodic sweep. The honest contract: **"now" = "as soon as the rate
limiter admits the call"**, and the returned future resolves when the data is **folded into the
snapshot** (tied to the resulting `generation`), not when HTTP returns.

```cpp
std::future<std::uint64_t> StateHandle::refresh(RefreshTarget t);   // value = resulting generation
```

- **Coalescing:** a `refresh(Orders)` while a sweep for the same target is already due/in-flight
  attaches to it; all callers' promises resolve on the one result. No double-fetch.
- **Post-mutation auto-kick:** the instant a create/cancel response lands, the reconciler urgently
  re-polls the affected order and resets its lane to `Hot`. This is the answer to "latest right
  after the user acted".
- **Hard ceiling (no push):** for autonomous server-side fills there is nothing to kick on;
  `refresh()` only pulls the *next* poll forward to the next admission. Freshness for
  market-initiated events is bounded by `eff_tps` + the cadence floor.

```cpp
enum class RefreshTargetTag { All, Orders, Holdings, Order, Prices };
struct RefreshTarget {
    RefreshTargetTag tag;
    std::string              order_id;  // Order
    std::vector<std::string> symbols;   // Prices
};
```

Cross-resource invalidation (DESIGN §5.4) is the same coalesced, demand-gated, freshness-not-
consistency `holdings_dirty` flag as the Rust runtime: a `FillAdded`/`OrderClosed` delta marks
holdings dirty; the next tick refetches **once** *iff* a holdings lease is live. A staled resource
nobody watches costs one flag and zero requests.

---

## 9. `StateHandle` public API

```cpp
namespace toss::state {

class StateHandle {  // cloneable; copy = shared_ptr refcount bump. Reconciler runs until last drop.
public:
    // Spawn the reconciler jthread on an account-scoped client. Exactly one background thread.
    // The handle owns the AccountClient's lifetime contract: the parent TossClient must outlive
    // the StateHandle (AccountClient holds a non-owning pointer into it).
    static StateHandle spawn(toss::TossClient& client, std::int64_t account_seq,
                             SchedulerConfig cfg = {});

    // (a) wait-free snapshot — egui/iced read this per frame.
    std::shared_ptr<const ProjectedState> snapshot() const;

    // (b) runtime-free delta subscription — Tauri/SSE/TUI. RAII token unsubscribes on drop.
    [[nodiscard]] Subscription subscribe(std::function<void(const Delta&)> on_delta);
    [[nodiscard]] DeltaReceiver subscribe_queue(std::size_t capacity = 256);  // bounded; lag→re-snapshot

    // Optimistic create: a provisional Local row appears immediately; the real request runs on the
    // reconciler thread and confirms (Local→Server rekey) or fails (SubmitRejected) the row.
    SubmitOutcome create_order(toss::OrderCreateRequest req);     // SubmitOutcome{ OrderKey key; }

    // Optimistic cancel: row goes Closing until observed; post-mutation auto-kick re-polls it.
    void cancel_order(std::string server_id);

    // Market-data demand leases (RAII). N leases on one symbol coalesce to ONE batched prices call;
    // polling for a symbol runs only while a lease is held.
    [[nodiscard]] PriceLease   watch_price(std::string symbol);
    [[nodiscard]] HoldingsLease watch_holdings();   // while held, fills/closes auto-refetch holdings

    // Force an immediate refresh; resolves with the snapshot generation once folded in (§8).
    std::future<std::uint64_t> refresh(RefreshTarget target);

    // Feed a one-shot result in without extra network (e.g. a startup orders() / deep-link
    // get_order). Routed through the SAME reconcile funnel → identical deltas; a stale seed can
    // never regress a latched terminal or lose a fill. "A seed is just more events." (DESIGN §4.8)
    void seed_orders(std::vector<toss::Order> orders);
    void seed_holdings(toss::HoldingsOverview holdings);

    // Gracefully stop the reconciler and join its thread. Drop also requests stop (no leaked thread).
    void shutdown();

private:
    struct Shared;                       // Store + command queue + demand maps + the jthread
    std::shared_ptr<Shared> shared_;     // copy = refcount bump; last drop => request_stop + join
};

} // namespace toss::state
```

`PriceLease` / `HoldingsLease` are `[[nodiscard]]`, move-only RAII guards holding a
`weak_ptr<Shared>`; their destructor enqueues a `DeselectSymbol` / `UnwatchHoldings` (decrement
demand), exactly mirroring the Rust `Drop` impls. `Subscription` and `DeltaReceiver` likewise
unsubscribe on drop.

---

## 10. `SchedulerConfig`

Direct mirror of the Rust `SchedulerConfig` (three lane intervals; defaults match `runtime.rs`).

```cpp
namespace toss::state {

struct SchedulerConfig {
    // Interval while an operation is in flight or an order is partially filled (Hot tier).
    std::chrono::milliseconds hot     = std::chrono::milliseconds(400);
    // Interval while there are open orders, none mid-op (Working tier).
    std::chrono::milliseconds working = std::chrono::seconds(1);
    // Interval when nothing is tracked but demand exists; still catches externally-created
    // orders (Idle tier).
    std::chrono::milliseconds idle    = std::chrono::seconds(5);

    // Optional UI-tunable extensions (DESIGN §5.2); the as-applied values may be clamped up to a
    // feasible floor by compute_cadence() so the aggregate demanded rate stays within the bucket.
    std::chrono::milliseconds hard_min = std::chrono::milliseconds(50);  // absolute floor
};

} // namespace toss::state
```

When tunable cadence (DESIGN §5.2) lands, `reconfigure(SchedulerConfig)` returns the **as-applied**
config (transparency over silent clamping): `applied_floor = max(requested_floor, min_interval,
hard_min)`, where `min_interval` is derived from the group's dynamic effective TPS and the
in-flight item count, so no UI setting can push a lane past its bucket.

---

## 11. Mapping summary (Rust `runtime.rs` → C++)

| Rust symbol | C++ symbol |
|---|---|
| `StateHandle::spawn(AccountClient, SchedulerConfig)` | `StateHandle::spawn(TossClient&, account_seq, SchedulerConfig)` |
| `snapshot() -> Arc<ProjectedState>` | `snapshot() -> shared_ptr<const ProjectedState>` |
| `subscribe() -> broadcast::Receiver<Delta>` | `subscribe(cb) -> Subscription` / `subscribe_queue() -> DeltaReceiver` |
| `create_order(req) -> SubmitOutcome` | `create_order(req) -> SubmitOutcome` (optimistic) |
| `cancel_order(OrderId)` | `cancel_order(std::string server_id)` |
| `refresh(target) -> async u64` | `refresh(RefreshTarget) -> std::future<uint64_t>` |
| `watch_price(sym) -> PriceLease` | `watch_price(sym) -> PriceLease` (RAII) |
| `watch_holdings() -> HoldingsLease` | `watch_holdings() -> HoldingsLease` (RAII) |
| `seed_orders` (via reconcile funnel) | `seed_orders` / `seed_holdings` |
| `async shutdown(self)` + `Drop` cancel | `shutdown()` + last-`shared_ptr`-drop `request_stop`+join |
| `ArcSwap<ProjectedState>` | `std::atomic<std::shared_ptr<const ProjectedState>>` |
| `flume` command channel + `tokio::select!` | `std::deque<Command>` + `std::mutex`/`std::condition_variable` + `cv.wait_until` |
| `CancellationToken` | `std::stop_token` + `std::stop_callback` (from the `std::jthread`) |
| detached `tokio::spawn` I/O tasks | inline blocking `AccountClient`/`TossClient` calls on the reconciler thread |
| `compute_cadence(snap, cfg, eff_tps)` | `compute_cadence(ProjectedState, SchedulerConfig, eff_tps)` (identical clamp) |
| shared `RateLimiterRegistry` | shared `toss::TokenBucket`s (one per rate-limit group) |
