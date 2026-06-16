# Toss Securities API — Market-data extras + Stock + Market-info — C++ Porting Spec

Authoritative source: `tossinvest-model-0.1.0` (`market_data.rs`, `stock.rs`, `market_info.rs`,
`enums.rs`, `scalar.rs`, `time.rs`, `enum_macro.rs`, `envelope.rs`, `order/request.rs`) and
`tossinvest-0.1.0` (`api.rs`). This document is a field-by-field copy reference. A wrong wire key
silently yields empty/null data, so treat every key as load-bearing.

---

## 0. Cross-cutting conventions (read first)

### 0.1 Response envelope
Every successful (2xx) response body is wrapped:

```json
{ "result": <T> }
```

The typed return value `T` is the value of `"result"`. Error (4xx/5xx) bodies are
`{ "error": <ApiError> }` instead. So e.g. `prices()` returns `result` = a JSON array of
`PriceResponse`; `price_limits()` returns `result` = a single `PriceLimitResponse` object.
Endpoints returning `Vec<T>` put a JSON **array** directly at `result` (no extra wrapper key).

### 0.2 Scalar wire encoding (CRITICAL)
- `Dec` (and `Ratio`, `Percent`, `IntQty`): every monetary/price/quantity/rate value is a JSON
  **string** with `format: decimal`, **never a float**. e.g. `"71500"`, `"0.0123"`, `"-3.5"`.
  Parse/serialize as exact decimals (C++: use a decimal/string-backed type, not `double`).
- `IntQty`: decimal string matching `^\d+$` (non-negative integer); reject negatives/fractions.

### 0.3 Time wire encoding
- `KstDateTime` = `chrono::DateTime<FixedOffset>` → ISO-8601 / RFC-3339 with explicit offset,
  always `+09:00` (KST). Offset preserved, not normalized. e.g. `"2026-06-16T09:00:00+09:00"`.
  US calendar sessions are still KST and can cross midnight into the next KST date.
- `KstDate` = `chrono::NaiveDate` → `"YYYY-MM-DD"`, no time component. e.g. `"2026-06-16"`.

### 0.4 Enum wire encoding
- **Open enums** (`open_enum!` macro): serialize/deserialize as the exact wire literal string
  listed below. Unknown wire values MUST be tolerated and preserved verbatim (model as a value
  carrying the raw string, e.g. an `Unknown(string)` variant). Do NOT reject unknown enum values.
  The wire form is the literal string in each table (already final — NOT transformed by any
  `rename_all`; the macro hard-codes the string).
- **Closed enums** (`Side`): `#[serde(rename_all = "SCREAMING_SNAKE_CASE")]` → `"BUY"` / `"SELL"`.
- `CandleInterval` (request-only, in `tossinvest-0.1.0::api`): NOT serialized as JSON; emitted only
  as a query-string value via `as_wire()`: `OneMinute → "1m"`, `OneDay → "1d"`.

### 0.5 Struct field naming
All response/request structs in this group carry `#[serde(rename_all = "camelCase")]` UNLESS
noted otherwise below. Each field's resolved wire key is given explicitly in every table, so copy
the wire key column directly. Structs WITHOUT `rename_all` are flagged (their field names happen to
already be single lowercase words, so the wire key equals the field name).

### 0.6 `#[serde(default)]` / Option / Vec semantics
- `#[serde(default)]` on an `Option<T>` field ⇒ the key may be **absent** entirely (treat as
  `null`/None). Without `default`, a missing key is a deserialization error. Each table flags which
  fields have `default`.
- `Option<T>` ⇒ JSON `null` OR (when `default`) absent ⇒ None.
- `Vec<T>` ⇒ JSON array; present and required (no `default`) unless stated.

---

## 1. Market-data extras (`market_data.rs`)

### 1.1 `PriceLimitResponse`  (struct, `rename_all = "camelCase"`)
Daily upper/lower price limits. Both limits are `None` for limit-less markets (US).

