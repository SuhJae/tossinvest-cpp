#include "toss/client/client.hpp"

#include "client_impl.hpp"

namespace toss {

using detail::decode;
using detail::join_csv;

TossClient::TossClient(Credentials creds, ClientConfig config)
    : impl_(std::make_unique<Impl>(std::move(creds), std::move(config))) {}
TossClient::~TossClient() = default;
TossClient::TossClient(TossClient&&) noexcept = default;
TossClient& TossClient::operator=(TossClient&&) noexcept = default;

AccountClient TossClient::account(std::int64_t seq) {
    return AccountClient(impl_.get(), seq);
}

Result<std::vector<PriceResponse>> TossClient::prices(const std::vector<std::string>& symbols) {
    return decode<std::vector<PriceResponse>>(
        impl_->get_result("/api/v1/prices", cpr::Parameters{{"symbols", join_csv(symbols)}}),
        "prices");
}

Result<OrderbookResponse> TossClient::orderbook(const std::string& symbol) {
    return decode<OrderbookResponse>(
        impl_->get_result("/api/v1/orderbook", cpr::Parameters{{"symbol", symbol}}), "orderbook");
}

Result<std::vector<Trade>> TossClient::trades(const std::string& symbol, std::optional<int> count) {
    cpr::Parameters params{{"symbol", symbol}};
    if (count) params.Add({"count", std::to_string(*count)});
    return decode<std::vector<Trade>>(impl_->get_result("/api/v1/trades", params), "trades");
}

Result<std::vector<Account>> TossClient::accounts() {
    return decode<std::vector<Account>>(impl_->get_result("/api/v1/accounts", cpr::Parameters{}),
                                        "accounts");
}

}  // namespace toss
