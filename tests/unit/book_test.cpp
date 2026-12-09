#include "../fixtures/book_test_access.hpp"
#include "lobsim/book/book.hpp"

#include <catch2/catch_test_macros.hpp>
#include <limits>

namespace lobsim {

TEST_CASE("Empty book has no best prices and satisfies invariants") {
    Book book;

    REQUIRE_FALSE(book.best_bid().has_value());
    REQUIRE_FALSE(book.best_ask().has_value());
    REQUIRE_FALSE(book.spread_ticks().has_value());
    REQUIRE_FALSE(book.mid_x2().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Resting orders update best prices, spread, mid, and depth") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{101}, Qty{20}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{105}, Qty{15}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.best_bid() == Price{101});
    REQUIRE(book.best_ask() == Price{105});
    REQUIRE(book.spread_ticks() == 4);
    REQUIRE(book.mid_x2() == 206);
    REQUIRE(book.depth_at(Side::Buy, Price{101}) == Qty{20});
    REQUIRE(book.depth_at(Side::Buy, Price{100}) == Qty{10});
    REQUIRE(book.depth_at(Side::Sell, Price{105}) == Qty{15});
    REQUIRE(book.depth_at(Side::Sell, Price{110}) == Qty{0});
}

TEST_CASE("FIFO priority is strictly maintained within price levels") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{10}, Side::Buy, Price{5000}, Qty{100}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{20}, Side::Buy, Price{5000}, Qty{300}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{30}, Side::Buy, Price{5000}, Qty{50}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Check depth and level count
    REQUIRE(book.depth_at(Side::Buy, Price{5000}) == Qty{450});
    const auto top = book.top_levels(Side::Buy, 1);
    REQUIRE(top.size() == 1);
    REQUIRE(top[0].price == Price{5000});
    REQUIRE(top[0].total_qty == Qty{450});
    REQUIRE(top[0].order_count == 3);

    // Verify exact arrival order in queue
    const auto ids = BookTestAccess::order_ids_at(book, Side::Buy, Price{5000});
    REQUIRE(ids.size() == 3);
    REQUIRE(ids[0] == OrderId{10});
    REQUIRE(ids[1] == OrderId{20});
    REQUIRE(ids[2] == OrderId{30});

    // Verify engine-assigned sequence numbers are strictly monotonically increasing
    const auto seqs = BookTestAccess::order_seqs_at(book, Side::Buy, Price{5000});
    REQUIRE(seqs.size() == 3);
    REQUIRE(seqs[0] == 1);
    REQUIRE(seqs[1] == 2);
    REQUIRE(seqs[2] == 3);
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Rest admission preconditions reject invalid orders safely") {
    Book book;

    // Invalid Order ID
    const auto err_id = book.rest(Order{OrderId{0}, Side::Buy, Price{100}, Qty{10}, 0});
    REQUIRE(err_id.error == RestError::InvalidOrderId);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Zero or negative price
    const auto err_p0 = book.rest(Order{OrderId{1}, Side::Buy, Price{0}, Qty{10}, 0});
    REQUIRE(err_p0.error == RestError::InvalidPrice);
    const auto err_p_neg = book.rest(Order{OrderId{1}, Side::Buy, Price{-50}, Qty{10}, 0});
    REQUIRE(err_p_neg.error == RestError::InvalidPrice);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Zero or negative quantity
    const auto err_q0 = book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{0}, 0});
    REQUIRE(err_q0.error == RestError::InvalidQuantity);
    const auto err_q_neg = book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{-10}, 0});
    REQUIRE(err_q_neg.error == RestError::InvalidQuantity);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Invalid side enum cast
    const auto err_side =
        book.rest(Order{OrderId{1}, static_cast<Side>(99), Price{100}, Qty{10}, 0});
    REQUIRE(err_side.error == RestError::InvalidSide);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Valid order succeeds
    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Duplicate Order ID rejected without corrupting book
    const auto err_dup = book.rest(Order{OrderId{1}, Side::Sell, Price{105}, Qty{5}, 0});
    REQUIRE(err_dup.error == RestError::DuplicateOrderId);
    REQUIRE(book.depth_at(Side::Buy, Price{100}) == Qty{10});
    REQUIRE(book.depth_at(Side::Sell, Price{105}) == Qty{0});
    REQUIRE_FALSE(book.check_invariants().has_value());

    // Price level quantity overflow rejected
    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{100},
                            Qty{std::numeric_limits<std::int64_t>::max() - 20}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());
    const auto err_overflow = book.rest(Order{OrderId{3}, Side::Buy, Price{100}, Qty{50}, 0});
    REQUIRE(err_overflow.error == RestError::InvalidQuantity);
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("top_levels and snapshot query book structure correctly") {
    Book book;
    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{99}, Qty{25}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{105}, Qty{15}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    const auto bids = book.top_levels(Side::Buy, 2);
    REQUIRE(bids.size() == 2);
    REQUIRE(bids[0].price == Price{100});
    REQUIRE(bids[0].total_qty == Qty{10});
    REQUIRE(bids[0].order_count == 1);
    REQUIRE(bids[1].price == Price{99});
    REQUIRE(bids[1].total_qty == Qty{25});

    const auto snap = book.snapshot();
    REQUIRE(snap.find("ASKS (best to worst)") != std::string::npos);
    REQUIRE(snap.find("BIDS (best to worst)") != std::string::npos);
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Invariant 1: check_invariants detects crossed and locked books") {
    // Crossed book (bid > ask)
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{105}, Qty{5}, 0}));
        REQUIRE(book.check_invariants() == "Invariant: book is crossed or locked");
    }

    // Locked book (bid == ask)
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{100}, Qty{5}, 0}));
        REQUIRE(book.check_invariants() == "Invariant: book is crossed or locked");
    }
}

