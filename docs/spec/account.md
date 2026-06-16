# Toss Securities API — C++ Porting Spec: Holdings + Buying Power + Commissions

Authoritative source:
- `tossinvest-model-0.1.0/src/account.rs` (types)
- `tossinvest-0.1.0/src/api.rs` (endpoints)
- supporting: `enums.rs`, `scalar.rs`, `enum_macro.rs`, `newtype.rs`, `time.rs`, `order/request.rs`

## 0. Conventions (read first — wrong wire keys silently yield empty data)

- **camelCase rename**: every struct below carries `#[serde(rename_all = "camelCase")]` UNLESS explicitly noted otherwise. Resolve each `snake_case` Rust field to its camelCase wire key (e.g. `last_price` -> `"lastPrice"`, `amount_after_cost` -> `"amountAfterCost"`, `market_country` -> `"marketCountry"`).
- **Two structs are NOT camelCase-renamed** (their fields are single words, so no difference, but note it): `CurrencyBucket` and `Cost` have no `rename_all` attribute. Their fields serialize by their literal Rust name: `krw`, `usd`, `commission`, `tax`.
- **Scalar wire format**: `Dec`, `Ratio`, `Percent`, `IntQty` are ALL JSON **strings** containing a decimal, never JSON numbers (e.g. `"123.45"`, `"0.1077"`). On the wire, parse from string; serialize as string. `AccountSeq` is a JSON **integer** (i64). A `Ratio` is a fraction not a percentage: `"0.1077"` means 10.77%.
- **Enums** use the `open_enum!` macro: they are OPEN — deserialize by matching the wire string to a known variant, else keep the raw string as `Unknown(string)`. Clients MUST tolerate unknown enum values (do not error). Wire form is the literal SCREAMING_SNAKE_CASE / code string shown, NOT derived from the Rust identifier. `Side` (used only in order bodies) is a CLOSED enum (`SCREAMING_SNAKE_CASE`): `Buy`->`"BUY"`, `Sell`->`"SELL"`.
- **`#[serde(default)]`**: marks a field that may be ABSENT from the JSON (treat as `null`/missing -> empty optional). Listed per field below.
- **`Option<T>`** = nullable / may be absent. **`Vec<T>`** = JSON array (may be empty `[]`).
- All four endpoints in this group are **account-scoped**: they require the request header `X-Tossinvest-Account: <accountSeq>` where `<accountSeq>` is the account's `accountSeq` (i64) rendered as a decimal string. Plus the standard `Authorization` bearer header.
- Base URL host is configured separately; paths below are appended to it.

---

## 1. Enums

### MarketCountry (open enum, source `enums.rs`)
Wire = the code string. Variants:
| Rust variant | Wire string |
|---|---|
| `Kr` | `"KR"` |
| `Us` | `"US"` |
| `Unknown(String)` | any other string, preserved verbatim |

### Currency (open enum, source `enums.rs`)
| Rust variant | Wire string |
|---|---|
| `Krw` | `"KRW"` |
| `Usd` | `"USD"` |
| `Unknown(String)` | preserved verbatim |

### AccountType (open enum, source `account.rs`)
| Rust variant | Wire string |
|---|---|
| `Brokerage` | `"BROKERAGE"` |
| `OverseasDerivatives` | `"OVERSEAS_DERIVATIVES"` |
| `PensionSavings` | `"PENSION_SAVINGS"` |
| `ReshoringInvestment` | `"RESHORING_INVESTMENT"` |
| `Unknown(String)` | preserved verbatim |

(Note: only `BROKERAGE` is currently returned in practice, but tolerate the others + unknown.)

---

## 2. Money / scalar helper types

### CurrencyBucket (NO camelCase rename — fields are literal)
Per-currency money bucket. NO cross-currency FX summation; each field is the sum of holdings traded in that currency.
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `krw` | `Dec` | `krw` | decimal string; `"0"` if none |
| `usd` | `Option<Dec>` | `usd` | **`#[serde(default)]`** — absent/null if no overseas holdings. Never treat missing USD as zero. |

Accessor semantics: `.get(KRW)` -> `Some(krw)`; `.get(USD)` -> `usd` (may be None); any other currency -> None.

---

## 3. Per-holding figures (single currency = the holding's own `currency`)

### MarketValue (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `purchase_amount` | `Dec` | `purchaseAmount` |
| `amount` | `Dec` | `amount` |
| `amount_after_cost` | `Dec` | `amountAfterCost` |

