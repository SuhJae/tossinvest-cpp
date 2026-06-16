#include "toss/model/order_request.hpp"

#include <nlohmann/json.hpp>

namespace toss {

void to_json(nlohmann::json& j, const OrderCreateQuantityBased& v) {
    j = nlohmann::json::object();
    if (v.client_order_id) j["clientOrderId"] = *v.client_order_id;  // omit when None
    j["symbol"] = v.symbol;
    j["side"] = std::string(to_string(v.side));         // "BUY"/"SELL"
    j["orderType"] = v.order_type.wire;                 // "LIMIT"/"MARKET"
    if (v.time_in_force) j["timeInForce"] = v.time_in_force->wire;  // omit when None
    j["quantity"] = v.quantity.str();                   // decimal string
    if (v.price) j["price"] = v.price->str();           // omit for MARKET
    if (v.confirm_high_value_order) j["confirmHighValueOrder"] = true;  // emit only when true
}

void to_json(nlohmann::json& j, const OrderCreateAmountBased& v) {
    j = nlohmann::json::object();
    if (v.client_order_id) j["clientOrderId"] = *v.client_order_id;  // omit when None
    j["symbol"] = v.symbol;
    j["side"] = std::string(to_string(v.side));         // "BUY"/"SELL"
    j["orderType"] = v.order_type.wire;                 // always "MARKET"
    j["orderAmount"] = v.order_amount.str();            // decimal string (USD)
    if (v.confirm_high_value_order) j["confirmHighValueOrder"] = true;  // emit only when true
}

// Untagged: the body is exactly the inner variant object, flat (no tag/wrapper).
void to_json(nlohmann::json& j, const OrderCreateRequest& v) {
    std::visit([&j](const auto& inner) { to_json(j, inner); }, v);
}

void to_json(nlohmann::json& j, const OrderModifyRequest& v) {
    j = nlohmann::json::object();
    j["orderType"] = v.order_type.wire;                 // "LIMIT"/"MARKET"
    if (v.quantity) j["quantity"] = v.quantity->str();  // KR required; US omit
    if (v.price) j["price"] = v.price->str();           // for LIMIT
    if (v.confirm_high_value_order) j["confirmHighValueOrder"] = true;  // emit only when true
}

}  // namespace toss