| Rust field         | Rust type            | Wire key            | Notes                          |
|--------------------|----------------------|---------------------|--------------------------------|
| `timestamp`        | `KstDateTime`        | `timestamp`         | required (data time)           |
| `upper_limit_price`| `Option<Dec>`        | `upperLimitPrice`   | `#[serde(default)]`; decimal-string or null/absent |
| `lower_limit_price`| `Option<Dec>`        | `lowerLimitPrice`   | `#[serde(default)]`; decimal-string or null/absent |
| `currency`         | `Currency` (open enum)| `currency`         | required; `"KRW"`/`"USD"`/unknown |

### 1.2 `Candle`  (struct, `rename_all = "camelCase"`)
One OHLCV bar; `timestamp` is the bar **open** time.

| Rust field    | Rust type             | Wire key      | Notes                 |
|---------------|-----------------------|---------------|-----------------------|
| `timestamp`   | `KstDateTime`         | `timestamp`   | required; bar start time |
| `open_price`  | `Dec`                 | `openPrice`   | required; decimal-string |
| `high_price`  | `Dec`                 | `highPrice`   | required; decimal-string |
| `low_price`   | `Dec`                 | `lowPrice`    | required; decimal-string |
| `close_price` | `Dec`                 | `closePrice`  | required; decimal-string |
| `volume`      | `Dec`                 | `volume`      | required; decimal-string |
| `currency`    | `Currency` (open enum)| `currency`    | required               |

### 1.3 `CandlePageResponse`  (struct, `rename_all = "camelCase"`)
A page of candles; feed `next_before` back as the `before` cursor to fetch older bars.

| Rust field    | Rust type                | Wire key     | Notes                                |
|---------------|--------------------------|--------------|--------------------------------------|
| `candles`     | `Vec<Candle>`            | `candles`    | required; array, up to 200, descending in time |
| `next_before` | `Option<KstDateTime>`    | `nextBefore` | `#[serde(default)]`; null/absent on last page |

### 1.4 `CandleInterval`  (request-only enum, `tossinvest-0.1.0::api`)
Not a JSON type. Used only as a query value. Variants and their `as_wire()`:

| Variant     | Query value |
|-------------|-------------|
| `OneMinute` | `1m`        |
| `OneDay`    | `1d`        |

---

## 2. Stock reference data (`stock.rs`)

### 2.1 Enums (all `open_enum!` — tolerate + preserve unknown values)

`Market`:
| Variant              | Wire     |
|----------------------|----------|
| `Kospi`              | `KOSPI`  |
| `Kosdaq`             | `KOSDAQ` |
| `Nyse`               | `NYSE`   |
| `Nasdaq`             | `NASDAQ` |
| `Amex`               | `AMEX`   |
| `KrEtc`              | `KR_ETC` |
| `UsEtc`              | `US_ETC` |

`SecurityType`:
| Variant              | Wire                  |
|----------------------|-----------------------|
| `Stock`              | `STOCK`               |
| `ForeignStock`       | `FOREIGN_STOCK`       |
| `DepositaryReceipt`  | `DEPOSITARY_RECEIPT`  |
| `InfrastructureFund` | `INFRASTRUCTURE_FUND` |
| `Reit`               | `REIT`                |
| `Etf`                | `ETF`                 |
| `ForeignEtf`         | `FOREIGN_ETF`         |
| `Etn`                | `ETN`                 |
| `StockWarrants`      | `STOCK_WARRANTS`      |

`ListingStatus`:
| Variant     | Wire        |
|-------------|-------------|
| `Scheduled` | `SCHEDULED` |
| `Active`    | `ACTIVE`    |
| `Delisted`  | `DELISTED`  |

`WarningType`:
| Variant                | Wire                     |
|------------------------|--------------------------|
| `LiquidationTrading`   | `LIQUIDATION_TRADING`    |
| `Overheated`           | `OVERHEATED`             |
| `InvestmentWarning`    | `INVESTMENT_WARNING`     |
| `InvestmentRisk`       | `INVESTMENT_RISK`        |
| `ViStaticAndDynamic`   | `VI_STATIC_AND_DYNAMIC`  |
| `ViStatic`             | `VI_STATIC`              |
| `ViDynamic`            | `VI_DYNAMIC`             |
| `StockWarrants`        | `STOCK_WARRANTS`         |

