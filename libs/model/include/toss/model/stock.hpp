#pragma once
// MARKET GROUP. Stock reference data. Wire-exact reference: docs/spec/market.md.
//
// The open enums (Market, SecurityType, ListingStatus, WarningType) are modeled as
// small structs holding the raw wire string, so unknown wire values are tolerated and
// preserved verbatim rather than dropped or rejected.
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "toss/model/datetime.hpp"
#include "toss/model/decimal.hpp"
#include "toss/model/enums.hpp"

namespace toss {

/// Open enum: stock listing market. Wire e.g. KOSPI/KOSDAQ/NYSE/NASDAQ/AMEX/KR_ETC/US_ETC.
struct Market {
    std::string wire;
};

/// Open enum: security type. Wire e.g. STOCK/FOREIGN_STOCK/ETF/ETN/REIT/...
struct SecurityType {
    std::string wire;
};

/// Open enum: listing status. Wire SCHEDULED/ACTIVE/DELISTED.
struct ListingStatus {
    std::string wire;
};

/// Open enum: buy-warning type. Wire LIQUIDATION_TRADING/OVERHEATED/INVESTMENT_WARNING/...
struct WarningType {
    std::string wire;
};

/// KR-specific per-stock trading-status flags; nested in StockInfo.korean_market_detail.
struct KrMarketDetail {
    bool liquidation_trading = false;          // wire: liquidationTrading
    bool nxt_supported = false;                // wire: nxtSupported
    bool krx_trading_suspended = false;        // wire: krxTradingSuspended
    std::optional<bool> nxt_trading_suspended;  // wire: nxtTradingSuspended
};

/// Reference data for one symbol.
struct StockInfo {
    std::string symbol;        // wire: symbol
    std::string name;          // wire: name
    std::string english_name;  // wire: englishName
    std::string isin_code;     // wire: isinCode
    Market market;             // wire: market
    SecurityType security_type;  // wire: securityType
    bool is_common_share = false;  // wire: isCommonShare
    ListingStatus status;      // wire: status
    Currency currency = Currency::Krw;  // wire: currency
    std::optional<std::string> list_date;    // wire: listDate (YYYY-MM-DD)
    std::optional<std::string> delist_date;  // wire: delistDate (YYYY-MM-DD)
    Decimal shares_outstanding;              // wire: sharesOutstanding
    std::optional<Decimal> leverage_factor;  // wire: leverageFactor
    std::optional<KrMarketDetail> korean_market_detail;  // wire: koreanMarketDetail
};

/// One buy-warning entry. Endpoint returns Vec<StockWarning>.
struct StockWarning {
    WarningType warning_type;             // wire: warningType
    std::optional<std::string> exchange;    // wire: exchange
    std::optional<std::string> start_date;  // wire: startDate (YYYY-MM-DD)
    std::optional<std::string> end_date;    // wire: endDate (YYYY-MM-DD)
};

void from_json(const nlohmann::json& j, Market& v);
void from_json(const nlohmann::json& j, SecurityType& v);
void from_json(const nlohmann::json& j, ListingStatus& v);
void from_json(const nlohmann::json& j, WarningType& v);
void from_json(const nlohmann::json& j, KrMarketDetail& v);
void from_json(const nlohmann::json& j, StockInfo& v);
void from_json(const nlohmann::json& j, StockWarning& v);

}  // namespace toss
