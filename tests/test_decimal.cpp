#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "toss/model/decimal.hpp"

using toss::Decimal;

TEST_CASE("Decimal parses and round-trips exactly", "[decimal]") {
    auto d = Decimal::parse("8.27");
    REQUIRE(d.has_value());
    CHECK(d->unscaled() == 827);
    CHECK(d->scale() == 2);
    CHECK(d->str() == "8.27");

    CHECK(Decimal::parse("-0.05")->str() == "-0.05");
    CHECK(Decimal::parse("1000")->str() == "1000");
    CHECK(Decimal::parse("0.00000001")->str() == "0.00000001");
}

TEST_CASE("Decimal rejects malformed input", "[decimal]") {
    CHECK_FALSE(Decimal::parse("").has_value());
    CHECK_FALSE(Decimal::parse("1.2.3").has_value());
    CHECK_FALSE(Decimal::parse("12x").has_value());
}

TEST_CASE("Decimal arithmetic aligns scales", "[decimal]") {
    auto a = *Decimal::parse("8.27");
    auto b = *Decimal::parse("0.03");
    CHECK((a + b).str() == "8.30");
    CHECK((a - b).str() == "8.24");
}

TEST_CASE("Decimal compares across scales", "[decimal]") {
    CHECK(*Decimal::parse("8.27") < *Decimal::parse("8.30"));
    CHECK(*Decimal::parse("8.2") == *Decimal::parse("8.20"));
    CHECK(*Decimal::parse("100") > *Decimal::parse("99.99"));
}

TEST_CASE("Decimal to_double is approximately correct", "[decimal]") {
    CHECK(Decimal::parse("8.27")->to_double() == Catch::Approx(8.27));
}
