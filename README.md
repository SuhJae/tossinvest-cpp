# tossinvest

C++ client for the **Toss Securities (토스증권) Open API** — a faithful port of
[`tossinvest-rust`](https://github.com/SuhJae/tossinvest-rust).

- Exact decimals (`Decimal`, never `float`), parsed/serialized as JSON strings
- Unknown-tolerant open enums — an unrecognized wire value is preserved verbatim, never throws
- Status-split envelope decoding — 2xx decodes the `{result}` success body, 4xx/5xx the `{error}` body
- Account-scoped `AccountClient` handle so the `X-Tossinvest-Account` header is unforgettable
- Replay-testable order FSM plus a single-writer reconciler with a wait-free `Snapshot`

> Status: alpha. The stateless stack (model → rate → client) **and** the
> stateful/observable layer (`StateHandle`) are implemented. APIs may change until `0.1.0`.

## Install

`tossinvest` builds with CMake (>= 3.21, C++23) and resolves its dependencies
(`nlohmann_json`, `cpr`) via vcpkg:

```bash
git clone https://github.com/SuhJae/tossinvest-cpp
cd tossinvest-cpp
cmake -S . -B build \
  -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

The libraries export as `toss::model`, `toss::client`, and `toss::state`.

## Quickstart

`TossClient` is synchronous; every call returns `toss::Result<T>`
(`std::expected<T, toss::Error>`) — no exceptions cross the API boundary.

```cpp
#include <print>
#include "toss/client/client.hpp"

int main() {
    auto creds = toss::Credentials::from_env();   // TOSSINVEST_CLIENT_ID / _SECRET
    if (!creds) return 1;
    toss::TossClient client(*creds);

    // Market data (no account needed).
    auto prices = client.prices({"005930", "AAPL"});
    if (prices) {
        for (const auto& p : *prices)
            std::println("{} {} {}", p.symbol, p.last_price.str(),
                         static_cast<int>(p.currency));
    }

    // Account-scoped calls send the X-Tossinvest-Account header automatically.
    auto accounts = client.accounts();
    if (accounts && !accounts->empty()) {
        toss::AccountClient acct = client.account(accounts->front().account_seq);
        auto holdings = acct.holdings();
        if (holdings)
            std::println("positions: {}", holdings->items.size());
    }
}
```

Response models live under `toss/model/*.hpp` (e.g. `#include "toss/model/holdings.hpp"`).

## Stateful layer (`StateHandle`)

`StateHandle` spawns and owns exactly one reconciler thread that centralizes all
polling on the synchronous client. The UI never polls: it reads an immutable
`Snapshot` per frame (wait-free) and drains a `Delta` stream for what changed.
Mutations are optimistic — a provisional order row appears immediately and the
reconciler confirms or reverts it.

```cpp
#include "toss/state/state_handle.hpp"

auto creds = toss::Credentials::from_env();
toss::TossClient client(*creds);

// The handle takes the client by value; spawn() seeds the price-watch set.
auto handle = toss::state::StateHandle::spawn(
    std::move(client), account_seq, {"005930", "AAPL"});

std::shared_ptr<const toss::state::Snapshot> snap = handle.snapshot();  // wait-free
for (const auto& row : snap->market.watch)
    std::println("{} {}", row.symbol, row.last.str());

handle.refresh();                              // pull the next poll forward
for (const auto& delta : handle.drain_deltas())
    /* apply change to the UI */;
// ~StateHandle requests stop and joins the reconciler thread.
```

## Consume

The package installs a config-mode CMake export. Downstream:

```cmake
find_package(tossinvest CONFIG REQUIRED)   # transitively finds nlohmann_json + cpr
target_link_libraries(app PRIVATE toss::client)   # pulls toss::model + headers
```

Three supported paths:

- **Installed prefix + `find_package`** — `cmake --install build --prefix <prefix>`,
  then point the consumer at it with `-DCMAKE_PREFIX_PATH=<prefix>`.
- **vcpkg** — ship `tossinvest` as an overlay port (`-DVCPKG_OVERLAY_PORTS=...`) or a
  custom git registry; the toolchain relocates the config to `share/tossinvest`.
- **CPM.cmake** — `CPMAddPackage(NAME tossinvest GITHUB_REPOSITORY SuhJae/tossinvest-cpp
  GIT_TAG v0.1.0 OPTIONS "TOSSINVEST_BUILD_TOOLS OFF")`; works as a subproject with no
  install step (`toss::client` is the in-tree ALIAS, so linking is identical).

## License

Licensed under the [Apache License, Version 2.0](./LICENSE).
