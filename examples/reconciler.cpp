// Example for toss::state -- spawns the reconciler against the real API and prints
// a few successive snapshots while it polls.
//
// Authenticates with credentials read from the environment (TOSSINVEST_CLIENT_ID /
// TOSSINVEST_CLIENT_SECRET), resolves the first account, watches the account's
// holdings symbols (falling back to SSPC if the portfolio is empty), spawns the
// StateHandle reconciler jthread, samples 3 snapshots ~1s apart, then shuts down.
// Success = it authenticates, the generation advances across snapshots, and it reads
// live data without crash/deadlock. Empty or closed-market data (no orders, flat
// book) is fine and never an error.
//
//   build: cmake --build build --target reconciler   (needs -DTOSSINVEST_BUILD_EXAMPLES=ON)
//   run:   TOSSINVEST_CLIENT_ID=... TOSSINVEST_CLIENT_SECRET=... ./build/examples/reconciler [SYMBOL]
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "toss/client/client.hpp"
#include "toss/state/state_handle.hpp"

using namespace toss;
using namespace std::chrono_literals;

namespace {

void print_snapshot(int n, const state::Snapshot* s) {
    if (!s) {
        std::printf("[snap %d] <null>\n", n);
        return;
    }
    // Count watch rows that have a non-zero last price (priced rows).
    std::size_t priced = 0;
    for (const auto& row : s->market.watch) {
        if (!row.last.is_zero()) ++priced;
    }
    // Selected book best bid/ask.
    std::string bid = "-", ask = "-";
    if (s->market.book) {
        if (!s->market.book->bids.empty()) bid = s->market.book->bids.front().price.str();
        if (!s->market.book->asks.empty()) ask = s->market.book->asks.front().price.str();
    }
    const std::size_t holdings_n = s->portfolio.holdings ? s->portfolio.holdings->items.size() : 0;
    std::printf(
        "[snap %d] gen=%llu connected=%s status=%s | watch=%zu priced=%zu selected=%s "
        "bid=%s ask=%s | orders=%zu holdings=%zu\n",
        n, static_cast<unsigned long long>(s->generation), s->connected ? "true" : "false",
        s->status.empty() ? "-" : s->status.c_str(), s->market.watch.size(), priced,
        s->market.selected_symbol.empty() ? "-" : s->market.selected_symbol.c_str(), bid.c_str(),
        ask.c_str(), s->portfolio.orders.size(), holdings_n);
}

}  // namespace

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
    if (accts->empty()) {
        std::fprintf(stderr, "no accounts to scope; cannot spawn reconciler\n");
        return 3;
    }
    const std::int64_t seq = accts->front().account_seq;
    std::printf("authenticated. %zu account(s); scoping seq=%lld\n", accts->size(),
                static_cast<long long>(seq));

    // Build the watch set from the account's holdings symbols; fall back to a known
    // liquid symbol (or argv[1]) so there is always something to price-poll.
    std::vector<std::string> watch;
    if (auto h = client.account(seq).holdings()) {
        for (const auto& it : h->items) watch.push_back(it.symbol);
    }
    if (watch.empty()) watch.push_back(argc > 1 ? argv[1] : "SSPC");
    std::printf("watch set (%zu): ", watch.size());
    for (const auto& s : watch) std::printf("%s ", s.c_str());
    std::printf("\n");

    // Spawn the reconciler. It moves the client in (so the borrowed AccountClient's
    // parent always outlives every call) and begins polling immediately.
    auto handle = state::StateHandle::spawn(std::move(client), seq, watch);

    // Sample 3 successive snapshots ~1s apart while the reconciler polls (~3s total).
    std::uint64_t last_gen = 0;
    bool advanced = false;
    for (int i = 1; i <= 3; ++i) {
        std::this_thread::sleep_for(1s);
        auto snap = handle.snapshot();
        print_snapshot(i, snap.get());
        if (snap && snap->generation > last_gen) advanced = true;
        if (snap) last_gen = snap->generation;
    }

    handle.shutdown();
    std::printf("shutdown ok. generation %s across samples (final gen=%llu)\n",
                advanced ? "ADVANCED" : "did not advance",
                static_cast<unsigned long long>(last_gen));
    // Success iff the reconciler made progress (generation advanced as it folded
    // live sweeps/prices/holdings into the snapshot).
    return advanced ? 0 : 4;
}
