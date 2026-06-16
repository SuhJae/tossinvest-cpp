# Orders — C++ Porting Spec

Authoritative source: `tossinvest-model-0.1.0` (`src/order/*.rs`, `src/enums.rs`,
`src/newtype.rs`, `src/scalar.rs`, `src/time.rs`) and `tossinvest-0.1.0` (`src/api.rs`).
This is a field-by-field, wire-exact reference. A wrong wire key silently produces empty
data — copy keys verbatim.

## Global conventions (verified against the crate)

- Request structs use `#[serde(rename_all = "camelCase")]` → snake_case Rust field names
  map to lowerCamelCase JSON keys.
- All scalar money/price/quantity values are JSON **strings** with `format: decimal`,
  never numbers/floats. (`Dec`, `IntQty`, `Ratio`, `Percent` all (de)serialize as decimal
  strings via `collect_str` / parse.) Example: quantity `10` is wire `"10"`, price
  `123.45` is wire `"123.45"`.
- `IntQty` validates `^\d+$` (non-negative integer) on parse; serializes as a string.
- Open enums (`open_enum!`): serialize as their wire string; on deserialize an unknown
  value is preserved verbatim (`Unknown(String)`). Clients MUST tolerate unknown enum
  values. `as_wire()` gives the literal string.
- `Side` is a CLOSED enum, `#[serde(rename_all = "SCREAMING_SNAKE_CASE")]` →
  `Buy` → `"BUY"`, `Sell` → `"SELL"`.
- String newtypes (`OrderId`, `Symbol`, `ClientOrderId`, `Cursor`) are
  `#[serde(transparent)]` → on the wire they are just bare JSON strings.
- Timestamps `KstDateTime` = RFC 3339 / ISO 8601 with explicit `+09:00` offset, e.g.
  `"2026-06-16T13:45:00+09:00"`. Dates `KstDate` = `"YYYY-MM-DD"`.
- Success responses are wrapped in an envelope `{ "result": <T> }`; the client decodes
  `ApiResponse<T>` and returns `.result`. The type tables below describe `<T>` (the inner
  object), NOT the envelope. Implementer must unwrap `result` first.
- Error responses (4xx/5xx) are `{ "error": <ApiError> }`.
- All order endpoints below are **account-scoped**: they require the
  `X-Tossinvest-Account: <accountSeq>` header (integer account sequence) plus
  `Authorization: Bearer <token>`. POST bodies are `Content-Type: application/json`.
  All paths are relative to the API base; the literal path strings are as shown.

---

## Enums

### `OrderType` (open enum) — wire string
| Variant | Wire |
|---|---|
| `Limit` | `"LIMIT"` |
| `Market` | `"MARKET"` |

### `Side` (closed enum) — wire string
| Variant | Wire |
|---|---|
| `Buy` | `"BUY"` |
| `Sell` | `"SELL"` |

### `TimeInForce` (open enum, RESPONSE side; superset) — wire string
| Variant | Wire |
|---|---|
| `Day` | `"DAY"` |
| `Cls` | `"CLS"` |
| `Opg` | `"OPG"` (response-only) |

### `CreateTimeInForce` (REQUEST side, `rename_all = "UPPERCASE"`) — wire string
| Variant | Wire |
|---|---|
| `Day` | `"DAY"` |
| `Cls` | `"CLS"` |
(No `OPG` on create — it is response-only / unsupported.)

### `Currency` (open enum) — wire string
| Variant | Wire |
|---|---|
| `Krw` | `"KRW"` |
| `Usd` | `"USD"` |

### `OrderStatus` (open enum, the per-order FSM) — EXACT wire strings
| Variant | Wire |
|---|---|
| `Pending` | `"PENDING"` |
| `PendingCancel` | `"PENDING_CANCEL"` |
| `PendingReplace` | `"PENDING_REPLACE"` |
| `PartialFilled` | `"PARTIAL_FILLED"` |
| `Filled` | `"FILLED"` |
| `Canceled` | `"CANCELED"` |
| `Rejected` | `"REJECTED"` |
| `CancelRejected` | `"CANCEL_REJECTED"` |
| `ReplaceRejected` | `"REPLACE_REJECTED"` |
| `Replaced` | `"REPLACED"` |
| (unknown) | preserved verbatim |

Classification helpers:
- OPEN group: `PENDING`, `PARTIAL_FILLED`, `PENDING_CANCEL`, `PENDING_REPLACE`.
- Terminal: `FILLED`, `CANCELED`, `REJECTED`, `REPLACED`, `CANCEL_REJECTED`,
  `REPLACE_REJECTED`.
- `LifecycleGroup` is derived (`Open` / `Closed`); unknown status → no group (`None`).
- Terminal statuses may still carry partial fills — always read
  `execution.filledQuantity`.