TEST_CASE("Invariant 2: check_invariants detects empty levels and non-positive resting quantity") {
    // Empty price level
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        BookTestAccess::insert_empty_level(book, Side::Buy, Price{99});
        REQUIRE(book.check_invariants() == "Invariant: empty price level exists");
    }

    // Non-positive resting quantity
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        BookTestAccess::set_order_qty(book, Side::Buy, Price{100}, 0, Qty{0});
        REQUIRE(book.check_invariants() == "Invariant: resting quantity is not positive");

        BookTestAccess::set_order_qty(book, Side::Buy, Price{100}, 0, Qty{-5});
        REQUIRE(book.check_invariants() == "Invariant: resting quantity is not positive");
    }
}

TEST_CASE("Invariant 3: check_invariants detects unique ID violations and index corruption") {
    // Non-positive price level
    {
        Book book;
        BookTestAccess::insert_corrupt_level(book, Side::Buy, Price{-10},
                                             Order{OrderId{1}, Side::Buy, Price{-10}, Qty{10}, 1});
        BookTestAccess::set_next_seq(book, 2);
        REQUIRE(book.check_invariants() == "Invariant: resting price is not positive");
    }

    // Zero order ID
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        BookTestAccess::set_order_id(book, Side::Buy, Price{100}, 0, OrderId{0});
        REQUIRE(book.check_invariants() == "Invariant: zero order ID");
    }

    // Order stored on wrong side
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        BookTestAccess::set_order_side(book, Side::Buy, Price{100}, 0, Side::Sell);
        REQUIRE(book.check_invariants() == "Invariant: order stored on wrong side");
    }

    // Order price differs from level price
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        BookTestAccess::set_order_price(book, Side::Buy, Price{100}, 0, Price{101});
        REQUIRE(book.check_invariants() == "Invariant: order price differs from its level");
    }

    // Duplicate order ID across levels
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{99}, Qty{10}, 0}));
        BookTestAccess::set_order_id(book, Side::Buy, Price{99}, 0, OrderId{1});
        REQUIRE(book.check_invariants() == "Invariant: duplicate resting order ID");
    }

    // Order missing from ID index
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{99}, Qty{10}, 0}));
        BookTestAccess::remove_from_index(book, OrderId{1});
        REQUIRE(book.check_invariants() == "Invariant: order missing from ID index");
    }

    // ID index location mismatch
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        BookTestAccess::set_index_location(book, OrderId{1}, Side::Sell, Price{100}, 1);
        REQUIRE(book.check_invariants() == "Invariant: ID index location mismatch");
    }

    // ID index size differs from resting order count (extra dangling index entry)
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        BookTestAccess::insert_index_extra(book, OrderId{999}, Side::Buy, Price{100}, 1);
        REQUIRE(book.check_invariants() ==
                "Invariant: ID index size differs from resting order count");
    }

    // Price level quantity overflow
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100},
                                Qty{std::numeric_limits<std::int64_t>::max() - 10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{100}, Qty{5}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        // Corrupt second order to exceed max
        BookTestAccess::set_order_qty(book, Side::Buy, Price{100}, 1, Qty{20});
        REQUIRE(book.check_invariants() == "Invariant: price-level quantity overflows int64_t");
    }
}

