# Changelog

All notable changes to this project are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project adheres to
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). While on `0.x`, minor
versions may contain breaking changes.

## [0.1.0] - 2026-06-17

Initial alpha release of the `tossinvest` package — a C++ port of `tossinvest-rust`.
Targets C++23 (CMake >= 3.21), with dependencies resolved via vcpkg.

### Added

- **Model (L0)** — pure, runtime-free data types for the full schema surface: exact
  `Decimal` (string on the wire, never `float`), unknown-tolerant open enums, the
  status-split `{result}` / `{error}` response envelope, typed `Error` / `Result<T>`
  (`std::expected`), and the order finite-state-machine types. Exported as
  `toss::model`.
- **Client (L1–L3)** — synchronous REST client (`TossClient`): OAuth2
  `client_credentials` auth with single-flight proactive refresh and a token-skew
  margin, client-side rate limiting, and the full typed endpoint surface (market data,
  reference/stock info, market calendars, accounts, holdings, orders). Account-scoped
  `AccountClient` handle makes the `X-Tossinvest-Account` header unforgettable. No
  exceptions cross the API boundary. Exported as `toss::client`.
- **State (L4)** — stateful, observable layer (`StateHandle`): a single-writer
  reconciler thread that centralizes polling, a wait-free immutable `Snapshot` plus a
  drainable `Delta` stream, optimistic order submit/cancel, adaptive scheduler cadence,
  and post-mutation auto-kick. Exported as `toss::state`.
- CMake config-mode packaging: `find_package(tossinvest CONFIG REQUIRED)` exporting
  `toss::model`, `toss::client`, `toss::state`, consumable via an installed prefix,
  vcpkg (overlay port / registry), or CPM.cmake.

[0.1.0]: https://github.com/SuhJae/tossinvest-cpp/releases/tag/v0.1.0
