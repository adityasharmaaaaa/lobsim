# ADR 0004: Market Orders and IOC/FOK Time in Force

## Status
Accepted

## Context
Until now `submit()` handled only limit orders, and any unfilled quantity
always rested on the book. The Lesson 1 hand simulation (E5) needs a market
order whose unfilled remainder expires rather than rests, and real venues offer
immediate-or-cancel (IOC) and fill-or-kill (FOK) instructions. Each submission
must still account for its full quantity, and a submission that does nothing
must leave no trace.

## Decision
`Order` gains two fields:

- `OrderType type` — `Limit` or `Market`, defaulting to `Limit`.
- `TimeInForce tif` — `GTC`, `IOC`, or `FOK`, defaulting to `GTC`.

The new fields are declared after `seq`. This keeps existing positional
initializers such as `Order{id, side, price, qty, 0}` valid, and the defaults
keep their behaviour unchanged. New code should use designated initializers.

**Validation** (`validate_order`, shared by `rest()` and `submit()`):

- Out-of-range `type` or `tif` values are rejected (`InvalidOrderType`,
  `InvalidTimeInForce`).
- Limit orders need a positive price. Market orders must have price `0`; any
  other price is rejected as `InvalidPrice`.
- **Market + GTC is rejected** (`InvalidTimeInForce`) rather than silently
  converted to IOC. A market order has no price to rest at, and rejecting the
  combination keeps the caller's intent explicit and easy to test.

**Matching** (`submit()`):

- A market order crosses every opposite level, walking the book in
  price-time priority until it is filled or the side is empty.
- Only GTC limit orders rest their remainder. For IOC and market orders the
  remainder is cancelled.
- FOK is checked after planning and before committing. If the plan leaves any
  quantity unfilled, `submit()` returns with no trades and the whole order
  cancelled. Because planning never changes the book (ADR 0003), discarding
  the plan leaves the book, the trade sequence, and the order sequence exactly
  as they were.

**Reporting:** `MatchResult` gains `cancelled_qty`. For every successful
submission, `filled_qty + resting_qty + cancelled_qty` equals the submitted
quantity. A killed FOK or an unfilled market order is a successful submission
(`ok()` is true) with quantity in `cancelled_qty`, not an error.

**`rest()`** accepts only GTC limit orders. It inserts without matching, so a
market, IOC, or FOK order passed to it would rest even though it never should.

## Consequences
- Existing callers and tests compile and behave as before.
- IOC, market, and killed FOK orders never enter the order index, so their IDs
  are not remembered after the call. This widens the ID-reuse gap noted in
  ADR 0003.
- A market order on an empty book is not an error; it reports its whole
  quantity as cancelled.
- Tests in `tests/unit/order_types_test.cpp` cover each path, including every
  row of the Phase 1 guide's worked example and a killed FOK leaving the book,
  both sequence counters, and the ID index untouched. Every successful submit
  is checked against the conservation rule.
- The Lesson 1 hand simulation, including E5 (a market IOC order whose 600
  unfilled shares are cancelled), is replayed in
  `tests/unit/lesson1_hand_simulation_test.cpp`.

## Open Questions (deliberately deferred)
- **Price protection:** market orders sweep without a limit. Real venues apply
  collars or protection bands to stop runaway fills.
- **Other instructions:** stop orders, post-only, minimum quantity, and
  good-till-date are not supported.