TEST_CASE("Invariant 4: check_invariants detects sequence number priority violations") {
    // Non-increasing sequence within level
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        // Invert sequence numbers: seq 2 before seq 1
        BookTestAccess::set_order_seq(book, Side::Buy, Price{100}, 0, 2);
        BookTestAccess::set_order_seq(book, Side::Buy, Price{100}, 1, 1);
        BookTestAccess::set_index_location(book, OrderId{1}, Side::Buy, Price{100}, 2);
        BookTestAccess::set_index_location(book, OrderId{2}, Side::Buy, Price{100}, 1);
        REQUIRE(book.check_invariants() ==
                "Invariant: sequence numbers are not strictly increasing within a level");
    }

    // Order sequence >= next_seq_
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        BookTestAccess::set_next_seq(book, 1); // order.seq is 1, so seq == next_seq_
        REQUIRE(book.check_invariants() == "Invariant: order sequence is not below next sequence");
    }

    // Duplicate sequence number across different levels
    {
        Book book;
        REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{100}, Qty{10}, 0}));
        REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{99}, Qty{10}, 0}));
        REQUIRE_FALSE(book.check_invariants().has_value());

        // Corrupt order 2 to have duplicate sequence 1
        BookTestAccess::set_order_seq(book, Side::Buy, Price{99}, 0, 1);
        BookTestAccess::set_index_location(book, OrderId{2}, Side::Buy, Price{99}, 1);
        REQUIRE(book.check_invariants() == "Invariant: duplicate sequence number");
    }
}

