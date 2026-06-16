#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "toss/model/market_data.hpp"

using nlohmann::json;

TEST_CASE("PriceResponse parses from JSON", "[market_data]") {
    const auto j = json::parse(R"({
        "symbol": "SSPC",
        "timestamp": "2026-06-16T12:34:56",
        "lastPrice": "8.27",
        "currency": "USD"
    })");
    const auto p = j.get<toss::PriceResponse>();
    CHECK(p.symbol == "SSPC");
    CHECK(p.last_price.str() == "8.27");
    CHECK(p.currency == toss::Currency::Usd);
    REQUIRE(p.timestamp.has_value());
}

TEST_CASE("OrderbookResponse parses levels and ordering", "[market_data]") {
    const auto j = json::parse(R"({
        "currency": "USD",
        "asks": [{"price": "8.30", "volume": "100"}, {"price": "8.31", "volume": "250"}],
        "bids": [{"price": "8.24", "volume": "1860"}]
    })");
    const auto ob = j.get<toss::OrderbookResponse>();
    REQUIRE(ob.asks.size() == 2);
    REQUIRE(ob.bids.size() == 1);
    CHECK(ob.asks.front().price.str() == "8.30");
    CHECK(ob.bids.front().volume.str() == "1860");
    CHECK(ob.currency == toss::Currency::Usd);
}

TEST_CASE("Decimal accepts numeric JSON too", "[market_data]") {
    const auto j = json::parse(R"({"symbol":"X","lastPrice":8.27,"currency":"KRW"})");
    const auto p = j.get<toss::PriceResponse>();
    CHECK(p.last_price.str() == "8.27");
}
