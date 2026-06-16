#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "toss/client/config.hpp"
#include "toss/client/credentials.hpp"
#include "toss/model/account.hpp"
#include "toss/model/account_info.hpp"
#include "toss/model/candle.hpp"
#include "toss/model/error.hpp"
#include "toss/model/holdings.hpp"
#include "toss/model/market_data.hpp"
#include "toss/model/market_info.hpp"
#include "toss/model/order.hpp"
#include "toss/model/order_request.hpp"
#include "toss/model/price_limits.hpp"
#include "toss/model/stock.hpp"

namespace toss {

class AccountClient;

/// Synchronous REST client for the Toss Securities Open API.
///
/// Handles OAuth2 client-credentials auth (single-flight refresh with a skew
/// margin), an in-memory token cache, client-side rate limiting, the `{result}`
/// success / `{error}` failure envelope, and JSON decoding into model types.
/// All calls return `Result<T>` — no exceptions cross this boundary. Blocking;
/// the reconciler layer drives it from a background thread.
class TossClient {
public:
    explicit TossClient(Credentials creds, ClientConfig config = {});
    ~TossClient();
    TossClient(TossClient&&) noexcept;
    TossClient& operator=(TossClient&&) noexcept;
    TossClient(const TossClient&) = delete;
    TossClient& operator=(const TossClient&) = delete;

    // ── account-agnostic market data ──
    Result<std::vector<PriceResponse>> prices(const std::vector<std::string>& symbols);
    Result<OrderbookResponse> orderbook(const std::string& symbol);
    Result<std::vector<Trade>> trades(const std::string& symbol,
                                      std::optional<int> count = std::nullopt);

    // ── account-agnostic market data extras / reference data (client_market.cpp) ──
    Result<PriceLimitResponse> price_limits(const std::string& symbol);
    Result<CandlePageResponse> candles(const std::string& symbol, CandleInterval interval,
                                       std::optional<int> count = std::nullopt,
                                       std::optional<std::string> before = std::nullopt);
    Result<std::vector<StockInfo>> stocks(const std::vector<std::string>& symbols);
    Result<std::vector<StockWarning>> stock_warnings(const std::string& symbol);
    Result<ExchangeRateResponse> exchange_rate(Currency base_currency, Currency quote_currency,
                                               std::optional<std::string> date_time = std::nullopt);
    Result<KrMarketCalendarResponse> kr_market_calendar(
        std::optional<std::string> date = std::nullopt);
    Result<UsMarketCalendarResponse> us_market_calendar(
        std::optional<std::string> date = std::nullopt);

    // ── account discovery ──
    Result<std::vector<Account>> accounts();

    /// Create an account-scoped handle. The returned handle borrows this client's
    /// Impl; it must not outlive the TossClient it was created from.
    AccountClient account(std::int64_t seq);

private:
    friend class AccountClient;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// A lightweight, account-scoped handle. Holds a non-owning pointer to the parent
/// TossClient's Impl plus an `account_seq`; every call here sends the
/// `X-Tossinvest-Account` header. Cheap to copy; valid only while the parent
/// TossClient is alive. Created via `TossClient::account(seq)`.
class AccountClient {
public:
    std::int64_t account_seq() const noexcept { return account_seq_; }

    // ── holdings + order-support (client_account.cpp) ──
    Result<HoldingsOverview> holdings(std::optional<std::string> symbol = std::nullopt);
    Result<BuyingPowerResponse> buying_power(Currency currency);
    Result<SellableQuantityResponse> sellable_quantity(const std::string& symbol);
    Result<std::vector<Commission>> commissions();

    // ── orders (client_orders.cpp) ──
    Result<OrderResponse> create_order(const OrderCreateRequest& req);
    Result<OrderOperationResponse> modify_order(const std::string& order_id,
                                                const OrderModifyRequest& req);
    Result<OrderOperationResponse> cancel_order(const std::string& order_id);
    Result<PaginatedOrderResponse> orders(OrderListFilter filter,
                                          std::optional<std::string> symbol = std::nullopt,
                                          std::optional<std::string> from = std::nullopt,
                                          std::optional<std::string> to = std::nullopt);
    Result<Order> get_order(const std::string& order_id);

private:
    friend class TossClient;
    AccountClient(TossClient::Impl* impl, std::int64_t seq) noexcept
        : impl_(impl), account_seq_(seq) {}

    TossClient::Impl* impl_ = nullptr;  // non-owning; valid while parent TossClient lives
    std::int64_t account_seq_ = 0;
};

}  // namespace toss
