# lobsim

A deterministic limit order book simulator, built in phases as a learning
project. The current phase implements a single-instrument book with resting,
cancellation, and price-time priority matching for limit and market orders
with GTC, IOC, and FOK time in force.

## Current scope

| Capability | Status |
|---|---|
| Rest orders without matching (`rest`) | Done |
| Book queries: best bid/ask, spread, doubled midpoint, depth, top levels, snapshot | Done |
| Invariant checker (`check_invariants`) | Done |
| Cancel by order ID (`cancel`) | Done |
| Limit-order matching with price-time priority (`submit`) | Done |
| Market orders and IOC/FOK time in force | Done |
| Event log and deterministic replay | Not yet |
| ITCH feed parsing, simulation, Python bindings | Not yet (scaffold folders only) |

## Design choices

- **Price:** signed 64-bit integer ticks. Prices are never floating point; only positive prices are accepted.
- **Qty:** signed 64-bit integer units, so negative input can be represented and rejected explicitly. Resting quantities must be positive.
- **OrderId:** unsigned 64-bit identifier; zero is reserved as invalid.
- **Side:** `enum class` with an 8-bit underlying type.
- **OrderType:** `Limit` (default) or `Market`. Market orders carry price `0`.
- **TimeInForce:** `GTC` (default), `IOC`, or `FOK`. Only GTC limit orders rest. See [ADR 0004](docs/adr/0004-order-types-and-time-in-force.md).
- **Order sequence:** unsigned 64-bit arrival sequence assigned by the book, starting at 1. It sets time priority. Caller-provided `Order::seq` values are ignored.
- **Trade sequence:** a separate counter that numbers executions, starting at 1.
- **Price levels:** bids sorted best (highest) first, asks best (lowest) first; orders at each level are held in FIFO order.
- **Order index:** maps each resting order ID to its side, price, and sequence. Used for duplicate detection and cancellation.
- **Matching:** `submit()` validates, plans every fill without touching the book, then commits. A failed submission leaves the book unchanged. See [ADR 0003](docs/adr/0003-matching-plan-then-apply.md).
- **Trade price:** trades execute at the resting (maker) order's price.
- **Quantity accounting:** every successful `submit()` reports `filled_qty + resting_qty + cancelled_qty` equal to the submitted quantity.

## API overview

```cpp
Book book;
book.rest(order);        // RestResult   — insert without matching
book.submit(order);      // MatchResult  — match, then rest or cancel any remainder
book.cancel(order_id);   // CancelResult — remove a resting order
book.check_invariants(); // nullopt if the book is consistent
```

Every mutating call returns a result object with an error enum and `ok()`,
instead of throwing on invalid input.

## Edge-case policy

- Order ID zero, non-positive limit prices, and non-positive quantities are rejected.
- Market orders must have price `0`, and cannot be GTC (rejected, not converted to IOC).
- `rest()` accepts only GTC limit orders.
- An IOC or market remainder is cancelled. An FOK order that cannot fill completely is cancelled whole, with no trades and no change to the book.
- A market order against an empty side is not an error; its whole quantity is reported as cancelled.
- Duplicate IDs are rejected while the original order is resting. A fully filled or cancelled ID is forgotten and may be reused (see ADR 0003, open questions).
- An empty side has no best price. Spread and doubled midpoint need both sides.
- `rest()` deliberately does **not** match and does **not** reject crossing orders, so invalid states can be built for testing; `check_invariants()` reports a crossed or locked book. Use `submit()` for normal order entry.
- `mid_x2()` returns `nullopt` if the exact sum cannot fit in `int64_t`.
- Sequence exhaustion (order or trade) is reported as an error instead of wrapping.
- Allocation failures propagate as exceptions; `rest()` and `submit()` roll back so the book is unchanged.
- There is no self-trade prevention yet.

## Requirements

- CMake 3.25+
- Ninja
- A C++20 compiler (Apple Clang, Clang, or GCC)
- Internet access on the first configure to fetch Catch2 v3.8.1

On macOS with Homebrew: `brew install cmake ninja`.

The presets use the default compiler. To use a specific one (for example
Homebrew LLVM), set `CXX` before the first configure:

```bash
CXX=/opt/homebrew/opt/llvm/bin/clang++ cmake --preset debug
```

## Build and test

| Preset | Purpose |
|---|---|
| `debug` | Day-to-day development |
| `asan-ubsan` | Debug + AddressSanitizer and UndefinedBehaviorSanitizer |
| `ci` | `asan-ubsan` with warnings treated as errors (what CI runs) |
| `release` | Optimised build |

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

Swap `debug` for any preset above. Pass `-DLOBSIM_WARNINGS_AS_ERRORS=ON` to any
configure to make warnings fatal.

## Formatting and linting

Formatting is pinned to clang-format 18.1.8 so local runs match CI:

```bash
pip install clang-format==18.1.8
git ls-files '*.hpp' '*.cpp' | xargs clang-format --dry-run --Werror   # check
git ls-files '*.hpp' '*.cpp' | xargs clang-format -i                   # fix
```

`clang-tidy` is configured in `.clang-tidy`. Every configure writes
`compile_commands.json` into the build folder:

```bash
clang-tidy -p build/debug src/book/book.cpp
```

## Continuous integration

`.github/workflows/ci.yml` builds and tests with GCC and Clang (`ci` and
`release` presets, warnings as errors) and checks formatting on every push and
pull request.

## Project layout

```
include/lobsim/   public headers (core types, book, result types)
src/              implementation
tests/unit/       Catch2 unit tests
tests/fixtures/   test helpers, including the BookTestAccess friend (ADR 0002)
tests/golden/     hand-computed reference scenarios from the lessons
docs/adr/         architecture decision records
```

## Decision records

- [ADR 0001](docs/adr/0001-test-framework.md): Catch2 as the test framework
- [ADR 0002](docs/adr/0002-testing-corrupted-invariants.md): testing the invariant checker through a friend accessor
- [ADR 0003](docs/adr/0003-matching-plan-then-apply.md): plan-then-apply matching for atomic submissions
- [ADR 0004](docs/adr/0004-order-types-and-time-in-force.md): market orders and IOC/FOK time in force
