#pragma once
// ACCOUNT GROUP. Order-support account responses. Wire-exact reference: docs/spec/account.md.
// (Holdings types live in holdings.hpp; MarketCountry there too.)
#include <optional>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"
#include "toss/model/holdings.hpp"  // MarketCountry

namespace toss {

/// Open enum: account type. Wire BROKERAGE/OVERSEAS_DERIVATIVES/PENSION_SAVINGS/...
struct AccountType {
    std::string wire;
};

/// Result of buying_power.
struct BuyingPowerResponse {
    Currency currency = Currency::Krw;  // wire: currency
    Decimal cash_buying_power;          // wire: cashBuyingPower
};

/// Result of sellable_quantity.
struct SellableQuantityResponse {
    Decimal sellable_quantity;  // wire: sellableQuantity
};

/// One commission tier. Endpoint returns Vec<Commission>.
struct Commission {
    MarketCountry market_country;          // wire: marketCountry
    Decimal commission_rate;               // wire: commissionRate (Ratio)
    std::optional<std::string> start_date;   // wire: startDate (YYYY-MM-DD)
    std::optional<std::string> end_date;     // wire: endDate (YYYY-MM-DD)
};

void from_json(const nlohmann::json& j, AccountType& v);
void from_json(const nlohmann::json& j, BuyingPowerResponse& v);
void from_json(const nlohmann::json& j, SellableQuantityResponse& v);
void from_json(const nlohmann::json& j, Commission& v);

}  // namespace toss
