#pragma once
// ORDERS GROUP. Order create/modify request bodies. Wire-exact reference: docs/spec/orders.md.
// These are SERIALIZED types (to_json), untagged on the wire.
#include <optional>
#include <string>
#include <variant>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"  // Side
#include "toss/model/order.hpp"  // OrderType

namespace toss {

/// Open enum: create-side time in force (UPPERCASE). Wire DAY/CLS (no OPG on create).
struct CreateTimeInForce {
    std::string wire;
};

/// Variant A: quantity-based create body (camelCase). Body IS this object directly.
struct OrderCreateQuantityBased {
    std::optional<std::string> client_order_id;          // wire: clientOrderId (omit when None)
    std::string symbol;                                  // wire: symbol
    Side side = Side::Buy;                               // wire: side
    OrderType order_type;                                // wire: orderType
    std::optional<CreateTimeInForce> time_in_force;      // wire: timeInForce (omit when None)
    Decimal quantity;                                    // wire: quantity (integer string)
    std::optional<Decimal> price;                        // wire: price (LIMIT only; omit when None)
    bool confirm_high_value_order = false;               // wire: confirmHighValueOrder (omit when false)
};

/// Variant B: amount-based create body (US MARKET only, camelCase). Body IS this object.
struct OrderCreateAmountBased {
    std::optional<std::string> client_order_id;  // wire: clientOrderId (omit when None)
    std::string symbol;                          // wire: symbol
    Side side = Side::Buy;                       // wire: side
    OrderType order_type;                        // wire: orderType (always MARKET)
    Decimal order_amount;                        // wire: orderAmount (USD)
    bool confirm_high_value_order = false;       // wire: confirmHighValueOrder (omit when false)
};

/// Untagged: the body is exactly one of the two variant objects, flat (no tag/wrapper).
using OrderCreateRequest = std::variant<OrderCreateQuantityBased, OrderCreateAmountBased>;

/// Modify request body (camelCase).
struct OrderModifyRequest {
    OrderType order_type;                   // wire: orderType
    std::optional<Decimal> quantity;        // wire: quantity (KR required; US omit)
    std::optional<Decimal> price;           // wire: price (LIMIT)
    bool confirm_high_value_order = false;  // wire: confirmHighValueOrder (omit when false)
};

void to_json(nlohmann::json& j, const OrderCreateQuantityBased& v);
void to_json(nlohmann::json& j, const OrderCreateAmountBased& v);
void to_json(nlohmann::json& j, const OrderCreateRequest& v);
void to_json(nlohmann::json& j, const OrderModifyRequest& v);

}  // namespace toss
