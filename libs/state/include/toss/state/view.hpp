#pragma once
// toss::state — renderer-facing order projection (port of tossinvest-state core/view.rs).
//
// Spec: docs/spec/fsm.md §1 (OrderStatus → Lifecycle), §3 (OrderKey + re-key),
//       docs/spec/reconciler.md §4 (condensed core types).
//
// An OrderView is the immutable, renderer-matchable shape of one tracked order.
// One logical order spans many server ids over its life: an optimistic Local row
// rekeys to a Server id on confirm; modify/cancel mint a new id. The store stitches
// them; this header only declares the per-row projection a UI matches on.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"  // Side, Currency
#include "toss/model/order.hpp"  // OrderStatus (open enum, raw wire preserved)

namespace toss::state {

/// The kind of in-flight operation against a working order (fsm.md §6).
/// `Cancel` ← PENDING_CANCEL, `Modify` ← PENDING_REPLACE.
enum class OpKind {
    Cancel,
    Modify,
};

/// Why a terminal order closed (fsm.md §1). `OperationRejected` covers both
/// CANCEL_REJECTED and REPLACE_REJECTED. `Other` is the fallback for any status
/// whose lifecycle is not Closed.
enum class ClosedReason {
    Filled,
    Canceled,
    Rejected,
    Replaced,
    OperationRejected,
    Other,
};

/// Order identity. An optimistic row starts `Local`, re-keys to `Server` on confirm
/// (fsm.md §3). `Local(u64)` is a store-minted placeholder; `Server` carries the
/// opaque server-issued order id.
struct OrderKey {
    enum class Tag { Local, Server } tag = Tag::Local;
    std::uint64_t local = 0;  // valid when tag == Local
    std::string server;       // valid when tag == Server (Order::order_id)

    static OrderKey from_local(std::uint64_t id) { return OrderKey{Tag::Local, id, {}}; }
    static OrderKey from_server(std::string id) {
        return OrderKey{Tag::Server, 0, std::move(id)};
    }

    /// `&server` for a Server key, `nullptr` for a Local key.
    const std::string* server_id() const noexcept {
        return tag == Tag::Server ? &server : nullptr;
    }

    /// Stable string form used as the ProjectedState::orders map key.
    std::string str() const;

    bool operator==(const OrderKey&) const = default;
};

/// The flat enum a renderer matches on (fsm.md §1 "Flat Lifecycle classification").
/// `op` is meaningful only for `Closing`; `reason` only for `Closed`; `message` for
/// `UnknownStatus` (raw wire) and `SubmitRejected`. `SubmittingPending` /
/// `SubmitRejected` are store-side states not derivable from a wire status alone.
struct Lifecycle {
    enum class Tag {
        SubmittingPending,  // optimistic local row, not yet confirmed
        Working,            // PENDING / PARTIAL_FILLED
        Closing,            // PENDING_CANCEL / PENDING_REPLACE (carries OpKind)
        Closed,             // FILLED / CANCELED / REJECTED / REPLACED / *_REJECTED
        UnknownStatus,      // OrderStatus::Unknown(raw) — kept polled, shown verbatim
        SubmitRejected,     // sync create/op failure (carries message)
    } tag = Tag::Working;

    OpKind op = OpKind::Cancel;            // valid when tag == Closing
    ClosedReason reason = ClosedReason::Other;  // valid when tag == Closed
    bool retryable = false;                // SubmitRejected hint
    std::string message;                   // UnknownStatus raw / SubmitRejected message
};

/// `lifecycle_for(status, optimistic)` — the pure status→lifecycle mapping (fsm.md §1).
/// `optimistic == true` always yields `SubmittingPending`. Defined in view.cpp.
Lifecycle lifecycle_for(const OrderStatus& status, bool optimistic);

/// The renderer-facing projection of one tracked order. Quantities and price are
/// kept as exact Decimals; `filled` is ALWAYS `order.execution.filled_quantity`
/// (never inferred from status — fsm.md §5).
struct OrderView {
    OrderKey key;
    std::optional<std::string> server_id;  // present once a Server id is known
    std::string symbol;
    Side side = Side::Buy;
    OrderStatus status;  // raw wire OrderStatus (open enum; unknown preserved)
    Lifecycle lifecycle;
    Decimal ordered_quantity;  // order.quantity
    Decimal filled_quantity;   // ALWAYS order.execution.filled_quantity
    std::optional<Decimal> price;
    Currency currency = Currency::Krw;
    bool optimistic = false;       // true for a not-yet-confirmed Local row
    std::uint64_t revision = 0;    // bumped on every absorb/confirm

    /// `filled_quantity > 0` (fsm.md §5: parsed exactly, never inferred).
    bool has_fills() const noexcept;
    /// `lifecycle.tag == Closed` (fsm.md §1: terminality is a lifecycle property).
    bool is_terminal() const noexcept;
    /// Working or Closing — an order the server may still transition.
    bool is_working() const noexcept;
};

}  // namespace toss::state
