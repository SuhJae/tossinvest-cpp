# ORDER FSM Specification (for C++ port)

Source of truth:
- `tossinvest-rust/DESIGN.md` §2 (states / transition table / diagram / guard codes)
- `tossinvest-state-0.1.0/src/core/state.rs` (`observe_order`, latching, re-key)
- `tossinvest-state-0.1.0/src/core/view.rs` (`Lifecycle`, `ClosedReason`, `OrderView`, `OrderLinks`, `lifecycle_for`)
- `tossinvest-state-0.1.0/src/core/event.rs` (`Delta`, `OrderKey`, `OpKind`)

This document describes **two layers**:
1. The wire-level `OrderStatus` state machine (server-driven, observed by polling — the client never drives the broker).
2. The flat `Lifecycle` projection a renderer matches on, plus the `Delta` facts emitted on each store mutation.

The implementation is an **observer**, not a driver: it only watches transitions via polling. The transition table is for observability/validation, not gating. The server's `already-*` guard codes are the real enforcement.

---

## 1. OrderStatus (the wire state machine)

Open enum — `Unknown(String)` preserves any value the spec does not define. There are 10 defined values plus the unknown tail.

| OrderStatus | Meaning | Terminal | Group | Carries partial fills? | Lifecycle (flat) |
|---|---|:---:|:---:|:---:|---|
| `PENDING` | Accepted, awaiting execution | no | OPEN | moves to PARTIAL_FILLED | `Working` |
| `PARTIAL_FILLED` | Some qty filled, rest working (`0 < filled < qty`) | no | OPEN | yes | `Working` |
| `PENDING_CANCEL` | Cancel accepted, awaiting broker | no | OPEN | possible | `Closing{kind: Cancel}` |
| `PENDING_REPLACE` | Modify accepted, awaiting broker | no | OPEN | possible | `Closing{kind: Modify}` |
| `FILLED` | Fully filled (`filled == qty`) | **yes** | CLOSED | full | `Closed{reason: Filled}` |
| `CANCELED` | Cancel complete | **yes** | CLOSED | possible | `Closed{reason: Canceled}` |
| `REJECTED` | Rejected by broker | **yes** | CLOSED | possible | `Closed{reason: Rejected}` |
| `REPLACED` | Modify accepted; original superseded | **yes** (for original) | CLOSED | possible | `Closed{reason: Replaced}` |
| `CANCEL_REJECTED` | Cancel rejected; sibling record, original reverts | **yes** (marker) | CLOSED | n/a | `Closed{reason: OperationRejected}` |
| `REPLACE_REJECTED` | Modify rejected; sibling record, original reverts | **yes** (marker) | CLOSED | n/a | `Closed{reason: OperationRejected}` |
| `Unknown(raw)` | A status the spec does not define | no (kept polled) | — | — | `UnknownStatus` |

- **OPEN group** = `{PENDING, PARTIAL_FILLED, PENDING_CANCEL, PENDING_REPLACE}`.
- **CLOSED group** = everything else. (`GET /orders?status=CLOSED` currently returns `400 closed-not-supported`; closed orders are fetched individually via `GET /orders/{id}`.)
- `Unknown` has **no group** — do not guess; render verbatim and keep polling.

### Flat Lifecycle classification (`Lifecycle` enum)

The renderer-facing enum (`view.rs`). Two additional states exist that are **not** derivable from a wire `OrderStatus` alone — they come from store-side optimistic/failure handling:

- `SubmittingPending` — optimistic row, no server confirmation yet. (Set on `submit_optimistic`; not produced by `lifecycle_for` unless `optimistic == true`.)
- `Working` — `PENDING` or `PARTIAL_FILLED`.
- `Closing { kind: OpKind }` — `PENDING_CANCEL` → `kind=Cancel`; `PENDING_REPLACE` → `kind=Modify`. Also set optimistically by `op_submitted` before the next observe.
- `Closed { reason: ClosedReason }` — terminal (see mapping below).
- `UnknownStatus` — `OrderStatus::Unknown(_)`.
- `SubmitRejected { message }` — set by `submit_failed`; the server rejected the submission outright. Not a wire status.

`ClosedReason`: `Filled | Canceled | Rejected | Replaced | OperationRejected | Other`.
`OperationRejected` covers both `CANCEL_REJECTED` and `REPLACE_REJECTED`. `Other` is a fallback (`closed_reason()` returns it for any status whose `lifecycle_for` is not `Closed`).

