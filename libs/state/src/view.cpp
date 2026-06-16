// toss::state — OrderView / Lifecycle helpers (port of core/view.rs; fsm.md §1, §5).
#include "toss/state/view.hpp"

namespace toss::state {

std::string OrderKey::str() const {
    // Stable, collision-free string form: Local → "L<n>", Server → "S<id>".
    // The "L"/"S" prefix keeps the two key spaces disjoint (a server id could
    // otherwise be a bare integer string colliding with a local id).
    if (tag == Tag::Server) {
        return "S" + server;
    }
    return "L" + std::to_string(local);
}

Lifecycle lifecycle_for(const OrderStatus& status, bool optimistic) {
    // fsm.md §1 "lifecycle_for(status, optimistic) exact logic". `optimistic`
    // wins unconditionally, mirroring the Rust slice.
    if (optimistic) {
        return Lifecycle{Lifecycle::Tag::SubmittingPending};
    }

    const std::string& s = status.wire;
    Lifecycle lc;
    if (s == "PENDING" || s == "PARTIAL_FILLED") {
        lc.tag = Lifecycle::Tag::Working;
    } else if (s == "PENDING_CANCEL") {
        lc.tag = Lifecycle::Tag::Closing;
        lc.op = OpKind::Cancel;
    } else if (s == "PENDING_REPLACE") {
        lc.tag = Lifecycle::Tag::Closing;
        lc.op = OpKind::Modify;
    } else if (s == "FILLED") {
        lc.tag = Lifecycle::Tag::Closed;
        lc.reason = ClosedReason::Filled;
    } else if (s == "CANCELED") {
        lc.tag = Lifecycle::Tag::Closed;
        lc.reason = ClosedReason::Canceled;
    } else if (s == "REJECTED") {
        lc.tag = Lifecycle::Tag::Closed;
        lc.reason = ClosedReason::Rejected;
    } else if (s == "REPLACED") {
        lc.tag = Lifecycle::Tag::Closed;
        lc.reason = ClosedReason::Replaced;
    } else if (s == "CANCEL_REJECTED" || s == "REPLACE_REJECTED") {
        lc.tag = Lifecycle::Tag::Closed;
        lc.reason = ClosedReason::OperationRejected;
    } else {
        // Unknown(raw) — kept polled, shown verbatim.
        lc.tag = Lifecycle::Tag::UnknownStatus;
        lc.message = s;
    }
    return lc;
}

bool OrderView::has_fills() const noexcept {
    // fsm.md §5: filled is always order.execution.filled_quantity; test > 0 exactly.
    return !filled_quantity.is_zero() && filled_quantity > Decimal::from_int(0);
}

bool OrderView::is_terminal() const noexcept {
    // fsm.md §1: terminality is purely matches!(lifecycle, Closed{..}).
    return lifecycle.tag == Lifecycle::Tag::Closed;
}

bool OrderView::is_working() const noexcept {
    return lifecycle.tag == Lifecycle::Tag::Working ||
           lifecycle.tag == Lifecycle::Tag::Closing;
}

}  // namespace toss::state