### 2.2 `KrMarketDetail`  (nested struct, `rename_all = "camelCase"`)
KR-specific per-stock trading-status flags. Appears nested inside `StockInfo.korean_market_detail`.

| Rust field             | Rust type        | Wire key              | Notes                                  |
|------------------------|------------------|-----------------------|----------------------------------------|
| `liquidation_trading`  | `bool`           | `liquidationTrading`  | required                               |
| `nxt_supported`        | `bool`           | `nxtSupported`        | required                               |
| `krx_trading_suspended`| `bool`           | `krxTradingSuspended` | required                               |
| `nxt_trading_suspended`| `Option<bool>`   | `nxtTradingSuspended` | `#[serde(default)]`; null/absent when NXT unsupported |

### 2.3 `StockInfo`  (struct, `rename_all = "camelCase"`)
Reference data for one symbol.

| Rust field             | Rust type                    | Wire key             | Notes                              |
|------------------------|------------------------------|----------------------|------------------------------------|
| `symbol`               | `String`                     | `symbol`             | required; KR 6-digit numeric, US ticker |
| `name`                 | `String`                     | `name`               | required; Korean name              |
| `english_name`         | `String`                     | `englishName`        | required                           |
| `isin_code`            | `String`                     | `isinCode`           | required; ISIN (ISO 6166)          |
| `market`               | `Market` (open enum)         | `market`             | required                           |
| `security_type`        | `SecurityType` (open enum)   | `securityType`       | required                           |
| `is_common_share`      | `bool`                       | `isCommonShare`      | required; true=common, false=preferred |
| `status`               | `ListingStatus` (open enum)  | `status`             | required                           |
| `currency`             | `Currency` (open enum)       | `currency`           | required                           |
| `list_date`            | `Option<KstDate>`            | `listDate`           | `#[serde(default)]`; `YYYY-MM-DD` or null/absent |
| `delist_date`          | `Option<KstDate>`            | `delistDate`         | `#[serde(default)]`; null/absent for active stocks |
| `shares_outstanding`   | `Dec`                        | `sharesOutstanding`  | required; decimal-string           |
| `leverage_factor`      | `Option<Dec>`                | `leverageFactor`     | `#[serde(default)]`; null/absent if not leveraged |
| `korean_market_detail` | `Option<KrMarketDetail>`     | `koreanMarketDetail` | `#[serde(default)]`; nested struct; null/absent for US |

### 2.4 `StockWarning`  (struct, `rename_all = "camelCase"`)
One buy-warning entry. Endpoint returns `Vec<StockWarning>`.

| Rust field     | Rust type                  | Wire key      | Notes                                  |
|----------------|----------------------------|---------------|----------------------------------------|
| `warning_type` | `WarningType` (open enum)  | `warningType` | required                               |
| `exchange`     | `Option<String>`           | `exchange`    | `#[serde(default)]`; null/absent if not exchange-specific |
| `start_date`   | `Option<KstDate>`          | `startDate`   | `#[serde(default)]`; `YYYY-MM-DD` or null/absent |
| `end_date`     | `Option<KstDate>`          | `endDate`     | `#[serde(default)]`; null/absent       |

---

## 3. Market info: FX + calendars (`market_info.rs`)

### 3.1 `RateChangeType`  (`open_enum!`)
| Variant | Wire    |
|---------|---------|
| `Up`    | `UP`    |
| `Equal` | `EQUAL` |
| `Down`  | `DOWN`  |

### 3.2 `ExchangeRateResponse`  (struct, `rename_all = "camelCase"`)
KRW↔USD reference FX rate with a validity window (~1-minute refresh). All fields required.