TEST_CASE("Cancel removes an existing order and updates level depth") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10004}, Qty{200}, 0}));
    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{10004}, Qty{300}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    const auto result = book.cancel(OrderId{2});

    REQUIRE(result.ok());
    REQUIRE(result.cancelled_qty == Qty{200});
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{400});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel removes an empty price level") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10005}, Qty{200}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    const auto result = book.cancel(OrderId{1});

    REQUIRE(result.ok());
    REQUIRE(result.cancelled_qty == Qty{100});
    REQUIRE(book.best_ask() == Price{10005});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel rejects an invalid zero order ID") {
    Book book;

    const auto result = book.cancel(OrderId{0});

    REQUIRE(result.error == CancelError::InvalidOrderId);
    REQUIRE(result.cancelled_qty == Qty{0});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel reports an order ID that was never inserted") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    const auto result = book.cancel(OrderId{999});

    REQUIRE(result.error == CancelError::OrderNotFound);
    REQUIRE(result.cancelled_qty == Qty{0});
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{100});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel rejects a second cancellation of the same order") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    const auto first = book.cancel(OrderId{1});
    REQUIRE(first.ok());
    REQUIRE(first.cancelled_qty == Qty{100});

    const auto second = book.cancel(OrderId{1});
    REQUIRE(second.error == CancelError::OrderNotFound);
    REQUIRE(second.cancelled_qty == Qty{0});
    REQUIRE_FALSE(book.best_ask().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel preserves FIFO order and original sequence numbers") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10004}, Qty{200}, 0}));
    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{10004}, Qty{300}, 0}));
    REQUIRE_FALSE(book.check_invariants().has_value());

    const auto original_seqs = BookTestAccess::order_seqs_at(book, Side::Sell, Price{10004});
    REQUIRE(original_seqs.size() == 3);

    const auto result = book.cancel(OrderId{2});

    REQUIRE(result.ok());

    const auto remaining_ids = BookTestAccess::order_ids_at(book, Side::Sell, Price{10004});
    REQUIRE(remaining_ids.size() == 2);
    REQUIRE(remaining_ids[0] == OrderId{1});
    REQUIRE(remaining_ids[1] == OrderId{3});

    const auto remaining_seqs = BookTestAccess::order_seqs_at(book, Side::Sell, Price{10004});
    REQUIRE(remaining_seqs.size() == 2);
    REQUIRE(remaining_seqs[0] == original_seqs[0]);
    REQUIRE(remaining_seqs[1] == original_seqs[2]);
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Cancel removes an order from the bid side") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{10003}, Qty{100}, 0}));

    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{10002}, Qty{200}, 0}));

    const auto result = book.cancel(OrderId{1});

    REQUIRE(result.ok());
    REQUIRE(result.cancelled_qty == Qty{100});
    REQUIRE(book.depth_at(Side::Buy, Price{10003}) == Qty{0});
    REQUIRE(book.best_bid() == Price{10002});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Matching fully fills one resting sell order") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    const auto result = book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{100}, 0});

    REQUIRE(result.ok());

    REQUIRE(result.trades.size() == 1);

    const auto &trade = result.trades.front();

    REQUIRE(trade.maker_id == OrderId{1});
    REQUIRE(trade.taker_id == OrderId{2});
    REQUIRE(trade.price == Price{10004});
    REQUIRE(trade.qty == Qty{100});
    REQUIRE(trade.seq == 1);

    REQUIRE(result.filled_qty == Qty{100});
    REQUIRE(result.resting_qty == Qty{0});

    REQUIRE_FALSE(book.best_ask().has_value());
    REQUIRE_FALSE(book.best_bid().has_value());

    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{0});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Matching partially fills a resting maker and preserves its priority") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{200}, 0}));

    const auto original_seqs = BookTestAccess::order_seqs_at(book, Side::Sell, Price{10004});

    REQUIRE(original_seqs.size() == 1);

    const auto result = book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{50}, 0});

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 1);

    REQUIRE(result.trades[0].maker_id == OrderId{1});
    REQUIRE(result.trades[0].taker_id == OrderId{2});
    REQUIRE(result.trades[0].price == Price{10004});
    REQUIRE(result.trades[0].qty == Qty{50});

    REQUIRE(result.filled_qty == Qty{50});
    REQUIRE(result.resting_qty == Qty{0});

    // The maker must remain in the book with 150 shares.
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{150});

    // Its original time priority must be preserved.
    const auto remaining_seqs = BookTestAccess::order_seqs_at(book, Side::Sell, Price{10004});

    REQUIRE(remaining_seqs.size() == 1);
    REQUIRE(remaining_seqs[0] == original_seqs[0]);

    REQUIRE_FALSE(book.check_invariants().has_value());

    // Verify the maker is still present in order_index_.
    const auto cancel_result = book.cancel(OrderId{1});

    REQUIRE(cancel_result.ok());
    REQUIRE(cancel_result.cancelled_qty == Qty{150});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Matching multiple makers at the same price respects FIFO priority") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10004}, Qty{200}, 0}));

    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{10004}, Qty{150}, 0}));

    REQUIRE_FALSE(book.check_invariants().has_value());

    const auto result = book.submit(Order{OrderId{50}, Side::Buy, Price{10004}, Qty{250}, 0});

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 2);

    // First maker must be completely filled.
    REQUIRE(result.trades[0].maker_id == OrderId{1});
    REQUIRE(result.trades[0].qty == Qty{100});
    REQUIRE(result.trades[0].seq == 1);

    // Second maker must be partially filled.
    REQUIRE(result.trades[1].maker_id == OrderId{2});
    REQUIRE(result.trades[1].qty == Qty{150});
    REQUIRE(result.trades[1].seq == 2);

    REQUIRE(result.filled_qty == Qty{250});
    REQUIRE(result.resting_qty == Qty{0});

    // A2 retains 50 shares; A3 remains untouched.
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{200});

    const auto remaining_ids = BookTestAccess::order_ids_at(book, Side::Sell, Price{10004});

    REQUIRE(remaining_ids.size() == 2);
    REQUIRE(remaining_ids[0] == OrderId{2});
    REQUIRE(remaining_ids[1] == OrderId{3});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Unfilled taker quantity rests on the book") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10005}, Qty{80}, 0}));

    const auto result = book.submit(Order{OrderId{50}, Side::Buy, Price{10004}, Qty{150}, 0});

    REQUIRE(result.ok());

    // The incoming order executed 100 units.
    REQUIRE(result.trades.size() == 1);
    REQUIRE(result.trades[0].maker_id == OrderId{1});
    REQUIRE(result.trades[0].taker_id == OrderId{50});
    REQUIRE(result.trades[0].qty == Qty{100});

    // Its remaining 50 units should rest on the bid side.
    REQUIRE(result.filled_qty == Qty{100});
    REQUIRE(result.resting_qty == Qty{50});

    // The maker at 10004 was completely consumed.
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{0});

    // The incoming remainder is now a resting bid.
    REQUIRE(book.depth_at(Side::Buy, Price{10004}) == Qty{50});

    // The higher-priced ask remains untouched.
    REQUIRE(book.depth_at(Side::Sell, Price{10005}) == Qty{80});

    REQUIRE(book.best_bid() == Price{10004});
    REQUIRE(book.best_ask() == Price{10005});
    REQUIRE(book.spread_ticks() == 1);

    REQUIRE_FALSE(book.check_invariants().has_value());

    // Verify that the incoming order was correctly inserted into the index.
    const auto cancel_result = book.cancel(OrderId{50});
    REQUIRE(cancel_result.ok());
    REQUIRE(cancel_result.cancelled_qty == Qty{50});

    REQUIRE(book.depth_at(Side::Buy, Price{10004}) == Qty{0});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Matching respects price priority across multiple price levels") {
    Book book;

    // Best ask: 10003
    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10003}, Qty{100}, 0}));

    // Second ask: 10004, with two FIFO-ordered makers.
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10004}, Qty{150}, 0}));

    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{10004}, Qty{250}, 0}));

    // Outside the incoming buy order's limit.
    REQUIRE(book.rest(Order{OrderId{4}, Side::Sell, Price{10005}, Qty{200}, 0}));

    REQUIRE_FALSE(book.check_invariants().has_value());

    // Incoming buy limit order.
    const auto result = book.submit(Order{OrderId{50}, Side::Buy, Price{10004}, Qty{350}, 0});

    REQUIRE(result.ok());

    // Three executions.
    REQUIRE(result.trades.size() == 3);

    // First: best-priced maker.
    REQUIRE(result.trades[0].maker_id == OrderId{1});
    REQUIRE(result.trades[0].price == Price{10003});
    REQUIRE(result.trades[0].qty == Qty{100});
    REQUIRE(result.trades[0].seq == 1);

    // Second: first maker at 10004.
    REQUIRE(result.trades[1].maker_id == OrderId{2});
    REQUIRE(result.trades[1].price == Price{10004});
    REQUIRE(result.trades[1].qty == Qty{150});
    REQUIRE(result.trades[1].seq == 2);

    // Third: second maker at 10004, partially filled.
    REQUIRE(result.trades[2].maker_id == OrderId{3});
    REQUIRE(result.trades[2].price == Price{10004});
    REQUIRE(result.trades[2].qty == Qty{100});
    REQUIRE(result.trades[2].seq == 3);

    REQUIRE(result.filled_qty == Qty{350});
    REQUIRE(result.resting_qty == Qty{0});

    // Verify the resulting book.
    REQUIRE(book.depth_at(Side::Sell, Price{10003}) == Qty{0});
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{150});
    REQUIRE(book.depth_at(Side::Sell, Price{10005}) == Qty{200});

    // Only maker 3 should remain at 10004.
    const auto remaining_ids = BookTestAccess::order_ids_at(book, Side::Sell, Price{10004});

    REQUIRE(remaining_ids.size() == 1);
    REQUIRE(remaining_ids[0] == OrderId{3});

    // The higher-priced level was untouched.
    const auto higher_level_ids = BookTestAccess::order_ids_at(book, Side::Sell, Price{10005});

    REQUIRE(higher_level_ids.size() == 1);
    REQUIRE(higher_level_ids[0] == OrderId{4});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Submit remains atomic when the resting sequence is exhausted") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    // Simulate exhaustion of the order sequence counter.
    BookTestAccess::set_next_seq(book, std::numeric_limits<std::uint64_t>::max());

    const auto result = book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{150}, 0});

    REQUIRE(result.error == MatchError::OrderSequenceExhausted);

    // The failed submission must not report committed trades.
    REQUIRE(result.trades.empty());
    REQUIRE(result.filled_qty == Qty{0});
    REQUIRE(result.resting_qty == Qty{0});

    // The original maker must remain completely untouched.
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{100});

    // No incoming order should have been inserted.
    REQUIRE(book.depth_at(Side::Buy, Price{10004}) == Qty{0});

    REQUIRE_FALSE(book.check_invariants().has_value());

    // The maker's index entry must still be valid.
    const auto cancel_result = book.cancel(OrderId{1});
    REQUIRE(cancel_result.ok());
    REQUIRE(cancel_result.cancelled_qty == Qty{100});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Sell taker sweeps bids best price first and FIFO within a level") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{10002}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{10002}, Qty{200}, 0}));
    REQUIRE(book.rest(Order{OrderId{3}, Side::Buy, Price{10001}, Qty{300}, 0}));
    REQUIRE(book.rest(Order{OrderId{4}, Side::Buy, Price{10000}, Qty{400}, 0}));

    // Limit 10001 crosses the 10002 and 10001 bid levels but not 10000.
    const auto result = book.submit(Order{OrderId{9}, Side::Sell, Price{10001}, Qty{450}, 0});

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 3);

    CHECK(result.trades[0].maker_id == OrderId{1});
    CHECK(result.trades[0].price == Price{10002});
    CHECK(result.trades[0].qty == Qty{100});

    CHECK(result.trades[1].maker_id == OrderId{2});
    CHECK(result.trades[1].price == Price{10002});
    CHECK(result.trades[1].qty == Qty{200});

    // Trades execute at the maker's price, not the taker's limit.
    CHECK(result.trades[2].maker_id == OrderId{3});
    CHECK(result.trades[2].price == Price{10001});
    CHECK(result.trades[2].qty == Qty{150});

    for (const auto &trade : result.trades) {
        CHECK(trade.taker_id == OrderId{9});
    }

    REQUIRE(result.filled_qty == Qty{450});
    REQUIRE(result.resting_qty == Qty{0});

    REQUIRE(book.best_bid() == Price{10001});
    REQUIRE(book.depth_at(Side::Buy, Price{10001}) == Qty{150});
    REQUIRE(book.depth_at(Side::Buy, Price{10000}) == Qty{400});
    REQUIRE_FALSE(book.best_ask().has_value());

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Sell taker remainder rests on the ask side after exhausting crossing bids") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{10002}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{10000}, Qty{100}, 0}));

    const auto result = book.submit(Order{OrderId{9}, Side::Sell, Price{10001}, Qty{250}, 0});

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 1);
    REQUIRE(result.filled_qty == Qty{100});
    REQUIRE(result.resting_qty == Qty{150});

    REQUIRE(book.best_ask() == Price{10001});
    REQUIRE(book.depth_at(Side::Sell, Price{10001}) == Qty{150});
    REQUIRE(book.best_bid() == Price{10000});

    // The rested remainder is cancellable under the taker's ID.
    const auto cancel_result = book.cancel(OrderId{9});
    REQUIRE(cancel_result.ok());
    REQUIRE(cancel_result.cancelled_qty == Qty{150});

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Non-crossing submit rests the whole order without trades") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));

    const auto result = book.submit(Order{OrderId{2}, Side::Buy, Price{10003}, Qty{100}, 0});

    REQUIRE(result.ok());
    REQUIRE(result.trades.empty());
    REQUIRE(result.filled_qty == Qty{0});
    REQUIRE(result.resting_qty == Qty{100});

    REQUIRE(book.best_bid() == Price{10003});
    REQUIRE(book.best_ask() == Price{10004});
    REQUIRE(book.spread_ticks() == 1);

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Submit rejects invalid orders without changing the book") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    const auto before = book.snapshot();

    CHECK(book.submit(Order{OrderId{0}, Side::Buy, Price{10004}, Qty{10}, 0}).error ==
          MatchError::InvalidOrderId);
    CHECK(book.submit(Order{OrderId{2}, Side::Buy, Price{0}, Qty{10}, 0}).error ==
          MatchError::InvalidPrice);
    CHECK(book.submit(Order{OrderId{2}, Side::Buy, Price{-1}, Qty{10}, 0}).error ==
          MatchError::InvalidPrice);
    CHECK(book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{0}, 0}).error ==
          MatchError::InvalidQuantity);
    CHECK(book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{-5}, 0}).error ==
          MatchError::InvalidQuantity);
    CHECK(book.submit(Order{OrderId{2}, static_cast<Side>(7), Price{10004}, Qty{10}, 0}).error ==
          MatchError::InvalidSide);

    // An ID that is already resting cannot be reused by a taker.
    const auto duplicate = book.submit(Order{OrderId{1}, Side::Buy, Price{10004}, Qty{10}, 0});
    CHECK(duplicate.error == MatchError::DuplicateOrderId);
    CHECK(duplicate.trades.empty());
    CHECK(duplicate.filled_qty == Qty{0});

    REQUIRE(book.snapshot() == before);
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{100});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Trade sequence numbers increase across submissions") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{3}, Side::Sell, Price{10005}, Qty{100}, 0}));

    const auto first = book.submit(Order{OrderId{10}, Side::Buy, Price{10004}, Qty{150}, 0});
    REQUIRE(first.trades.size() == 2);
    CHECK(first.trades[0].seq == 1);
    CHECK(first.trades[1].seq == 2);

    const auto second = book.submit(Order{OrderId{11}, Side::Buy, Price{10005}, Qty{150}, 0});
    REQUIRE(second.trades.size() == 2);
    CHECK(second.trades[0].seq == 3);
    CHECK(second.trades[1].seq == 4);

    // A submission with no trades consumes no trade sequence numbers.
    const auto passive = book.submit(Order{OrderId{12}, Side::Buy, Price{10000}, Qty{10}, 0});
    REQUIRE(passive.trades.empty());

    REQUIRE(book.rest(Order{OrderId{4}, Side::Sell, Price{10006}, Qty{10}, 0}));
    const auto third = book.submit(Order{OrderId{13}, Side::Buy, Price{10006}, Qty{10}, 0});
    REQUIRE(third.trades.size() == 1);
    CHECK(third.trades[0].seq == 5);

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Submit remains atomic when the trade sequence is exhausted mid-sweep") {
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.rest(Order{OrderId{2}, Side::Sell, Price{10005}, Qty{100}, 0}));

    // Exactly one trade sequence number remains, but the taker needs two fills.
    BookTestAccess::set_next_trade_seq(book, std::numeric_limits<std::uint64_t>::max() - 1);

    const auto before = book.snapshot();
    const auto result = book.submit(Order{OrderId{3}, Side::Buy, Price{10005}, Qty{200}, 0});

    REQUIRE(result.error == MatchError::TradeSequenceExhausted);
    REQUIRE(result.trades.empty());
    REQUIRE(result.filled_qty == Qty{0});
    REQUIRE(result.resting_qty == Qty{0});

    // The first planned fill must not have been applied.
    REQUIRE(book.snapshot() == before);
    REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{100});
    REQUIRE_FALSE(book.best_bid().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());

    // A single fill still fits in the remaining sequence space.
    const auto single = book.submit(Order{OrderId{4}, Side::Buy, Price{10004}, Qty{100}, 0});
    REQUIRE(single.ok());
    REQUIRE(single.trades.size() == 1);
    CHECK(single.trades[0].seq == std::numeric_limits<std::uint64_t>::max() - 1);
}

TEST_CASE("A fully filled taker ID is not retained and may be reused") {
    // Documents the current policy: only resting orders occupy the ID index.
    // Revisit when the engine tracks order lifecycles (see ADR 0003).
    Book book;

    REQUIRE(book.rest(Order{OrderId{1}, Side::Sell, Price{10004}, Qty{100}, 0}));
    REQUIRE(book.submit(Order{OrderId{2}, Side::Buy, Price{10004}, Qty{100}, 0}).ok());

    const auto reuse = book.submit(Order{OrderId{2}, Side::Buy, Price{10000}, Qty{10}, 0});
    REQUIRE(reuse.ok());
    REQUIRE(reuse.resting_qty == Qty{10});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

} // namespace lobsim
