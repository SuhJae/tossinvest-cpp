// ORDERS GROUP. AccountClient order create/modify/cancel/list/get (account-scoped).
#include "client_impl.hpp"

namespace toss {

using detail::decode;

Result<OrderResponse> AccountClient::create_order(const OrderCreateRequest& req) {
    return decode<OrderResponse>(
        impl_->post_result("/api/v1/orders", nlohmann::json(req).dump(), account_seq_),
        "create_order");
}

Result<OrderOperationResponse> AccountClient::modify_order(const std::string& order_id,
                                                           const OrderModifyRequest& req) {
    return decode<OrderOperationResponse>(
        impl_->post_result("/api/v1/orders/" + order_id + "/modify",
                           nlohmann::json(req).dump(), account_seq_),
        "modify_order");
}

Result<OrderOperationResponse> AccountClient::cancel_order(const std::string& order_id) {
    // No JSON body for cancel: empty body string sends no body.
    return decode<OrderOperationResponse>(
        impl_->post_result("/api/v1/orders/" + order_id + "/cancel", "", account_seq_),
        "cancel_order");
}

Result<PaginatedOrderResponse> AccountClient::orders(OrderListFilter filter,
                                                     std::optional<std::string> symbol,
                                                     std::optional<std::string> from,
                                                     std::optional<std::string> to) {
    cpr::Parameters params{{"status", std::string(to_string(filter))}};  // "OPEN"/"CLOSED"
    if (symbol) params.Add({"symbol", *symbol});
    if (from) params.Add({"from", *from});
    if (to) params.Add({"to", *to});
    return decode<PaginatedOrderResponse>(
        impl_->get_result("/api/v1/orders", params, account_seq_), "orders");
}

Result<Order> AccountClient::get_order(const std::string& order_id) {
    return decode<Order>(
        impl_->get_result("/api/v1/orders/" + order_id, cpr::Parameters{}, account_seq_),
        "get_order");
}

}  // namespace toss
