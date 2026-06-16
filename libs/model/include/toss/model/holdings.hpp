#pragma once
// ACCOUNT GROUP. Holdings overview. Wire-exact reference: docs/spec/account.md.
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// Open enum: market country. Wire KR/US (+ unknown preserved).
struct MarketCountry {
    std::string wire;
};

/// Per-currency money bucket. NO camelCase rename (literal fields). No cross-currency FX sum.
struct CurrencyBucket {
    Decimal krw;               // wire: krw ("0" if none)
    std::optional<Decimal> usd;  // wire: usd (absent/null if no overseas holdings)
};

/// Per-holding market value (single currency = holding's own currency).
struct MarketValue {
    Decimal purchase_amount;    // wire: purchaseAmount
    Decimal amount;             // wire: amount
    Decimal amount_after_cost;  // wire: amountAfterCost
};

/// Per-holding profit/loss.
struct ProfitLoss {
    Decimal amount;             // wire: amount
    Decimal amount_after_cost;  // wire: amountAfterCost
    Decimal rate;               // wire: rate (Ratio fraction)
    Decimal rate_after_cost;    // wire: rateAfterCost
};

/// Per-holding daily P/L (no after-cost variant).
struct DailyProfitLoss {
    Decimal amount;  // wire: amount
    Decimal rate;    // wire: rate (Ratio)
};

/// Per-holding cost. NO camelCase rename (literal fields).
struct Cost {
    Decimal commission;       // wire: commission
    std::optional<Decimal> tax;  // wire: tax (absent/null when no tax, typically US)
};

/// One held position; ALL numeric fields are in this item's `currency`.
struct HoldingsItem {
    std::string symbol;                     // wire: symbol
    std::string name;                       // wire: name
    MarketCountry market_country;           // wire: marketCountry
    Currency currency = Currency::Krw;      // wire: currency
    Decimal quantity;                       // wire: quantity (fractional US shares possible)
    Decimal last_price;                     // wire: lastPrice
    Decimal average_purchase_price;         // wire: averagePurchasePrice
    MarketValue market_value;               // wire: marketValue
    ProfitLoss profit_loss;                 // wire: profitLoss
    DailyProfitLoss daily_profit_loss;      // wire: dailyProfitLoss
    Cost cost;                              // wire: cost
};

/// Portfolio-level market value (currency-bucketed).
struct OverviewMarketValue {
    CurrencyBucket amount;             // wire: amount
    CurrencyBucket amount_after_cost;  // wire: amountAfterCost
};

/// Portfolio-level P/L: amounts per-currency, rates FX-blended to KRW.
struct OverviewProfitLoss {
    CurrencyBucket amount;             // wire: amount
    CurrencyBucket amount_after_cost;  // wire: amountAfterCost
    Decimal rate;                      // wire: rate
    Decimal rate_after_cost;           // wire: rateAfterCost
};

/// Portfolio-level daily P/L.
struct OverviewDailyProfitLoss {
    CurrencyBucket amount;  // wire: amount
    Decimal rate;           // wire: rate
};

/// Top-level payload of GET /holdings.
struct HoldingsOverview {
    CurrencyBucket total_purchase_amount;        // wire: totalPurchaseAmount
    OverviewMarketValue market_value;            // wire: marketValue
    OverviewProfitLoss profit_loss;              // wire: profitLoss
    OverviewDailyProfitLoss daily_profit_loss;   // wire: dailyProfitLoss
    std::vector<HoldingsItem> items;             // wire: items (empty [] if none)
};

void from_json(const nlohmann::json& j, MarketCountry& v);
void from_json(const nlohmann::json& j, CurrencyBucket& v);
void from_json(const nlohmann::json& j, MarketValue& v);
void from_json(const nlohmann::json& j, ProfitLoss& v);
void from_json(const nlohmann::json& j, DailyProfitLoss& v);
void from_json(const nlohmann::json& j, Cost& v);
void from_json(const nlohmann::json& j, HoldingsItem& v);
void from_json(const nlohmann::json& j, OverviewMarketValue& v);
void from_json(const nlohmann::json& j, OverviewProfitLoss& v);
void from_json(const nlohmann::json& j, OverviewDailyProfitLoss& v);
void from_json(const nlohmann::json& j, HoldingsOverview& v);

}  // namespace toss
