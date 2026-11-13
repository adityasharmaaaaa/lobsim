# ADR 0003: Matching Uses Plan-Then-Apply for Atomic Submissions

## Status
Accepted

## Context
`Book::submit()` must match an incoming order against the opposite side using
price-time priority, rest any unfilled remainder, and report the trades. A
submission can fail part-way: the trade sequence can be exhausted after some
fills, the order sequence can be exhausted when the remainder needs to rest, a
corrupted maker can be found mid-sweep, or an allocation can throw.

If fills were applied while walking the book, any of these failures would leave
a half-executed order: makers reduced or removed, but no trades reported to the
caller. That breaks quantity conservation and makes replay non-deterministic.

## Decision
`submit()` runs in three steps:

1. **Validate** the incoming order with the same checks as `rest()`
   (ID, price, quantity, side, duplicate ID). The sequence-exhaustion check is
   deferred, because a fully filled taker never consumes an order sequence.
2. **Plan** every fill by reading the book only. Each planned trade is checked
   against the ID index, and trade sequence numbers are reserved from a local
   copy of the counter. Any failure returns an error with the book untouched.
3. **Commit**: rest the remainder first via `rest()` (the only step that can
   still fail or throw), then apply the planned trades and publish the new
   trade sequence. Applying trades only pops, decrements, and erases, which do
   not throw, so once the remainder is rested the submission cannot fail.

Order sequence numbers (`next_seq_`, time priority for resting orders) and
trade sequence numbers (`next_trade_seq_`, numbering executions) are separate
counters. Trades execute at the maker's price.

## Consequences
- A failed `submit()` leaves the book, both counters, and the ID index exactly
  as they were. Tests cover order-sequence and trade-sequence exhaustion.
- The book is briefly crossed between resting the remainder and applying the
  trades. This is invisible to callers because it happens inside one call.
- The plan allocates a `std::vector<Trade>` per submission. Acceptable for now;
  revisit when benchmarking.

## Open Questions (deliberately deferred)
- **ID reuse:** only resting orders occupy the ID index, so a fully filled or
  cancelled order's ID can be reused. A test documents this. A real exchange
  rejects reuse; this needs an order-lifecycle record.
- **Self-trade prevention:** an order can match a resting order from the same
  participant. There is no participant/owner field yet.
- **Global event sequence:** orders and trades are numbered independently.
  Deterministic replay will need one sequence across all events.
- **Order types:** only limit orders exist. Market, IOC, and FOK orders are
  required by the Lesson 1 hand simulation (E5).
