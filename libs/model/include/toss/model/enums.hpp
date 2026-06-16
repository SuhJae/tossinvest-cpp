#pragma once
#include <string_view>

namespace toss {

/// Order side.
enum class Side { Buy, Sell };

/// Trading currency.
enum class Currency { Krw, Usd };

constexpr std::string_view to_string(Side s) noexcept {
    return s == Side::Buy ? "BUY" : "SELL";
}

constexpr std::string_view to_string(Currency c) noexcept {
    return c == Currency::Usd ? "USD" : "KRW";
}

/// Parse a wire currency code; defaults to KRW for unknown values.
constexpr Currency currency_from(std::string_view s) noexcept {
    return s == "USD" ? Currency::Usd : Currency::Krw;
}

}  // namespace toss
