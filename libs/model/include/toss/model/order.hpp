#pragma once
// ORDERS GROUP. Order response DTOs + enums. Wire-exact reference: docs/spec/orders.md.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"  // Side, Currency

namespace toss {

/// Open enum: order type. Wire LIMIT/MARKET.
struct OrderType {
    std::string wire;
};

/// Open enum: time in force (RESPONSE superset incl. OPG). Wire DAY/CLS/OPG.
struct TimeInForce {
    std::string wire;
};

/// Open enum: per-order FSM status. Wire PENDING/FILLED/CANCELED/... (preserve unknown).
struct OrderStatus {
    std::string wire;
};

/// Query-param filter for orders() list. as_wire() → OPEN/CLOSED.
enum class OrderListFilter { Open, Closed };

constexpr std::string_view to_string(OrderListFilter f) noexcept {
    return f == OrderListFilter::Open ? "OPEN" : "CLOSED";
}

/// Nested execution detail of an Order.
struct OrderExecution {
    Decimal filled_quantity;                    // wire: filledQuantity ("0" if none)
    std::optional<Decimal> average_filled_price;  // wire: averageFilledPrice
    std::optional<Decimal> filled_amount;         // wire: filledAmount
    std::optional<Decimal> commission;            // wire: commission
    std::optional<Decimal> tax;                   // wire: tax
    std::optional<DateTime> filled_at;            // wire: filledAt
    std::optional<std::string> settlement_date;   // wire: settlementDate (YYYY-MM-DD)
};

/// One order, from GET /orders and GET /orders/{id}.
struct Order {
    std::string order_id;               // wire: orderId
    std::string symbol;                 // wire: symbol (plain string here)
    Side side = Side::Buy;              // wire: side
    OrderType order_type;               // wire: orderType
    TimeInForce time_in_force;          // wire: timeInForce
    OrderStatus status;                 // wire: status
    std::optional<Decimal> price;       // wire: price (None for MARKET)
    Decimal quantity;                   // wire: quantity
    std::optional<Decimal> order_amount;  // wire: orderAmount (amount-based US market buys)
    Currency currency = Currency::Krw;  // wire: currency
    DateTime ordered_at;                // wire: orderedAt
    std::optional<DateTime> canceled_at;  // wire: canceledAt
    OrderExecution execution;           // wire: execution
};

/// Result of create_order.
struct OrderResponse {
    std::string order_id;                        // wire: orderId
    std::optional<std::string> client_order_id;  // wire: clientOrderId (echoes request)
};

/// Result of modify_order / cancel_order. Note: orderId is a NEW id.
struct OrderOperationResponse {
    std::string order_id;  // wire: orderId (new id)
};

/// Result of orders() list.
struct PaginatedOrderResponse {
    std::vector<Order> orders;                 // wire: orders
    std::optional<std::string> next_cursor;    // wire: nextCursor
    bool has_next = false;                     // wire: hasNext
};

void from_json(const nlohmann::json& j, OrderType& v);
void from_json(const nlohmann::json& j, TimeInForce& v);
void from_json(const nlohmann::json& j, OrderStatus& v);
void from_json(const nlohmann::json& j, OrderExecution& v);
void from_json(const nlohmann::json& j, Order& v);
void from_json(const nlohmann::json& j, OrderResponse& v);
void from_json(const nlohmann::json& j, OrderOperationResponse& v);
void from_json(const nlohmann::json& j, PaginatedOrderResponse& v);

}  // namespace toss