| Rust field         | Rust type                   | Wire key          | Notes                              |
|--------------------|-----------------------------|-------------------|------------------------------------|
| `base_currency`    | `Currency` (open enum)      | `baseCurrency`    | required                           |
| `quote_currency`   | `Currency` (open enum)      | `quoteCurrency`   | required                           |
| `rate`             | `Dec`                       | `rate`            | required; decimal-string (buy rate)|
| `mid_rate`         | `Dec`                       | `midRate`         | required; decimal-string (mid/매매기준율) |
| `basis_point`      | `Dec`                       | `basisPoint`      | required; decimal-string, may be negative |
| `rate_change_type` | `RateChangeType` (open enum)| `rateChangeType`  | required; `UP`/`EQUAL`/`DOWN`/unknown |
| `valid_from`       | `KstDateTime`               | `validFrom`       | required                           |
| `valid_until`      | `KstDateTime`               | `validUntil`      | required                           |

### 3.3 KR calendar

#### `KrMarketCalendarResponse`  (struct, `rename_all = "camelCase"`)
| Rust field             | Rust type      | Wire key              | Notes    |
|------------------------|----------------|-----------------------|----------|
| `today`                | `KrMarketDay`  | `today`               | required |
| `previous_business_day`| `KrMarketDay`  | `previousBusinessDay` | required |
| `next_business_day`    | `KrMarketDay`  | `nextBusinessDay`     | required |

#### `KrMarketDay`  (struct — **NO `rename_all`**; field names already lowercase single words)
| Rust field   | Rust type                  | Wire key     | Notes                                  |
|--------------|----------------------------|--------------|----------------------------------------|
| `date`       | `KstDate`                  | `date`       | required; `YYYY-MM-DD`                  |
| `integrated` | `Option<IntegratedHour>`   | `integrated` | `#[serde(default)]`; nested; null/absent on full holiday |

#### `IntegratedHour`  (nested struct, `rename_all = "camelCase"`)
Each session is independently nullable.

| Rust field       | Rust type                       | Wire key        | Notes                          |
|------------------|---------------------------------|-----------------|--------------------------------|
| `pre_market`     | `Option<PreMarketSession>`      | `preMarket`     | `#[serde(default)]`; nested    |
| `regular_market` | `Option<RegularMarketSession>`  | `regularMarket` | `#[serde(default)]`; nested    |
| `after_market`   | `Option<AfterMarketSession>`    | `afterMarket`   | `#[serde(default)]`; nested    |

#### `PreMarketSession`  (nested struct, `rename_all = "camelCase"`)
| Rust field                       | Rust type               | Wire key                      | Notes                       |
|----------------------------------|-------------------------|-------------------------------|-----------------------------|
| `start_time`                     | `KstDateTime`           | `startTime`                   | required                    |
| `single_price_auction_start_time`| `Option<KstDateTime>`   | `singlePriceAuctionStartTime` | `#[serde(default)]`; null/absent |
| `end_time`                       | `KstDateTime`           | `endTime`                     | required                    |

#### `RegularMarketSession`  (nested struct, `rename_all = "camelCase"`)
| Rust field                       | Rust type               | Wire key                      | Notes                       |
|----------------------------------|-------------------------|-------------------------------|-----------------------------|
| `start_time`                     | `KstDateTime`           | `startTime`                   | required                    |
| `single_price_auction_start_time`| `Option<KstDateTime>`   | `singlePriceAuctionStartTime` | `#[serde(default)]`; null/absent (closing auction, KRX basis) |
| `end_time`                       | `KstDateTime`           | `endTime`                     | required                    |

#### `AfterMarketSession`  (nested struct, `rename_all = "camelCase"`)
| Rust field                     | Rust type               | Wire key                    | Notes                       |
|--------------------------------|-------------------------|-----------------------------|-----------------------------|
| `start_time`                   | `KstDateTime`           | `startTime`                 | required                    |
| `single_price_auction_end_time`| `Option<KstDateTime>`   | `singlePriceAuctionEndTime` | `#[serde(default)]`; null/absent |
| `end_time`                     | `KstDateTime`           | `endTime`                   | required                    |