### ProfitLoss (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `amount` | `Dec` | `amount` |
| `amount_after_cost` | `Dec` | `amountAfterCost` |
| `rate` | `Ratio` | `rate` |
| `rate_after_cost` | `Ratio` | `rateAfterCost` |

### DailyProfitLoss (camelCase) — no after-cost variant
| Rust field | Rust type | Wire key |
|---|---|---|
| `amount` | `Dec` | `amount` |
| `rate` | `Ratio` | `rate` |

### Cost (NO camelCase rename — fields are literal)
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `commission` | `Dec` | `commission` | |
| `tax` | `Option<Dec>` | `tax` | **`#[serde(default)]`** — absent/null when no tax applies (typically US holdings) |

### HoldingsItem (camelCase) — one held position; ALL numeric fields are in this item's `currency`
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `symbol` | `String` | `symbol` | |
| `name` | `String` | `name` | security name |
| `market_country` | `MarketCountry` | `marketCountry` | open enum |
| `currency` | `Currency` | `currency` | open enum; the unit of every numeric field in this item |
| `quantity` | `Dec` | `quantity` | decimal (fractional US shares possible) |
| `last_price` | `Dec` | `lastPrice` | |
| `average_purchase_price` | `Dec` | `averagePurchasePrice` | |
| `market_value` | `MarketValue` | `marketValue` | nested struct |
| `profit_loss` | `ProfitLoss` | `profitLoss` | nested struct |
| `daily_profit_loss` | `DailyProfitLoss` | `dailyProfitLoss` | nested struct |
| `cost` | `Cost` | `cost` | nested struct |

---

## 4. Aggregate (portfolio-level, currency-bucketed) figures

### OverviewMarketValue (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `amount` | `CurrencyBucket` | `amount` |
| `amount_after_cost` | `CurrencyBucket` | `amountAfterCost` |

### OverviewProfitLoss (camelCase)
Amounts per-currency (CurrencyBucket); rates are FX-blended to KRW (single Ratio).
| Rust field | Rust type | Wire key |
|---|---|---|
| `amount` | `CurrencyBucket` | `amount` |
| `amount_after_cost` | `CurrencyBucket` | `amountAfterCost` |
| `rate` | `Ratio` | `rate` |
| `rate_after_cost` | `Ratio` | `rateAfterCost` |

### OverviewDailyProfitLoss (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `amount` | `CurrencyBucket` | `amount` |
| `rate` | `Ratio` | `rate` |

### HoldingsOverview (camelCase) — top-level payload of GET /holdings
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `total_purchase_amount` | `CurrencyBucket` | `totalPurchaseAmount` | invested principal / cost basis, per currency |
| `market_value` | `OverviewMarketValue` | `marketValue` | nested |
| `profit_loss` | `OverviewProfitLoss` | `profitLoss` | nested |
| `daily_profit_loss` | `OverviewDailyProfitLoss` | `dailyProfitLoss` | nested |
| `items` | `Vec<HoldingsItem>` | `items` | JSON array; empty `[]` if no holdings |

---

## 5. Order-support response types

### BuyingPowerResponse (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `currency` | `Currency` | `currency` |
| `cash_buying_power` | `Dec` | `cashBuyingPower` |

### SellableQuantityResponse (camelCase)
| Rust field | Rust type | Wire key |
|---|---|---|
| `sellable_quantity` | `Dec` | `sellableQuantity` |

### Commission (camelCase)
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `market_country` | `MarketCountry` | `marketCountry` | open enum |
| `commission_rate` | `Ratio` | `commissionRate` | decimal-string ratio |
| `start_date` | `Option<KstDate>` | `startDate` | **`#[serde(default)]`**; `YYYY-MM-DD` string, nullable/absent |
| `end_date` | `Option<KstDate>` | `endDate` | **`#[serde(default)]`**; `YYYY-MM-DD` string, nullable/absent |

`KstDate` = a plain calendar date, wire format `YYYY-MM-DD` (no time component).

### Account (camelCase) — for completeness (returned by GET /accounts, source of accountSeq)
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `account_no` | `String` | `accountNo` | keep as string (preserve leading zeros) |
| `account_seq` | `AccountSeq` (i64) | `accountSeq` | JSON integer; this is the `X-Tossinvest-Account` header value |
| `account_type` | `AccountType` | `accountType` | open enum |

---

## 6. Endpoint request shapes (all account-scoped → require `X-Tossinvest-Account` header)

