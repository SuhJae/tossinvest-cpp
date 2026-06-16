# CONTRACT — toss::client / toss::model integration skeleton

This is the binding interface contract for the three implementation groups
(**market**, **account**, **orders**). The skeleton compiles cleanly and every
endpoint method returns `make_error(ErrorKind::Internal, "not implemented: <name>")`.
Each group fills ONLY its own files (see "File ownership" below) so the three
efforts merge without conflicts.

---

## 1. Impl helper signatures (the only transport surface)

`TossClient::Impl` is defined in the NON-INSTALLED header
`libs/client/src/client_impl.hpp` (so endpoint methods can live in separate
`.cpp` files). All endpoint `.cpp` files `#include "client_impl.hpp"`. Helpers,
in namespace `toss`:

```cpp
// Valid bearer token, refreshed via client-credentials when stale.
Result<std::string> Impl::token();

// Authenticated GET -> unwrapped `result`. When account_seq is set, adds header
// {"X-Tossinvest-Account": std::to_string(*account_seq)} (account-scoped endpoints).
Result<nlohmann::json> Impl::get_result(
    const std::string& path,
    const cpr::Parameters& params,
    std::optional<std::int64_t> account_seq = std::nullopt);

// Authenticated POST of a JSON body (Content-Type: application/json,
// Authorization: Bearer ...) -> unwrapped `result`, same {result}/{error}
// envelope handling as get_result. When account_seq is set, adds the
// X-Tossinvest-Account header. An EMPTY body string sends no JSON body
// (use this for cancel_order, which has no body).
Result<nlohmann::json> Impl::post_result(
    const std::string& path,
    const std::string& json_body,
    std::optional<std::int64_t> account_seq = std::nullopt);
```

Envelope behaviour (shared by both helpers, via `Impl::unwrap`):
- transport error -> `ErrorKind::Network`
- body not parseable as JSON -> `ErrorKind::Decode`
- 2xx with no `result` key -> `ErrorKind::Decode` ("missing 'result' envelope")
- 2xx -> returns `body.at("result")`
- non-2xx -> `ErrorKind::Api` (uses `error.message` when present)

Decoding helper (namespace `toss::detail`, in `client_impl.hpp`):

```cpp
template <class T> Result<T> detail::decode(Result<nlohmann::json> r, const char* what);
// also: detail::join_csv(const std::vector<std::string>&), detail::now_unix()
```

Usage pattern for an endpoint:
```cpp
return detail::decode<RetType>(
    impl_->get_result("/api/v1/...", cpr::Parameters{{"key", value}} /*, account_seq*/),
    "method_name");
```

---

## 2. How AccountClient passes the account

`AccountClient` (declared in `libs/client/include/toss/client/client.hpp`) is a
lightweight, copyable handle holding a NON-OWNING `TossClient::Impl*` plus an
`std::int64_t account_seq_`. It is created only via:

```cpp
AccountClient TossClient::account(std::int64_t seq);   // returns AccountClient(impl_.get(), seq)
```

It is valid only while the parent `TossClient` is alive. Inside every
`AccountClient` method, pass `account_seq_` as the third argument to the Impl
helper so the `X-Tossinvest-Account: <seq>` header is sent:

```cpp
// GET (account-scoped):
impl_->get_result("/api/v1/holdings", params, account_seq_);
// POST (account-scoped); cancel sends an empty body string:
impl_->post_result("/api/v1/orders", nlohmann::json(req).dump(), account_seq_);
impl_->post_result("/api/v1/orders/" + id + "/cancel", "", account_seq_);
```

Account-AGNOSTIC `TossClient` methods (prices, orderbook, trades, accounts, and
the whole market group) omit the third arg (defaults to `std::nullopt`, no
account header).

---

## 3. Model file layout per group

Each model header declares `void from_json(const nlohmann::json&, T&);` for every
response type (nlohmann ADL hook; the client unwraps the envelope first and
catches exceptions). Request types additionally declare
`void to_json(nlohmann::json&, const T&);`. Structs have all fields defaulted.
Open enums (Market, SecurityType, OrderStatus, ...) are stubbed as a struct
holding the raw wire string — implementers MUST preserve unknown wire values.

| Group   | Model headers (`libs/model/include/toss/model/`)            | Model sources (`libs/model/src/`)            | Client file (`libs/client/src/`) |
|---------|-------------------------------------------------------------|----------------------------------------------|----------------------------------|
| market  | `price_limits.hpp`, `candle.hpp`, `stock.hpp`, `market_info.hpp` | `price_limits.cpp`, `candle.cpp`, `stock.cpp`, `market_info.cpp` | `client_market.cpp` |
| account | `holdings.hpp`, `account_info.hpp`                          | `holdings.cpp`, `account_info.cpp`           | `client_account.cpp` |
| orders  | `order.hpp`, `order_request.hpp`                            | `order.cpp`, `order_request.cpp`             | `client_orders.cpp` |

Endpoint methods owned by each client file:
- **market** (`TossClient`): `price_limits`, `candles`, `stocks`, `stock_warnings`, `exchange_rate`, `kr_market_calendar`, `us_market_calendar`.
- **account** (`AccountClient`): `holdings`, `buying_power`, `sellable_quantity`, `commissions`.
- **orders** (`AccountClient`): `create_order`, `modify_order`, `cancel_order`, `orders`, `get_order`.

All endpoint method SIGNATURES and return types are already declared in
`client.hpp` (per the specs); implementers fill the bodies and the model
`from_json`/`to_json` — they do NOT change the public signatures.

---

## 4. Rules for implement agents

1. Edit ONLY your group's files (the row above). Do not touch another group's
   model or client files, `client.hpp`, `client.cpp`, or `client_impl.hpp`.
2. Do NOT change public method signatures in `client.hpp`. If a signature is
   genuinely wrong vs. the spec, flag it — do not silently edit shared headers.
3. `client_impl.hpp` is the shared transport surface and is FROZEN. Use
   `impl_->get_result` / `impl_->post_result` / `detail::decode`; do not add
   helpers there.
4. CMake source lists are already populated for every stub file — no
   CMakeLists edits are needed unless you add a brand-new file (coordinate
   first; new files must stay within your group).
5. Reference the wire keys verbatim from `docs/spec/{market,account,orders}.md`.
   A wrong key silently yields empty data.
6. Keep the build green: `cmake --build build -j` and `ctest --test-dir build`
   must pass after your change.
