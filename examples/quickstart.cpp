// Quickstart for the tossinvest C++ client: authenticates with credentials read
// from the environment (TOSSINVEST_CLIENT_ID / TOSSINVEST_CLIENT_SECRET) and
// exercises accounts + market data + account-scoped holdings/orders/candles.
// Tolerant of empty/closed-market data: missing rows or [] payloads are printed
// as such and never crash. Only a network failure, auth failure, or JSON decode
// error is reported as an error.
//
//   build: cmake --build build --target quickstart   (needs -DTOSSINVEST_BUILD_EXAMPLES=ON)
//   run:   TOSSINVEST_CLIENT_ID=... TOSSINVEST_CLIENT_SECRET=... ./build/examples/quickstart [SYMBOL]
#include <cstdio>
#include <optional>
#include <string>

#include "toss/client/client.hpp"

using namespace toss;

int main(int argc, char** argv) {
    auto creds = Credentials::from_env();
    if (!creds) {
        std::fprintf(stderr, "credentials: %s\n", creds.error().message.c_str());
        return 1;
    }

    TossClient client(*creds);

    auto accts = client.accounts();
    if (!accts) {
        std::fprintf(stderr, "accounts: %s\n", accts.error().message.c_str());
        return 2;
    }
    std::printf("authenticated. accounts: %zu\n", accts->size());
    for (const auto& a : *accts) {
        std::printf("  seq=%lld no=%s type=%s\n", static_cast<long long>(a.account_seq),
                    a.account_no.c_str(), a.account_type.c_str());
    }

    const std::string symbol = argc > 1 ? argv[1] : "SSPC";

    // -- account-agnostic market data --
    if (auto px = client.prices({symbol})) {
        for (const auto& p : *px) {
            std::printf("price %s = %s %.*s\n", p.symbol.c_str(), p.last_price.str().c_str(),
                        static_cast<int>(to_string(p.currency).size()), to_string(p.currency).data());
        }
    } else {
        std::fprintf(stderr, "prices: %s\n", px.error().message.c_str());
    }

    if (auto ob = client.orderbook(symbol)) {
        std::printf("orderbook %s: %zu asks / %zu bids\n", symbol.c_str(), ob->asks.size(),
                    ob->bids.size());
        if (!ob->asks.empty())
            std::printf("  best ask %s x %s\n", ob->asks.front().price.str().c_str(),
                        ob->asks.front().volume.str().c_str());
        if (!ob->bids.empty())
            std::printf("  best bid %s x %s\n", ob->bids.front().price.str().c_str(),
                        ob->bids.front().volume.str().c_str());
    } else {
        std::fprintf(stderr, "orderbook: %s\n", ob.error().message.c_str());
    }

    // Daily candles for the symbol (market-data, account-agnostic). Empty outside
    // of any trading history is fine.
    if (auto cs = client.candles(symbol, CandleInterval::OneDay, 5)) {
        std::printf("candles %s (1d): %zu bar(s)%s\n", symbol.c_str(), cs->candles.size(),
                    cs->next_before ? " [more available]" : "");
        for (const auto& c : cs->candles) {
            std::printf("  %s O=%s H=%s L=%s C=%s V=%s\n", c.timestamp.to_iso8601().c_str(),
                        c.open_price.str().c_str(), c.high_price.str().c_str(),
                        c.low_price.str().c_str(), c.close_price.str().c_str(),
                        c.volume.str().c_str());
        }
    } else {
        std::fprintf(stderr, "candles: %s\n", cs.error().message.c_str());
    }

    // -- account-scoped surface: resolve the first account, then holdings + orders --
    if (accts->empty()) {
        std::printf("no accounts to scope; skipping holdings/orders\n");
        return 0;
    }
    const auto seq = accts->front().account_seq;
    AccountClient acct = client.account(seq);
    std::printf("account-scoped calls on seq=%lld\n", static_cast<long long>(seq));

    if (auto h = acct.holdings()) {
        std::printf("holdings: %zu position(s); totalPurchase krw=%s usd=%s\n", h->items.size(),
                    h->total_purchase_amount.krw.str().c_str(),
                    h->total_purchase_amount.usd ? h->total_purchase_amount.usd->str().c_str()
                                                 : "-");
        for (const auto& it : h->items) {
            std::printf("  %s (%s) qty=%s last=%s %.*s pl=%s\n", it.symbol.c_str(),
                        it.name.c_str(), it.quantity.str().c_str(), it.last_price.str().c_str(),
                        static_cast<int>(to_string(it.currency).size()),
                        to_string(it.currency).data(), it.profit_loss.amount.str().c_str());
        }
    } else {
        std::fprintf(stderr, "holdings: %s\n", h.error().message.c_str());
    }

    if (auto os = acct.orders(OrderListFilter::Open)) {
        std::printf("open orders: %zu%s\n", os->orders.size(),
                    os->has_next ? " [more pages]" : "");
        for (const auto& o : os->orders) {
            std::printf("  %s %s %.*s %s qty=%s status=%s\n", o.order_id.c_str(),
                        o.symbol.c_str(), static_cast<int>(to_string(o.side).size()),
                        to_string(o.side).data(), o.order_type.wire.c_str(),
                        o.quantity.str().c_str(), o.status.wire.c_str());
        }
    } else {
        std::fprintf(stderr, "orders: %s\n", os.error().message.c_str());
    }

    return 0;
}
