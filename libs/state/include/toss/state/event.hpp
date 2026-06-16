#pragma once
// toss::state — Delta facts emitted on each store mutation (port of core/event.rs).
//
// Spec: docs/spec/fsm.md §4 (exact Delta variants + emission order), §6 (OpKind).
//
// Every Delta is a FACT that already happened — the snapshot is updated BEFORE the
// delta is delivered (docs/spec/reconciler.md §2 publish-before-notify). A delta
// consumer that lags just re-pulls snapshot() and is exactly consistent, because
// generation == sequence. Deltas exist only to carry facts a snapshot diff destroys
// (e.g. FillAdded{delta, cumulative}: a 3→5 jump could be one fill of 2 or two of 1).
#include <string>

#include "toss/model/order.hpp"  // OrderStatus
#include "toss/state/view.hpp"   // OrderKey, OpKind

namespace toss::state {

/// A tagged union over the cases enumerated in fsm.md §4. Variant-specific payload
/// fields live flat on the struct and are only meaningful for their tag:
///
///   OrderUpserted  { key }                          first sighting / status changed
///   FillAdded      { key, delta, cumulative }        execution.filled_quantity grew
///   OrderClosed    { key, status }                   new status.is_terminal()
///   OrderSubmitted { key }                           optimistic Local row inserted
///   OrderConfirmed { key }                           Local→Server re-key on confirm
///   SubmitFailed   { key, message }                  sync submission rejected
///   OpSubmitted    { key, kind }                     in-flight cancel/modify recorded
///   HoldingsUpdated{ }                               holdings replaced
///   PriceUpdated   { symbol }                         price tick folded
///   Stopped        { }                               reconciler stopped (idempotent)
struct Delta {
    enum class Tag {
        OrderUpserted,
        FillAdded,
        OrderClosed,
        OrderSubmitted,
        OrderConfirmed,
        SubmitFailed,
        OpSubmitted,
        HoldingsUpdated,
        PriceUpdated,
        Stopped,
    } tag = Tag::OrderUpserted;

    OrderKey key;  // OrderUpserted/FillAdded/OrderClosed/OrderSubmitted/OrderConfirmed/SubmitFailed/OpSubmitted

    // FillAdded: exact decimal strings — delta = new − prev, cumulative = new.
    std::string delta;
    std::string cumulative;

    // OrderClosed: the terminal wire status that latched the close.
    OrderStatus status;

    // SubmitFailed: the server's rejection message.
    std::string message;

    // OpSubmitted: which in-flight operation.
    OpKind kind = OpKind::Cancel;

    // PriceUpdated: the symbol whose price ticked.
    std::string symbol;
};

}  // namespace toss::state