### `OrderListFilter` (query-param filter, `rename_all = "UPPERCASE"`) — wire string
| Variant | Wire (`as_wire()`) |
|---|---|
| `Open` | `"OPEN"` |
| `Closed` | `"CLOSED"` (currently returns 400 `closed-not-supported`) |

---

## Request types (Serialize → exact wire body)

### `OrderCreateRequest` — `#[serde(untagged)]` enum

CRITICAL: This enum is **UNTAGGED**. There is NO discriminator field and NO wrapper
object. The serialized body is exactly the inner variant object — i.e. the JSON body of a
create request is directly the `OrderCreateQuantityBased` object OR the
`OrderCreateAmountBased` object, flat at the top level. The variant is distinguished only
by which fields are present (`quantity` vs `orderAmount`).

#### Variant `QuantityBased` → `OrderCreateQuantityBased` (camelCase)
| Rust field | Rust type | Wire key | Nullable / omit rule |
|---|---|---|---|
| `client_order_id` | `Option<ClientOrderId>` (string) | `clientOrderId` | `skip_serializing_if = Option::is_none` — omitted when `None` |
| `symbol` | `Symbol` (string) | `symbol` | required |
| `side` | `Side` | `side` | required, `"BUY"`/`"SELL"` |
| `order_type` | `OrderType` | `orderType` | required, `"LIMIT"`/`"MARKET"` |
| `time_in_force` | `Option<CreateTimeInForce>` | `timeInForce` | `skip_serializing_if = Option::is_none` — omitted when `None` (⇒ server default `DAY`) |
| `quantity` | `IntQty` (decimal **string**) | `quantity` | required, integer string e.g. `"10"` |
| `price` | `Option<Dec>` (decimal **string**) | `price` | `skip_serializing_if = Option::is_none` — required for `LIMIT`, omit for `MARKET` |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if = is_false` — emitted only when `true` |

#### Variant `AmountBased` → `OrderCreateAmountBased` (camelCase) — US `MARKET` only
| Rust field | Rust type | Wire key | Nullable / omit rule |
|---|---|---|---|
| `client_order_id` | `Option<ClientOrderId>` (string) | `clientOrderId` | `skip_serializing_if = Option::is_none` |
| `symbol` | `Symbol` (string) | `symbol` | required |
| `side` | `Side` | `side` | required |
| `order_type` | `OrderType` | `orderType` | required — always `"MARKET"` |
| `order_amount` | `Dec` (decimal **string**) | `orderAmount` | required, USD amount e.g. `"100.00"` |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if = is_false` — emitted only when `true` |

Note: `AmountBased` has NO `quantity`, NO `price`, NO `timeInForce`. Presence of
`orderAmount` (and absence of `quantity`) is what makes it the amount-based body.

Example wire bodies:
```json
// QuantityBased LIMIT buy, 10 @ 70000, idempotent
{ "clientOrderId": "abc-123", "symbol": "005930", "side": "BUY",
  "orderType": "LIMIT", "quantity": "10", "price": "70000" }

// QuantityBased MARKET sell, no idempotency, no price
{ "symbol": "AAPL", "side": "SELL", "orderType": "MARKET", "quantity": "5" }

// AmountBased US MARKET buy of $100
{ "symbol": "AAPL", "side": "BUY", "orderType": "MARKET", "orderAmount": "100" }
```

### `OrderModifyRequest` (camelCase)
| Rust field | Rust type | Wire key | Nullable / omit rule |
|---|---|---|---|
| `order_type` | `OrderType` | `orderType` | required, `"LIMIT"`/`"MARKET"` |
| `quantity` | `Option<IntQty>` (decimal **string**) | `quantity` | `skip_serializing_if = Option::is_none` — KR: required; US: omit |
| `price` | `Option<Dec>` (decimal **string**) | `price` | `skip_serializing_if = Option::is_none` — for `LIMIT` |
| `confirm_high_value_order` | `bool` | `confirmHighValueOrder` | `skip_serializing_if = is_false` — emitted only when `true` |

Example wire bodies:
```json
// KR modify (quantity required)
{ "orderType": "LIMIT", "quantity": "20", "price": "71000" }
// US modify (price only)
{ "orderType": "LIMIT", "price": "182.50" }
```

---

## Response types (Deserialize)

### `OrderExecution` (camelCase) — nested inside `Order`
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `filled_quantity` | `Dec` (decimal string) | `filledQuantity` | always present, `"0"` if nothing filled |
| `average_filled_price` | `Option<Dec>` | `averageFilledPrice` | `None` (null/absent) if nothing filled |
| `filled_amount` | `Option<Dec>` | `filledAmount` | `None` if nothing filled |
| `commission` | `Option<Dec>` | `commission` | `None` if N/A |
| `tax` | `Option<Dec>` | `tax` | `None` if N/A |
| `filled_at` | `Option<KstDateTime>` | `filledAt` | RFC3339 +09:00; `None` if nothing filled |
| `settlement_date` | `Option<KstDate>` | `settlementDate` | `YYYY-MM-DD`; `None` if unsettled |

