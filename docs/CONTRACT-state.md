# CONTRACT — `toss::state`

The L4 stateful/observable layer: one background reconciler `std::jthread` centralizes all
polling on the synchronous `toss::client`; N UI subscribers share that one loop. The UI never
polls — it reads an immutable `Snapshot` per frame and drains a `Delta` stream for "what changed".

Specs: `docs/spec/fsm.md` (order FSM + deltas), `docs/spec/reconciler.md` (threading + API).
This document is the boundary contract; it does not restate the specs.

---

## 1. The `Snapshot` shape (what the UI reads each frame)

`snapshot()` returns `std::shared_ptr<const Snapshot>` — one wait-free read, immutable once
published, `generation == reconciler sequence`. A consumer that drops deltas just re-pulls
`snapshot()` and is exactly consistent.

```
Snapshot {
    ProjectedState portfolio;   // orders + holdings + prices + generation/stopped
    MarketView     market;      // watchlist, selection, book, tape, chart
    bool           connected;   // reconciler link health
    std::string    status;      // human-readable status line
    std::uint64_t  generation;  // mirrors portfolio.generation (== Store sequence)
}

ProjectedState {                                            // the replay-testable projection
    std::unordered_map<std::string, OrderView>     orders;  // keyed by OrderKey::str()
    std::optional<HoldingsOverview>                holdings;
    std::unordered_map<std::string, PriceResponse> prices;  // symbol → last price
    std::uint64_t generation;                               // == count of delta-producing folds
    bool          stopped;
}

MarketView {
    std::vector<WatchRow>          watch;            // watchlist rows
    std::string                    selected_symbol;  // focused symbol
    std::optional<OrderbookResponse> book;           // bid/ask for selection
    std::deque<Trade>              trades;           // time & sales tape
    std::vector<Candle>            chart;            // OHLCV bars for selection
}

WatchRow  { std::string symbol; Decimal last; Decimal open; Currency currency; }

OrderView {                                  // renderer-facing per-order projection
    OrderKey                   key;          // Local(u64) before confirm, Server(string) after
    std::optional<std::string> server_id;
    std::string                symbol;
    Side                       side;
    OrderStatus                status;            // raw wire (open enum; unknown preserved)
    Lifecycle                  lifecycle;         // flat enum the renderer matches on
    Decimal                    ordered_quantity;  // order.quantity
    Decimal                    filled_quantity;   // ALWAYS execution.filled_quantity
    std::optional<Decimal>     price;
    Currency                   currency;
    bool                       optimistic;        // true for an unconfirmed Local row
    std::uint64_t              revision;
    // helpers: has_fills(), is_terminal(), is_working()
}
```

`Lifecycle` (flat enum — `view.hpp`): `SubmittingPending | Working | Closing{OpKind} |
Closed{ClosedReason} | UnknownStatus | SubmitRejected{retryable, message}`.
`OpKind = { Cancel, Modify }`. `ClosedReason = { Filled, Canceled, Rejected, Replaced,
OperationRejected, Other }`.

### `Delta` (the change stream — `event.hpp`)

Every variant is a **fact that already happened** (snapshot updated **before** the delta is
delivered). The stream is an optimization, never the source of truth — but it carries facts a
snapshot diff destroys (e.g. `FillAdded{delta, cumulative}`). Variants:
`OrderUpserted{key}`, `FillAdded{key, delta, cumulative}`, `OrderClosed{key, status}`,
`OrderSubmitted{key}`, `OrderConfirmed{key}`, `SubmitFailed{key, message}`,
`OpSubmitted{key, kind}`, `HoldingsUpdated`, `PriceUpdated{symbol}`, `Stopped`.

---

## 2. The `StateHandle` API (`state_handle.hpp`)

`StateHandle` spawns and owns exactly one reconciler `std::jthread` (pimpl: `Impl` owns the
jthread + the moved-in `TossClient` + the account-scoped `AccountClient` + the atomic snapshot +
the command/delta queues). Move-only; destructor requests stop and joins (no leaked thread).

```cpp
static StateHandle spawn(TossClient client, std::int64_t account_seq,
                         std::vector<std::string> watch_symbols, SchedulerConfig cfg = {});

std::shared_ptr<const Snapshot> snapshot() const;  // wait-free per-frame read
void                            set_selected(std::string symbol);
void                            submit_order(OrderCreateRequest req);   // optimistic
void                            cancel_order(std::string order_id);     // optimistic
void                            refresh();          // pull next poll forward
std::vector<Delta>              drain_deltas();      // FIFO since last drain
void                            shutdown();          // request_stop + join (also in dtor)
~StateHandle();                                      // joins the reconciler thread
```

```cpp
struct SchedulerConfig {                 // adaptive cadence tiers (reconciler.md §7, §10)
    std::uint32_t in_flight_ms = 400;    // Hot:     op in flight or PARTIAL_FILLED
    std::uint32_t open_ms      = 1000;   // Working: ≥1 open order, none mid-op
    std::uint32_t idle_ms      = 5000;   // Idle:    nothing tracked, demand exists
};
```

Lifetime: `spawn` takes `TossClient` **by value** (moves it into `Impl`), so the borrowed
`AccountClient`'s parent always outlives every call. The reconciler is the **single writer** of
`ProjectedState`/`Snapshot`; UI threads only `snapshot()` (read) and enqueue commands.

---

## 3. File ownership (who implements what)

| File | Owns |
|---|---|
| `libs/state/include/toss/state/view.hpp` | `OrderKey`, `Lifecycle`, `OpKind`, `ClosedReason`, `OrderView` + `lifecycle_for`. **Type contract — frozen.** |
| `libs/state/include/toss/state/event.hpp` | `Delta` tagged union. **Type contract — frozen.** |
| `libs/state/include/toss/state/projected_state.hpp` | `ProjectedState` + the eight fold signatures + read helpers. **Centerpiece contract.** |
| `libs/state/include/toss/state/snapshot.hpp` | `WatchRow`, `MarketView`, `Snapshot`. **UI read contract.** |
| `libs/state/include/toss/state/state_handle.hpp` | `SchedulerConfig`, `StateHandle` public API. **UI write contract.** |
| `libs/state/src/view.cpp` | FSM owner: `lifecycle_for`, `OrderKey::str`, `OrderView` helpers (fsm.md §1, §5). |
| `libs/state/src/projected_state.cpp` | **FSM owner**: the pure, terminal-latched fold (fsm.md §2–6). Replay-tested in isolation; no threads, no I/O. |
| `libs/state/src/state_handle.cpp` | **Reconciler owner**: the jthread loop — command drain, inline `AccountClient`/`TossClient` I/O, OPEN sweep + drop-detection, publish-before-notify, adaptive cadence, demand leases (reconciler.md §1–8). |

The headers are the contract: `projected_state.cpp` (pure fold) and `state_handle.cpp`
(reconciler/threading) are the two implementation seams, and they are independently testable —
the fold has zero thread/I/O dependencies.

### Skeleton deviation (implementer note)

`reconciler.md §2` specifies the ArcSwap analog `std::atomic<std::shared_ptr<const Snapshot>>`.
The current Apple libc++ toolchain lacks the C++20 atomic-shared-ptr specialization, so the
skeleton's `Impl::published` uses a short-held mutex placeholder. The public API is unchanged;
implementers swap in the atomic (or `std::atomic_load`/`store` on the `shared_ptr`) with no
header change.
