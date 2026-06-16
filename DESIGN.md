# tossinvest-cpp — Architecture

A C++23 client SDK for the **Toss Securities (토스증권) Open API** — a faithful port of
[`tossinvest-rust`](https://github.com/SuhJae/tossinvest-rust). This document is the C++
counterpart to the rust [`DESIGN.md`](https://github.com/SuhJae/tossinvest-rust/blob/main/DESIGN.md);
it mirrors that design's decisions and re-expresses them in idiomatic, runtime-free C++. Where
the rust doc is the spec analysis, this one is the *port map*: same invariants, different
mechanisms (no async runtime; blocking client + one reconciler thread; `std::atomic<shared_ptr>`
instead of `arc-swap`).

The deep internal specs live under [`docs/spec/`](docs/spec/) and the boundary contracts under
[`docs/`](docs/); this file is the index that ties them together.

---

## 0. Orientation

| | |
|---|---|
| **Protocol** | Pure **REST** (no WebSocket/push). Base `https://openapi.tossinvest.com` |
| **Auth** | OAuth 2.0 **client_credentials** → `Authorization: Bearer {token}` |
| **Account scope** | Account/asset/order endpoints additionally require `X-Tossinvest-Account: {accountSeq}` |
| **Money on the wire** | **Decimals are JSON strings** — parsed to the exact `toss::Decimal`, never `double` |
| **Enums** | Open: clients MUST tolerate unknown values; the raw wire string is preserved |
| **Envelopes** | Success `{ "result": T }`; error `{ "error": {...} }` — decode by HTTP status |
| **Toolchain** | C++23, CMake + vcpkg; deps: `cpr` (HTTP), `nlohmann::json`, `Catch2` (test) |
| **Namespace / targets** | `namespace toss`; libs `toss::model` → `toss::client` → `toss::state` |

---

## 1. Layering (model → client → state)

One-directional dependency stack, mirroring the rust crate split and the family layer taxonomy:

```
toss::model   L0    pure data — no I/O, no threads. Decimal, open enums, newtypes,
   ▲                {result}/{error} envelopes, all 5 domains, OrderCreateRequest oneOf,
   │                OrderStatus + predicates, full ErrorCode table.  (nlohmann from_json/to_json)
toss::client  L1–3  blocking REST client. TossClient + AccountClient handle. OAuth2 token store,
   ▲                per-group TokenBucket rate limiter, {result}/{error} status-split decode,
   │                full typed endpoint surface. Returns Result<T> (no exceptions cross the boundary).
toss::state   L4–5  stateful/observable layer. ONE reconciler std::jthread centralizes polling;
                    immutable Snapshot via atomic<shared_ptr> + a Delta stream; optimistic order
                    rows; adaptive cadence; demand-gated leases; on-demand refresh.
```

- **L0 model** has zero dependencies beyond `nlohmann::json` and is replay/round-trip-testable.
- **L1–3 client** is *blocking and synchronous* — the deliberate divergence from rust's async
  `Transport` trait. Every method returns `toss::Result<T>`; errors are values, not exceptions.
  The transport surface is frozen in `client_impl.hpp` (`token()`, `get_result`, `post_result`,
  `detail::decode`) — see [`docs/CONTRACT-client.md`](docs/CONTRACT-client.md).
- **L4–5 state** is strictly **additive**: every unit of work it performs is a 1:1 call into the
  unchanged L1–3 client through the same shared rate limiters. A CLI can depend on `toss::client`
  alone and never know L4 exists.

Detail: per-domain wire-key references in [`docs/spec/market.md`](docs/spec/market.md),
[`docs/spec/account.md`](docs/spec/account.md), [`docs/spec/orders.md`](docs/spec/orders.md).

---

## 2. The exact-decimal `Decimal`

Money and quantities are **JSON strings** on the wire (`format: decimal`); `double` is never used
for them. `toss::Decimal` (`libs/model/include/toss/model/decimal.hpp`) is a dependency-free
fixed-point type: an `int64` mantissa plus a decimal `scale`, value `= unscaled · 10^(-scale)`.

- Parsed from / serialized to the exact textual form (`parse` / `str` round-trip); arithmetic
  widens to `__int128` intermediates to avoid overflow.
- `to_double()` exists but is **explicitly lossy — UI/charts only, never money math.**
- A wrong wire key silently yields empty data, so every key is treated as load-bearing; rates are
  **ratios** (`"0.1077"` = 10.77%), not percentages — do not multiply by 100.

This is the C++ analog of rust's `rust_decimal`-backed `Dec` (with `Ratio`/`Percent`/`IntQty`
discipline carried over as the same string-on-the-wire rule).

---

## 3. The `{result}`/`{error}` envelope + camelCase wire

Every 2xx body is `{ "result": T }`; every 4xx/5xx body is `{ "error": {...} }`. They are mutually
exclusive — **decode by HTTP status, never try both** (cross-cutting rule from rust DESIGN §1).

In the port the split lives in `Impl::unwrap` behind the two frozen transport helpers:
- transport failure → `ErrorKind::Network`
- unparseable body → `ErrorKind::Decode`
- 2xx with no `result` key → `ErrorKind::Decode`
- 2xx → returns `body.at("result")`, then `detail::decode<T>` runs the typed `from_json`
- non-2xx → `ErrorKind::Api` (uses `error.message` when present)

**camelCase wire keys** are load-bearing: every model `from_json`/`to_json` maps `snake_case`
C++ fields to their exact lowerCamelCase JSON keys (rust's `#[serde(rename_all="camelCase")]`).
**Open enums** preserve the raw wire string in an `Unknown` tail rather than erroring; **nullable
is meaningful** (only specific fields are optional — e.g. US holdings have no tax, `usd` bucket is
null with no overseas position). Full conventions in [`docs/spec/account.md`](docs/spec/account.md) §0.

---

## 4. OAuth2 + token store + rate limiter (L1–3)

- **OAuth2 client_credentials.** `Impl::token()` returns a valid bearer, refreshing via
  `POST /oauth2/token` when stale. Proactive refresh (skew before expiry) + single-flight so a
  burst of callers triggers exactly one token fetch; reactive-401 invalidate. The token fetch
  bypasses the auth layer (no recursion) and is itself rate-limited in the `AUTH` group.
- **Token store** holds the cached bearer + expiry behind the synchronous client; credentials
  config lives in `libs/client/include/toss/client/{credentials,config}.hpp`.
- **Account header is unforgettable.** Account-scoped endpoints exist *only* on
  `AccountClient` (a copyable, non-owning handle from `TossClient::account(seq)`); every such
  method passes `account_seq_` to the transport helper, which injects
  `X-Tossinvest-Account: {seq}` centrally — so `400 account-header-required` is structurally
  unreachable. See [`docs/CONTRACT-client.md`](docs/CONTRACT-client.md) §2.
- **Rate limiter.** One `toss::TokenBucket` per rate-limit group, seeded from the published TPS
  table (`AUTH`=5, `MARKET_DATA`=10, `ORDER`=6, `ORDER_HISTORY`=5, …), acquired before each
  request (proactive shaping). The 09:00–09:10 KST peak window (6→3) is shaped from the clock;
  header-authoritative `X-RateLimit-*` / `Retry-After` corrections (AIMD) are the L5 extension.
  **Safety rule:** a `POST /orders` without `clientOrderId` is non-idempotent and is **never
  auto-retried** (a blind retry could double-order). The state layer shares these same buckets —
  it has no privileged network path.

---

## 5. The order FSM (lifecycle classification + terminal latch + deltas)

The centerpiece. Full detail in [`docs/spec/fsm.md`](docs/spec/fsm.md); summary here.

**Two distinct concepts, never conflated:** the per-record wire `OrderStatus` (10 values + an
`Unknown` tail — the *real* state machine) vs. the coarse `OPEN`/`CLOSED` lifecycle group (a
derived predicate, a different value space). The client is an **observer, not a driver**: it only
watches transitions by polling; it never gates calls on the table — the server's `already-*`
guard codes are the real enforcement, and unknown statuses must be tolerated.

- **Lifecycle classification.** `lifecycle_for(status, optimistic)` projects the wire status onto
  the flat renderer enum `Lifecycle = { SubmittingPending | Working | Closing{OpKind} |
  Closed{ClosedReason} | UnknownStatus | SubmitRejected{retryable,message} }`. `Working` =
  PENDING/PARTIAL_FILLED; `Closing` = PENDING_CANCEL/PENDING_REPLACE; the four terminals + the two
  `*_REJECTED` markers map to `Closed{...}`; `Unknown` → `UnknownStatus` (rendered verbatim, kept
  polled — `group()` returns nullopt, never guess). `SubmittingPending`/`SubmitRejected` are
  store-side optimistic/failure states, not wire statuses.
- **Terminal latch (monotone).** Once an `OrderView` is terminal, `observe_order` ignores
  late/duplicate terminal observations and returns no deltas — so sweep-drop vs op-fetch vs
  sync-error races are order-independent no-ops. `generation` bumps **iff** the fold produced a
  non-empty delta list.
- **Fills are orthogonal to status** and read **only** from `execution.filled_quantity` (never
  inferred). CANCELED/REJECTED/REPLACED may carry fills.
- **Re-key on confirm.** One logical order spans many server ids (a `Local` optimistic row →
  `Server` root on confirm; modify/cancel mint a *new* id; `*_REJECTED` sibling / `REPLACED`
  replacement). `OrderKey = { Local(u64) | Server(string) }`; a private `server_index` routes any
  id to its key; `OrderLinks` stitches replaced↔replacement.
- **Deltas.** Every `Delta` is a *fact that already happened* — `OrderUpserted`, `FillAdded{delta,
  cumulative}`, `OrderClosed{status}`, `OrderSubmitted`, `OrderConfirmed`, `SubmitFailed`,
  `OpSubmitted{kind}`, `HoldingsUpdated`, `PriceUpdated`, `Stopped`. Deltas carry facts a snapshot
  diff destroys (3→5 can't recover one fill of 2 vs two of 1), which is why they exist alongside
  the snapshot.

The pure fold (`ProjectedState::observe_order` + the seven sibling mutators) has zero thread/I/O
dependencies and is replay-tested in isolation. Type contract in
[`docs/CONTRACT-state.md`](docs/CONTRACT-state.md) §1.

---

## 6. The reconciler + immutable Snapshot via atomic `shared_ptr`

The UI does **not** poll. ONE background reconciler `std::jthread` centralizes all polling on the
blocking client; N subscribers share that one loop. Full detail in
[`docs/spec/reconciler.md`](docs/spec/reconciler.md).

- **Single writer.** Only the reconciler thread mutates `ProjectedState` and publishes; it also
  performs all network I/O *inline* (the divergence from rust's detached `tokio::spawn` tasks — a
  blocking client means one thread is both the only writer and the only caller, which is simpler
  and still single-writer). UI threads only enqueue commands (MPSC `std::deque` + condvar) and
  read snapshots. `std::stop_token` / `std::stop_callback` drive graceful shutdown; the dtor
  requests stop and joins → no leaked thread.
- **The wait-free read primitive.** Published state is held in
  `std::atomic<std::shared_ptr<const Snapshot>>` — the C++20 ArcSwap analog. `snapshot()` is one
  acquire-load + refcount bump: wait-free, allocation-free, immutable-once-published. The
  reconciler folds into a *private* mutable `write_` copy, then makes a fresh
  `make_shared<const>` and stores it.
- **Publish-before-notify (load-bearing invariant).** `apply(fold)` runs the pure fold, bumps
  `generation = ++sequence` (so `seq == snapshot.generation`), `store()`s the new immutable
  snapshot **first**, *then* notifies subscribers. A lagged delta consumer just re-pulls
  `snapshot()` and is exactly consistent — the snapshot is always authoritative; the stream is an
  optimization with a defined recovery.
- **Both read primitives.** (a) the wait-free `snapshot()` for immediate-mode UIs (egui/iced,
  60 fps); (b) a runtime-free `Subscriber` registry / bounded `DeltaReceiver` queue (lag →
  re-snapshot) for event-driven UIs (Tauri/SSE/TUI).
- **The cheap engine.** `GET /orders?status=OPEN` returns every working order in one unpaginated
  page → one periodic call reveals all transitions. `status=CLOSED` is `400`, so a terminal status
  is captured **only** when an order drops out of the sweep set (set difference is the sole
  terminal-fetch trigger → one `get_order(id)`); the monotone latch makes retries safe.
- **Adaptive cadence + control plane.** Hot (~400 ms, op in flight / PARTIAL_FILLED) / Working
  (~1 s) / Idle (~5 s) / Stopped (parked), clamped so the sweep never demands faster than the
  group's effective TPS. Optimistic create/cancel mutate the projection immediately;
  post-mutation auto-kick re-polls the affected order; `refresh(target)` resolves at fold-time;
  cross-resource invalidation is a coalesced, demand-gated `holdings_dirty` flag (freshness, not
  consistency). API surface in [`docs/CONTRACT-state.md`](docs/CONTRACT-state.md) §2.

> **Skeleton note:** if the host libc++ lacks the C++20 `atomic<shared_ptr>` specialization, a
> short-held mutex (or `std::atomic_load/store` on the `shared_ptr`) is a drop-in placeholder with
> no public-API change.

---

## 7. Supporting documents

| Document | Scope |
|---|---|
| [`docs/spec/fsm.md`](docs/spec/fsm.md) | Order FSM: `OrderStatus`, transition table, terminal latch, re-key, `Lifecycle`, `Delta` variants, fills-from-execution |
| [`docs/spec/reconciler.md`](docs/spec/reconciler.md) | Threading model, publish-before-notify, OPEN sweep + drop-detection, command queue, adaptive cadence, refresh, `StateHandle` API |
| [`docs/spec/market.md`](docs/spec/market.md) | Market-data / stock / market-info wire-exact field reference |
| [`docs/spec/account.md`](docs/spec/account.md) | Holdings / buying-power / commissions wire-exact reference + cross-cutting conventions |
| [`docs/spec/orders.md`](docs/spec/orders.md) | Order request/response wire-exact reference (`oneOf` create, modify KR/US asymmetry) |
| [`docs/CONTRACT-client.md`](docs/CONTRACT-client.md) | L1–3 transport surface, `AccountClient` account scoping, per-group file ownership |
| [`docs/CONTRACT-state.md`](docs/CONTRACT-state.md) | L4 `Snapshot`/`Delta` shapes, `StateHandle` API, state file ownership |

---

*A faithful C++23 port of `tossinvest-rust` (spec 1.0.3). Same invariants — exact decimals,
open enums, status-split envelopes, observer-only FSM, monotone terminal latch,
publish-before-notify — re-expressed without an async runtime.*