### 3.4 US calendar

#### `UsMarketCalendarResponse`  (struct, `rename_all = "camelCase"`)
| Rust field             | Rust type      | Wire key              | Notes    |
|------------------------|----------------|-----------------------|----------|
| `today`                | `UsMarketDay`  | `today`               | required |
| `previous_business_day`| `UsMarketDay`  | `previousBusinessDay` | required |
| `next_business_day`    | `UsMarketDay`  | `nextBusinessDay`     | required |

#### `UsMarketDay`  (struct, `rename_all = "camelCase"`)
Times are KST and can cross midnight. All four sessions are `None` on a full holiday.

| Rust field       | Rust type             | Wire key        | Notes                          |
|------------------|-----------------------|-----------------|--------------------------------|
| `date`           | `KstDate`             | `date`          | required; `YYYY-MM-DD` (US-local day) |
| `day_market`     | `Option<UsSession>`   | `dayMarket`     | `#[serde(default)]`; nested; Toss-specific |
| `pre_market`     | `Option<UsSession>`   | `preMarket`     | `#[serde(default)]`; nested    |
| `regular_market` | `Option<UsSession>`   | `regularMarket` | `#[serde(default)]`; nested    |
| `after_market`   | `Option<UsSession>`   | `afterMarket`   | `#[serde(default)]`; nested    |

#### `UsSession`  (nested struct, `rename_all = "camelCase"`)
All four US sessions share this shape; both fields required.

| Rust field   | Rust type     | Wire key    | Notes                              |
|--------------|---------------|-------------|------------------------------------|
| `start_time` | `KstDateTime` | `startTime` | required (KST)                     |
| `end_time`   | `KstDateTime` | `endTime`   | required (KST; may be next day)    |

---

## 4. Endpoint request shapes (`tossinvest-0.1.0::api`)

Base host is configured on the client; paths below are appended. All endpoints in this group are
`GET` (no POST bodies). The success payload is unwrapped from `{ "result": ... }`. Query params are
written with their EXACT wire keys; optional params are omitted entirely when absent (not sent as
empty). Multi-symbol params are comma-joined into a single value.

