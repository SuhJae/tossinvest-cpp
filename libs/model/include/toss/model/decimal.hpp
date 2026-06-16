#pragma once
#include <compare>
#include <cstdint>
#include <string>
#include <string_view>

#include "toss/model/error.hpp"

namespace toss {

/// Exact fixed-point decimal: value == unscaled * 10^(-scale).
///
/// Backed by an `int64` mantissa plus a decimal `scale` (number of fractional
/// digits). Intermediate arithmetic widens to `__int128` to avoid overflow.
/// This is exact for the price/quantity/money precision the Toss API uses and
/// has zero dependencies — `double` is never used for money, only `to_double`
/// (explicitly lossy) for plotting/UI.
class Decimal {
public:
    constexpr Decimal() noexcept = default;
    constexpr Decimal(std::int64_t unscaled, std::uint8_t scale) noexcept
        : unscaled_(unscaled), scale_(scale) {}

    static constexpr Decimal from_int(std::int64_t v) noexcept { return Decimal(v, 0); }

    /// Parse an exact decimal from text (optional sign, integer and/or fraction).
    static Result<Decimal> parse(std::string_view s);

    constexpr std::int64_t unscaled() const noexcept { return unscaled_; }
    constexpr std::uint8_t scale() const noexcept { return scale_; }
    constexpr bool is_zero() const noexcept { return unscaled_ == 0; }

    /// Lossy conversion for charts/UI only — never for money math.
    double to_double() const noexcept;
    /// Exact textual form (round-trips through `parse`).
    std::string str() const;

    Decimal operator+(const Decimal& o) const noexcept;
    Decimal operator-(const Decimal& o) const noexcept;
    constexpr Decimal operator-() const noexcept { return Decimal(-unscaled_, scale_); }

    std::strong_ordering operator<=>(const Decimal& o) const noexcept;
    bool operator==(const Decimal& o) const noexcept;

private:
    std::int64_t unscaled_ = 0;
    std::uint8_t scale_ = 0;
};

}  // namespace toss