For every endpoint: also send `Authorization: Bearer <token>`. Header `X-Tossinvest-Account` = the account's `accountSeq` integer rendered as a decimal string. Query string params are url-encoded `key=value`. The `query_opt` helper means: include the param ONLY if the optional value is present; omit the key entirely otherwise.

### 6.1 holdings — `AccountClient::holdings(symbol: Option<&str>)`
- Method: `GET`
- Path: `/api/v1/holdings`
- Query params:
  | wire key | required? | value |
  |---|---|---|
  | `symbol` | optional (omit if not filtering) | the symbol string |
- Body: none
- Response: `HoldingsOverview` (Section 4)

### 6.2 buying_power — `AccountClient::buying_power(currency: Currency)`
- Method: `GET`
- Path: `/api/v1/buying-power`
- Query params:
  | wire key | required? | value |
  |---|---|---|
  | `currency` | required | currency wire string, `"KRW"` or `"USD"` (`Currency::as_wire()`) |
- Body: none
- Response: `BuyingPowerResponse`

### 6.3 sellable_quantity — `AccountClient::sellable_quantity(symbol: &str)`
- Method: `GET`
- Path: `/api/v1/sellable-quantity`
- Query params:
  | wire key | required? | value |
  |---|---|---|
  | `symbol` | required | the symbol string |
- Body: none
- Response: `SellableQuantityResponse`

### 6.4 commissions — `AccountClient::commissions()`
- Method: `GET`
- Path: `/api/v1/commissions`
- Query params: none
- Body: none
- Response: `Vec<Commission>` (JSON array)

---

## 7. Order create/modify request bodies (referenced for body-shape exactness)

These are POST bodies relevant to understanding wire shape; included because the task asked to verify tagging. Source: `order/request.rs`. All are SERIALIZED (request) types (`Serialize`), camelCase unless noted.

### OrderCreateRequest — `#[serde(untagged)]` enum
CRITICAL: **untagged**, not internally/externally tagged. There is NO discriminator field and NO wrapper key. The JSON body IS the inner object directly. Two variants; pick by shape:

**Variant A — QuantityBased (`OrderCreateQuantityBased`, camelCase):**
| Rust field | Rust type | Wire key | Serialization rule |
|---|---|---|---|
| `client_order_id` | `Option<ClientOrderId>` (string) | `clientOrderId` | `skip_serializing_if None` — omit when absent |
| `symbol` | `Symbol` (string) | `symbol` | always |
| `side` | `Side` | `side` | `"BUY"`/`"SELL"` |
| `order_type` | `OrderType` | `orderType` | `"LIMIT"`/`"MARKET"` (open enum) |
| `time_in_force` | `Option<CreateTimeInForce>` | `timeInForce` | `skip_serializing_if None`; values `"DAY"`/`"CLS"` (enum is `rename_all = "UPPERCASE"`) |
| `quantity` | `IntQty` (string, integer) | `quantity` | always; decimal string of an integer |
| `price` | `Option<Dec>` (string) | `price` | `skip_serializing_if None` — required for LIMIT, forbidden for MARKET |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if is_false` — omit when `false`, emit `true` only when set |

**Variant B — AmountBased (`OrderCreateAmountBased`, camelCase) — US MARKET only:**
| Rust field | Rust type | Wire key | Serialization rule |
|---|---|---|---|
| `client_order_id` | `Option<ClientOrderId>` | `clientOrderId` | `skip_serializing_if None` |
| `symbol` | `Symbol` | `symbol` | always |
| `side` | `Side` | `side` | `"BUY"`/`"SELL"` |
| `order_type` | `OrderType` | `orderType` | always `"MARKET"` |
| `order_amount` | `Dec` (string) | `orderAmount` | always; USD amount |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if is_false` |

Distinguisher between the two on the wire: presence of `quantity` (+ optional `price`/`timeInForce`) => QuantityBased; presence of `orderAmount` => AmountBased.

### OrderModifyRequest (camelCase) — POST /api/v1/orders/{id}/modify body
| Rust field | Rust type | Wire key | Serialization rule |
|---|---|---|---|
| `order_type` | `OrderType` | `orderType` | always |
| `quantity` | `Option<IntQty>` | `quantity` | `skip_serializing_if None`; KR requires it, US must omit |
| `price` | `Option<Dec>` | `price` | `skip_serializing_if None` |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if is_false` |

(Order create/modify/cancel endpoints themselves: `POST /api/v1/orders`, `POST /api/v1/orders/{id}/modify`, `POST /api/v1/orders/{id}/cancel` — `{id}` = `OrderId` string. Cancel has no body. These are outside this group but shown for body-shape verification.)
