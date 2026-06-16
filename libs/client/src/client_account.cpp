// ACCOUNT GROUP. AccountClient holdings + order-support endpoints (account-scoped).
// Per docs/spec/account.md §6. Every call passes account_seq_ to
// impl_->get_result(path, params, account_seq_) so the X-Tossinvest-Account header
// is sent. Decode with detail::decode<T>(...) (see client_impl.hpp).
#include "client_impl.hpp"

namespace toss {

Result<HoldingsOverview> AccountClient::holdings(std::optional<std::string> symbol) {
    // GET /api/v1/holdings — optional `symbol` query param (omit when absent).
    cpr::Parameters params{};
    if (symbol) params.Add({"symbol", *symbol});
    return detail::decode<HoldingsOverview>(
        impl_->get_result("/api/v1/holdings", params, account_seq_), "holdings");
}

Result<BuyingPowerResponse> AccountClient::buying_power(Currency currency) {
    // GET /api/v1/buying-power — required `currency` query param ("KRW"/"USD").
    return detail::decode<BuyingPowerResponse>(
        impl_->get_result("/api/v1/buying-power",
                          cpr::Parameters{{"currency", std::string(to_string(currency))}},
                          account_seq_),
        "buying_power");
}

Result<SellableQuantityResponse> AccountClient::sellable_quantity(const std::string& symbol) {
    // GET /api/v1/sellable-quantity — required `symbol` query param.
    return detail::decode<SellableQuantityResponse>(
        impl_->get_result("/api/v1/sellable-quantity", cpr::Parameters{{"symbol", symbol}},
                          account_seq_),
        "sellable_quantity");
}

Result<std::vector<Commission>> AccountClient::commissions() {
    // GET /api/v1/commissions — no query params; response is a JSON array.
    return detail::decode<std::vector<Commission>>(
        impl_->get_result("/api/v1/commissions", cpr::Parameters{}, account_seq_), "commissions");
}

}  // namespace toss
