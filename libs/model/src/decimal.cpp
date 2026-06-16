#include "toss/model/decimal.hpp"

#include <algorithm>
#include <cstdlib>

namespace toss {
namespace {

std::int64_t pow10_i64(unsigned n) noexcept {
    std::int64_t r = 1;
    while (n-- > 0) r *= 10;
    return r;
}

// Widen both operands to a common scale, returning their __int128 mantissas.
struct Aligned {
    __int128 a;
    __int128 b;
    std::uint8_t scale;
};

Aligned align(std::int64_t au, std::uint8_t as, std::int64_t bu, std::uint8_t bs) noexcept {
    const std::uint8_t s = std::max(as, bs);
    const __int128 a = static_cast<__int128>(au) * pow10_i64(s - as);
    const __int128 b = static_cast<__int128>(bu) * pow10_i64(s - bs);
    return {a, b, s};
}

}  // namespace

Result<Decimal> Decimal::parse(std::string_view s) {
    if (s.empty()) return make_error(ErrorKind::Parse, "empty decimal");

    std::size_t i = 0;
    bool negative = false;
    if (s[i] == '+' || s[i] == '-') {
        negative = (s[i] == '-');
        ++i;
    }

    std::int64_t mant = 0;
    std::uint8_t scale = 0;
    bool seen_dot = false;
    bool seen_digit = false;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '.') {
            if (seen_dot) return make_error(ErrorKind::Parse, "multiple decimal points");
            seen_dot = true;
            continue;
        }
        if (c < '0' || c > '9') {
            return make_error(ErrorKind::Parse, std::string("invalid character in decimal: ") + c);
        }
        seen_digit = true;
        mant = mant * 10 + (c - '0');
        if (seen_dot) ++scale;
    }
    if (!seen_digit) return make_error(ErrorKind::Parse, "no digits in decimal");

    if (negative) mant = -mant;
    return Decimal(mant, scale);
}

double Decimal::to_double() const noexcept {
    double d = static_cast<double>(unscaled_);
    for (unsigned i = 0; i < scale_; ++i) d /= 10.0;
    return d;
}

std::string Decimal::str() const {
    std::string digits = std::to_string(std::llabs(unscaled_));
    const std::string sign = unscaled_ < 0 ? "-" : "";
    if (scale_ == 0) return sign + digits;

    if (digits.size() <= scale_) {
        digits.insert(0, scale_ - digits.size() + 1, '0');  // pad to at least scale+1 digits
    }
    const std::size_t point = digits.size() - scale_;
    return sign + digits.substr(0, point) + "." + digits.substr(point);
}

Decimal Decimal::operator+(const Decimal& o) const noexcept {
    const auto [a, b, s] = align(unscaled_, scale_, o.unscaled_, o.scale_);
    return Decimal(static_cast<std::int64_t>(a + b), s);
}

Decimal Decimal::operator-(const Decimal& o) const noexcept {
    const auto [a, b, s] = align(unscaled_, scale_, o.unscaled_, o.scale_);
    return Decimal(static_cast<std::int64_t>(a - b), s);
}

std::strong_ordering Decimal::operator<=>(const Decimal& o) const noexcept {
    const auto [a, b, s] = align(unscaled_, scale_, o.unscaled_, o.scale_);
    if (a < b) return std::strong_ordering::less;
    if (a > b) return std::strong_ordering::greater;
    return std::strong_ordering::equal;
}

bool Decimal::operator==(const Decimal& o) const noexcept {
    return (*this <=> o) == std::strong_ordering::equal;
}

}  // namespace toss