**`lifecycle_for(status, optimistic)` exact logic:**
```
if optimistic            -> SubmittingPending
PENDING | PARTIAL_FILLED -> Working
PENDING_CANCEL           -> Closing{Cancel}
PENDING_REPLACE          -> Closing{Modify}
FILLED                   -> Closed{Filled}
CANCELED                 -> Closed{Canceled}
REJECTED                 -> Closed{Rejected}
REPLACED                 -> Closed{Replaced}
CANCEL_REJECTED          -> Closed{OperationRejected}
REPLACE_REJECTED         -> Closed{OperationRejected}
Unknown(_)               -> UnknownStatus
```
`OrderView::is_terminal()` is defined purely as `matches!(lifecycle, Closed{..})` — terminality is a property of the **lifecycle**, derived from status.

---

## 2. Legal transition table (wire `OrderStatus`)

`prev` = the state held immediately before `PENDING_CANCEL`/`PENDING_REPLACE` (`PENDING` or `PARTIAL_FILLED`).

| From | Event | To | Notes |
|---|---|---|---|
| ∅ | create accepted | `PENDING` | server `orderId` in `OrderResponse` |
| ∅ | broker reject at entry | `REJECTED` | `filled == 0` |
| `PENDING` | partial fill | `PARTIAL_FILLED` | |
| `PENDING` | full fill | `FILLED` | |
| `PARTIAL_FILLED` | partial fill | `PARTIAL_FILLED` | self-loop, `filled` grows |
| `PARTIAL_FILLED` | full fill | `FILLED` | |
| `PENDING` / `PARTIAL_FILLED` | cancel request | `PENDING_CANCEL` | new `orderId` minted |
| `PENDING` / `PARTIAL_FILLED` | modify request | `PENDING_REPLACE` | new `orderId` minted |
| `PENDING_CANCEL` | cancel ack | `CANCELED` | `canceledAt` set; fills retained |
| `PENDING_CANCEL` | cancel **nack** | `prev` | original reverts; `+CANCEL_REJECTED` sibling |
| `PENDING_CANCEL` | full fill (race) | `FILLED` | fill beats the cancel |
| `PENDING_REPLACE` | replace ack | `REPLACED` | replacement works under the new id |
| `PENDING_REPLACE` | replace **nack** | `prev` | original reverts; `+REPLACE_REJECTED` sibling |
| `PENDING` / `PARTIAL_FILLED` | EOD expiry (DAY) | `CANCELED` | unfilled remainder auto-canceled |
| `PENDING` / `PARTIAL_FILLED` | close auction (CLS/LOC, US) | `FILLED` | |

### Terminal latch (which observations latch / are ignored)

`observe_order` (state.rs lines 70-120):
- If the server id is **already tracked and its view `is_terminal()`** → return immediately with **no deltas** (`Vec::new()`). This is the **monotone terminal latch**: late or duplicate observations of a closed order are dropped, so sweep-drop vs op-fetch vs sync-error races are order-independent no-ops.
- Otherwise the view `absorb`s the new `order` and `revision += 1`. Deltas are computed (see §4).
- A non-terminal observation that changes **nothing observable** (no fill increase, same status) also returns `Vec::new()` (no generation bump).
- First-ever sighting of a server id inserts a new `OrderView`, indexes it, and always emits at least `OrderUpserted`; if the first sighting is already terminal, also `OrderClosed`.

`generation` is bumped (by 1) **iff** the produced delta list is non-empty (`bump`).

Note: the sibling-record / revert / replacement-relink behaviors in the transition table are **wire-level facts**; this `core/state.rs` slice does not auto-spawn sibling records — it observes each `Order` independently and latches each terminal. The reconciler (out of scope of this file) feeds those orders in.

---

## 3. OrderKey and the re-key-on-confirm rule

```
enum OrderKey { Local(u64), Server(OrderId) }   // OrderId is an opaque server token (String newtype)
```
- `Local(u64)` — a pre-confirmation placeholder id minted by the store for an optimistic row.
- `Server(OrderId)` — a server-issued order id.
- `OrderKey::server_id()` → `Some(&id)` for `Server`, `None` for `Local`.

**Re-key on confirm** (`confirm(local_id, server_id)`, state.rs lines 150-171):
1. If `server_id` is **already in `server_index`** (a sweep arrived first): remove the `Local` row, emit `OrderConfirmed { key: Server(server_id) }`. (Drops the duplicate optimistic placeholder; the server-keyed row already exists.)
2. Else if the `Local` row exists: move it out, set `view.key = Server(server_id)`, `view.server_id = Some(server_id)`, `view.optimistic = false`, recompute `view.lifecycle = lifecycle_for(status, optimistic=false)`, `revision += 1`, insert into `server_index` and `orders` under the `Server` key, emit `OrderConfirmed { key: Server }`.
3. Else (no local row): no-op, `Vec::new()`.

A single logical order may span many server ids over its life (root id; modify/cancel mint a new op id; `*_REJECTED` sibling / `REPLACED` replacement ids). `OrderLinks { replaced_by: Option<OrderId>, replaces: Option<OrderId> }` stitches the replaced↔replacement relationship. The `server_index: HashMap<OrderId, OrderKey>` is the private routing table from any server id to its key.

