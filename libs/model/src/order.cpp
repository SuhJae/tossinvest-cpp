#include "toss/model/order.hpp"

#include <nlohmann/json.hpp>

namespace toss {
namespace {

// Decimals arrive as either JSON strings ("8.27") or numbers (8.27). Parse both
// exactly via the textual form so we never route money through a double.
Decimal decimal_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return Decimal{};
    const auto& v = j.at(key);
    const std::string text = v.is_string() ? v.get<std::string>() : v.dump();
    auto parsed = Decimal::parse(text);
    return parsed ? *parsed : Decimal{};
}

// Optional decimal: absent/null -> nullopt; otherwise parse string-or-number.
std::optional<Decimal> opt_decimal_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    const auto& v = j.at(key);
    const std::string text = v.is_string() ? v.get<std::string>() : v.dump();
    auto parsed = Decimal::parse(text);
    if (!parsed) return std::nullopt;
    return *parsed;
}

std::optional<DateTime> opt_timestamp_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || j.at(key).is_null()) return std::nullopt;
    if (!j.at(key).is_string()) return std::nullopt;
    return DateTime::parse_iso8601(j.at(key).get<std::string>());
}

std::optional<std::string> opt_string_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return std::nullopt;
    return j.at(key).get<std::string>();
}

std::string string_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return std::string{};
    return j.at(key).get<std::string>();
}

Side side_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return Side::Buy;
    return j.at(key).get<std::string>() == "SELL" ? Side::Sell : Side::Buy;
}

Currency currency_at(const nlohmann::json& j, const char* key) {
    if (!j.contains(key) || !j.at(key).is_string()) return Currency::Krw;
    return currency_from(j.at(key).get<std::string>());
}

}  // namespace

// Open enums preserve the raw wire string verbatim (unknown values tolerated).
void from_json(const nlohmann::json& j, OrderType& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, TimeInForce& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, OrderStatus& v) {
    v.wire = j.is_string() ? j.get<std::string>() : std::string{};
}

void from_json(const nlohmann::json& j, OrderExecution& v) {
    v.filled_quantity = decimal_at(j, "filledQuantity");
    v.average_filled_price = opt_decimal_at(j, "averageFilledPrice");
    v.filled_amount = opt_decimal_at(j, "filledAmount");
    v.commission = opt_decimal_at(j, "commission");
    v.tax = opt_decimal_at(j, "tax");
    v.filled_at = opt_timestamp_at(j, "filledAt");
    v.settlement_date = opt_string_at(j, "settlementDate");
}

void from_json(const nlohmann::json& j, Order& v) {
    v.order_id = string_at(j, "orderId");
    v.symbol = string_at(j, "symbol");
    v.side = side_at(j, "side");
    if (j.contains("orderType")) j.at("orderType").get_to(v.order_type);
    if (j.contains("timeInForce")) j.at("timeInForce").get_to(v.time_in_force);
    if (j.contains("status")) j.at("status").get_to(v.status);
    v.price = opt_decimal_at(j, "price");            // serde(default) -> None for MARKET
    v.quantity = decimal_at(j, "quantity");
    v.order_amount = opt_decimal_at(j, "orderAmount");  // serde(default)
    v.currency = currency_at(j, "currency");
    if (auto ts = opt_timestamp_at(j, "orderedAt")) v.ordered_at = *ts;
    v.canceled_at = opt_timestamp_at(j, "canceledAt");  // serde(default)
    if (j.contains("execution")) j.at("execution").get_to(v.execution);
}

void from_json(const nlohmann::json& j, OrderResponse& v) {
    v.order_id = string_at(j, "orderId");
    v.client_order_id = opt_string_at(j, "clientOrderId");  // serde(default)
}

void from_json(const nlohmann::json& j, OrderOperationResponse& v) {
    v.order_id = string_at(j, "orderId");
}

void from_json(const nlohmann::json& j, PaginatedOrderResponse& v) {
    v.orders.clear();
    if (j.contains("orders") && j.at("orders").is_array()) {
        for (const auto& e : j.at("orders")) v.orders.push_back(e.get<Order>());
    }
    v.next_cursor = opt_string_at(j, "nextCursor");  // serde(default)
    v.has_next = j.contains("hasNext") && j.at("hasNext").is_boolean()
                     ? j.at("hasNext").get<bool>()
                     : false;
}

}  // namespace toss
