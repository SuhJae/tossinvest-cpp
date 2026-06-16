#pragma once
// MARKET GROUP. Daily price limits. Wire-exact reference: docs/spec/market.md.
#include <optional>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// Daily upper/lower price limits. Both limits are None for limit-less markets (US).
struct PriceLimitResponse {
    std::optional<DateTime> timestamp;       // wire: timestamp (required)
    std::optional<Decimal> upper_limit_price;  // wire: upperLimitPrice
    std::optional<Decimal> lower_limit_price;  // wire: lowerLimitPrice
    Currency currency = Currency::Krw;       // wire: currency
};

void from_json(const nlohmann::json& j, PriceLimitResponse& v);

}  // namespace toss