### `Order` (camelCase) — from `GET /orders` and `GET /orders/{id}`
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `order_id` | `OrderId` (string) | `orderId` | server id |
| `symbol` | `String` | `symbol` | (plain String here, not `Symbol` newtype) |
| `side` | `Side` | `side` | `"BUY"`/`"SELL"` |
| `order_type` | `OrderType` | `orderType` | `"LIMIT"`/`"MARKET"` |
| `time_in_force` | `TimeInForce` | `timeInForce` | response superset incl. `"OPG"` |
| `status` | `OrderStatus` | `status` | SCREAMING_SNAKE wire values (see table) |
| `price` | `Option<Dec>` | `price` | `#[serde(default)]` — `None` for `MARKET` |
| `quantity` | `Dec` (decimal string) | `quantity` | required |
| `order_amount` | `Option<Dec>` | `orderAmount` | `#[serde(default)]` — set only for amount-based US market buys |
| `currency` | `Currency` | `currency` | `"KRW"`/`"USD"` |
| `ordered_at` | `KstDateTime` | `orderedAt` | required |
| `canceled_at` | `Option<KstDateTime>` | `canceledAt` | `#[serde(default)]` — `None` if not canceled |
| `execution` | `OrderExecution` | `execution` | nested object, required |

`#[serde(default)]` fields on `Order`: `price`, `orderAmount`, `canceledAt` (tolerate
absent keys, default to `None`). The other fields are required to be present.

### `OrderResponse` (camelCase) — result of create_order
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `order_id` | `OrderId` (string) | `orderId` | server-generated id (use for modify/cancel) |
| `client_order_id` | `Option<ClientOrderId>` (string) | `clientOrderId` | `#[serde(default)]` — echoes request value; `None` if none provided |

### `OrderOperationResponse` (camelCase) — result of modify_order / cancel_order
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `order_id` | `OrderId` (string) | `orderId` | a NEW id, distinct from the original order's id |

### `PaginatedOrderResponse` (camelCase) — result of orders (list)
| Rust field | Rust type | Wire key | Notes |
|---|---|---|---|
| `orders` | `Vec<Order>` | `orders` | array of `Order` objects (required, may be empty) |
| `next_cursor` | `Option<Cursor>` (string) | `nextCursor` | `#[serde(default)]` — `None` if no next page |
| `has_next` | `bool` | `hasNext` | required |

Note: for `status=OPEN` the whole open set is returned in a single page
(`nextCursor` null, `hasNext` false).

---

## Endpoints (`AccountClient`, account-scoped)

All require headers: `Authorization: Bearer <token>` and
`X-Tossinvest-Account: <accountSeq>`. Response body is the `{ "result": ... }` envelope;
unwrap `result` to the type listed.

### `create_order(&OrderCreateRequest) -> OrderResponse`
- Method: **POST**
- Path: `/api/v1/orders`
- Query params: none
- Body: `application/json`; the body IS the untagged `OrderCreateRequest` inner object
  (`OrderCreateQuantityBased` or `OrderCreateAmountBased`) — flat, no wrapper, no tag.
- Returns: `OrderResponse` (inside `result`).
- Idempotency: request is marked retryable only when `clientOrderId` is present.

### `modify_order(&OrderId, &OrderModifyRequest) -> OrderOperationResponse`
- Method: **POST**
- Path: `/api/v1/orders/{id}/modify` where `{id}` = `order_id` string (URL path segment)
- Query params: none
- Body: `application/json`; the `OrderModifyRequest` object (see table).
- Returns: `OrderOperationResponse` (inside `result`) — note the returned `orderId` is a
  NEW id.

### `cancel_order(&OrderId) -> OrderOperationResponse`
- Method: **POST**
- Path: `/api/v1/orders/{id}/cancel` where `{id}` = `order_id` string
- Query params: none
- Body: NONE (no JSON body sent)
- Returns: `OrderOperationResponse` (inside `result`) — new `orderId`.

### `orders(OrderListFilter, symbol?, from?, to?) -> PaginatedOrderResponse`
- Method: **GET**
- Path: `/api/v1/orders`
- Query params (EXACT wire keys):
  | Wire key | Source | Required | Notes |
  |---|---|---|---|
  | `status` | `filter.as_wire()` | yes | `"OPEN"` or `"CLOSED"` (`CLOSED` → 400) |
  | `symbol` | `symbol: Option<&str>` | optional | omitted when `None` |
  | `from` | `from: Option<&str>` | optional | omitted when `None` |
  | `to` | `to: Option<&str>` | optional | omitted when `None` |
- Body: none
- Returns: `PaginatedOrderResponse` (inside `result`).

### `get_order(&OrderId) -> Order`
- Method: **GET**
- Path: `/api/v1/orders/{id}` where `{id}` = `order_id` string
- Query params: none
- Body: none
- Returns: `Order` (inside `result`) — works for an order in any state.