`open_server_ids()` returns the server ids of all tracked orders that are **non-terminal AND non-optimistic** AND have a `server_id` — the driver diffs this set against an OPEN sweep to detect drops needing a terminal fetch.

---

## 4. Delta emitted on each change (exact `Delta` variants)

`Delta` is `#[non_exhaustive]`. The **actual implemented variant names** (event.rs) differ from the idealized names in the prompt; the mapping is given. Every variant is a fact that already happened — the snapshot is updated **before** the delta is delivered.

| Implemented Delta | Fields | Prompt-name correspondence | Emitted by / when |
|---|---|---|---|
| `OrderUpserted` | `{ key }` | OrderUpserted | `observe_order`: first sighting of a server id; or a tracked non-terminal order whose `status` changed |
| `FillAdded` | `{ key, delta: String, cumulative: String }` | Filled{delta_qty, total} | `observe_order`: when `execution.filled_quantity` strictly increased — `delta = new − prev`, `cumulative = new` |
| `OrderClosed` | `{ key, status: OrderStatus }` | Closed{reason} | `observe_order`: when an order's new `status.is_terminal()` (either first-sight-terminal, or a status change into a terminal status) |
| `OrderSubmitted` | `{ key }` | OptimisticAdded | `submit_optimistic`: a `Local` optimistic row inserted |
| `OrderConfirmed` | `{ key }` | Confirmed{rekey local->server} | `confirm`: optimistic row re-keyed Local→Server (or duplicate dropped) |
| `SubmitFailed` | `{ key, message: String }` | SubmitFailed | `submit_failed`: server rejected the submission; sets `lifecycle = SubmitRejected{message}` |
| `OpSubmitted` | `{ key, kind: OpKind }` | OpSubmitted | `op_submitted`: in-flight cancel/modify recorded; if non-terminal sets `lifecycle = Closing{kind}` |
| `HoldingsUpdated` | (unit) | HoldingsChanged | `update_holdings` |
| `PriceUpdated` | `{ symbol: String }` | PriceTick | `price_tick` |
| `Stopped` | (unit) | ReconcilerStopped | `stop` (once; idempotent — second call is a no-op) |

Notes on emission order within `observe_order` for a tracked order that changed:
1. If `new_filled > prev_filled` → push `FillAdded` first.
2. If `status != prev_status` → push `OrderUpserted`; and if the new status is terminal, push `OrderClosed` after it.
3. If status unchanged and no fill delta → return empty (no generation bump).

There is **no** standalone "Filled" transition delta and **no** explicit `Confirmed{rekey}` payload carrying both ids — the re-key is encoded by the `key` of `OrderConfirmed` being a `Server` key while the prior `OrderSubmitted` carried the `Local` key. Optimistic/closing lifecycle hints (`SubmittingPending`, `Closing`) live on the `OrderView`, not as separate deltas.

---

## 5. Fills are read from execution, never inferred

`filled` on `OrderView` is **always** `order.execution.filled_quantity` — set in `OrderView::from_order` and `OrderView::absorb`, and read in `observe_order` to compute `FillAdded`. It is never derived from `status` or from `quantity − remaining`.

Consequences for the port:
- Partial fills are **orthogonal to status**: `CANCELED` / `REJECTED` / `REPLACED` orders may carry fills. Read `execution.filledQuantity`; do not infer fills from the terminal status.
- `FillAdded.delta` / `.cumulative` are computed from the execution field across observations (`new − prev`, `new`), parsed as exact decimals (`parse_dec`, defaulting to `0` on parse failure). Snapshot diffing cannot recover a fill delta (3→5 could be one fill of 2 or two of 1), which is why `FillAdded` is a distinct fact.
- `OrderView::has_fills()` parses `filled` and tests `> 0`.
- Quantities and prices are kept as **exact decimal strings** in the view (`quantity`, `filled`, `price`), parsed to a decimal only for arithmetic. Do not use floating point for money/quantity in the port.

---

## 6. ProjectedState surface (for the port's store)

```
ProjectedState {
    orders: HashMap<OrderKey, OrderView>,
    holdings: Option<HoldingsOverview>,
    prices: HashMap<Symbol, PriceResponse>,
    generation: u64,                       // == count of applied (delta-producing) changes
    stopped: bool,
    server_index: HashMap<OrderId, OrderKey>,   // private routing
}
```
Mutators (each returns `Vec<Delta>` and bumps `generation` iff non-empty):
`observe_order`, `submit_optimistic`, `confirm`, `submit_failed`, `op_submitted`, `update_holdings`, `price_tick`, `stop`.
Read helpers: `open_server_ids()`, `closed_reason_of(key)`.

`OpKind = { Cancel, Modify }`.