| Method | Path | Query params (exact wire key → value) | Returns (`result` =) |
|--------|------|----------------------------------------|----------------------|
| GET | `/api/v1/price-limits` | `symbol` = symbol (required) | `PriceLimitResponse` |
| GET | `/api/v1/candles` | `symbol` = symbol (required); `interval` = `1m`\|`1d` (required, from `CandleInterval`); `count` = u32 as string (optional); `before` = cursor string (optional, the prior page's `nextBefore`) | `CandlePageResponse` |
| GET | `/api/v1/stocks` | `symbols` = comma-joined list, e.g. `005930,AAPL` (required) | `Vec<StockInfo>` (JSON array) |
| GET | `/api/v1/stocks/{symbol}/warnings` | none (`{symbol}` is a path segment; substitute the raw symbol) | `Vec<StockWarning>` (JSON array) |
| GET | `/api/v1/exchange-rate` | `baseCurrency` = `Currency.as_wire()` e.g. `KRW` (required); `quoteCurrency` = `Currency.as_wire()` e.g. `USD` (required); `dateTime` = string (optional) | `ExchangeRateResponse` |
| GET | `/api/v1/market-calendar/KR` | `date` = string `YYYY-MM-DD` (optional) | `KrMarketCalendarResponse` |
| GET | `/api/v1/market-calendar/US` | `date` = string `YYYY-MM-DD` (optional) | `UsMarketCalendarResponse` |

Notes:
- `price_limits(symbol)` → query key is **`symbol`** (singular).
- `candles(symbol, interval, count, before)` → `interval` value comes from `CandleInterval::as_wire()`
  (`1m`/`1d`), NOT the enum name; `count`/`before` omitted when `None`.
- `stocks(symbols)` and `prices(symbols)` use the **`symbols`** (plural) key with comma-joined values.
- `stock_warnings(symbol)` puts the symbol in the PATH (`/stocks/{symbol}/warnings`), with NO query.
- `exchange_rate` keys are **`baseCurrency`** / **`quoteCurrency`** / **`dateTime`** (camelCase),
  and the values are the currency wire strings (`KRW`/`USD`), not enum variant names.
- Calendar endpoints take an OPTIONAL **`date`** query key; the country (`KR`/`US`) is in the PATH.

---

## 5. POST order body shapes (reference — `order/request.rs`)

(Not part of the market group's endpoints, but documented per request. Order-creation endpoints are
account-scoped: `POST /api/v1/orders`, `POST /api/v1/orders/{id}/modify`,
`POST /api/v1/orders/{id}/cancel`. `cancel` has no body.)

### 5.1 `OrderCreateRequest` (body of `POST /api/v1/orders`)
`#[serde(untagged)]` — the body IS the inner object directly (NO tag field, NO wrapper). The
deserializer/serializer picks a variant purely by shape. Exactly one of:

**Variant `QuantityBased` → `OrderCreateQuantityBased`** (`rename_all = "camelCase"`):

| Rust field                | Rust type                   | Wire key                | Serialization rule |
|---------------------------|-----------------------------|-------------------------|--------------------|
| `client_order_id`         | `Option<ClientOrderId>`     | `clientOrderId`         | `skip_serializing_if = Option::is_none` (omit when None) |
| `symbol`                  | `Symbol`                    | `symbol`                | always             |
| `side`                    | `Side` (`BUY`/`SELL`)       | `side`                  | always             |
| `order_type`              | `OrderType` (`LIMIT`/`MARKET`)| `orderType`           | always             |
| `time_in_force`           | `Option<CreateTimeInForce>` | `timeInForce`           | `skip_serializing_if` None; values `DAY`/`CLS` (UPPERCASE; `CreateTimeInForce` is `rename_all = "UPPERCASE"`) |
| `quantity`                | `IntQty`                    | `quantity`              | always; decimal-string integer |
| `price`                   | `Option<Dec>`               | `price`                 | `skip_serializing_if` None (required for LIMIT, forbidden for MARKET) |
| `confirm_high_value_order`| `bool`                      | `confirmHighValueOrder` | `skip_serializing_if = is_false` (omit when false) |

**Variant `AmountBased` → `OrderCreateAmountBased`** (US `MARKET` only; `rename_all = "camelCase"`):

| Rust field                | Rust type                | Wire key                | Serialization rule |
|---------------------------|--------------------------|-------------------------|--------------------|
| `client_order_id`         | `Option<ClientOrderId>`  | `clientOrderId`         | `skip_serializing_if` None |
| `symbol`                  | `Symbol`                 | `symbol`                | always             |
| `side`                    | `Side`                   | `side`                  | always             |
| `order_type`              | `OrderType` (always `MARKET`)| `orderType`         | always             |
| `order_amount`            | `Dec`                    | `orderAmount`           | always; decimal-string (USD) |
| `confirm_high_value_order`| `bool`                   | `confirmHighValueOrder` | `skip_serializing_if = is_false` |

Idempotency / retryability: a create request is retryable iff `clientOrderId` is present.

### 5.2 `OrderModifyRequest` (body of `POST /api/v1/orders/{id}/modify`, `rename_all = "camelCase"`)
| Rust field                | Rust type        | Wire key                | Serialization rule |
|---------------------------|------------------|-------------------------|--------------------|
| `order_type`              | `OrderType`      | `orderType`             | always             |
| `quantity`                | `Option<IntQty>` | `quantity`              | `skip_serializing_if` None (KR: required; US: must be omitted) |
| `price`                   | `Option<Dec>`    | `price`                 | `skip_serializing_if` None |
| `confirm_high_value_order`| `bool`           | `confirmHighValueOrder` | `skip_serializing_if = is_false` |
