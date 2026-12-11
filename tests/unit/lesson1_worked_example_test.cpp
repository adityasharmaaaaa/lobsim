#include "../fixtures/lesson1_worked_example.hpp"
#include "lobsim/book/book.hpp"

#include <catch2/catch_test_macros.hpp>

namespace lobsim {

TEST_CASE("Lesson 1 Section E fixture preserves initial book state and FIFO") {
    const Book book = test_fixtures::make_lesson1_worked_example_book();

    // Dollar prices in the hand example are stored as integer cents/ticks.
    REQUIRE(book.best_bid() == Price{10002});
    REQUIRE(book.best_ask() == Price{10004});
    REQUIRE(book.spread_ticks() == 2);
    REQUIRE(book.mid_x2() == 20006); // 10002 + 10004; midpoint is 10003 ticks = $100.03.

    CHECK(book.depth_at(Side::Sell, Price{10004}) == Qty{400});
    CHECK(book.depth_at(Side::Sell, Price{10005}) == Qty{400});
    CHECK(book.depth_at(Side::Sell, Price{10007}) == Qty{600});
    CHECK(book.depth_at(Side::Buy, Price{10002}) == Qty{300});
    CHECK(book.depth_at(Side::Buy, Price{10001}) == Qty{500});
    CHECK(book.depth_at(Side::Buy, Price{10000}) == Qty{300});

    const auto asks = book.top_levels(Side::Sell, 3);
    REQUIRE(asks.size() == 3);
    CHECK(asks[0].price == Price{10004});
    CHECK(asks[0].total_qty == Qty{400});
    CHECK(asks[0].order_count == 2);
    CHECK(asks[1].price == Price{10005});
    CHECK(asks[2].price == Price{10007});

    const auto bids = book.top_levels(Side::Buy, 3);
    REQUIRE(bids.size() == 3);
    CHECK(bids[0].price == Price{10002});
    CHECK(bids[0].total_qty == Qty{300});
    CHECK(bids[0].order_count == 2);
    CHECK(bids[1].price == Price{10001});
    CHECK(bids[2].price == Price{10000});

    // Aggregate depth alone cannot prove FIFO; inspect the queue IDs directly
    // through the test-only friend accessor.
    const auto ask_queue = BookTestAccess::order_ids_at(book, Side::Sell, Price{10004});
    REQUIRE(ask_queue.size() == 2);
    CHECK(ask_queue[0] == OrderId{1}); // A1 arrived before A2.
    CHECK(ask_queue[1] == OrderId{2});

    const auto bid_queue = BookTestAccess::order_ids_at(book, Side::Buy, Price{10002});
    REQUIRE(bid_queue.size() == 2);
    CHECK(bid_queue[0] == OrderId{11}); // B1 arrived before B2.
    CHECK(bid_queue[1] == OrderId{12});

    CHECK_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Lesson 1 Section E events replay against the golden scenario") {
    // Mirrors tests/golden/lesson1_worked_example.json.
    Book book = test_fixtures::make_lesson1_worked_example_book();

    SECTION("E1-E4 produce the expected trades and book") {
        // E1: S5 sells 100 @ 100.03. Improves the ask, no trade.
        const auto e1 = book.submit(Order{OrderId{5}, Side::Sell, Price{10003}, Qty{100}, 0});
        REQUIRE(e1.ok());
        REQUIRE(e1.trades.empty());
        REQUIRE(book.best_bid() == Price{10002});
        REQUIRE(book.best_ask() == Price{10003});
        REQUIRE(book.spread_ticks() == 1);

        // E2: market buy 350, sweeping S5 then A1 and part of A2 in FIFO order.
        const auto e2 = book.submit(Order{.id = OrderId{6},
                                          .side = Side::Buy,
                                          .price = Price{0},
                                          .qty = Qty{350},
                                          .type = OrderType::Market,
                                          .tif = TimeInForce::IOC});
        REQUIRE(e2.ok());
        REQUIRE(e2.trades.size() == 3);
        CHECK(e2.trades[0].maker_id == OrderId{5});
        CHECK(e2.trades[0].price == Price{10003});
        CHECK(e2.trades[0].qty == Qty{100});
        CHECK(e2.trades[1].maker_id == OrderId{1});
        CHECK(e2.trades[1].price == Price{10004});
        CHECK(e2.trades[1].qty == Qty{150});
        CHECK(e2.trades[2].maker_id == OrderId{2});
        CHECK(e2.trades[2].price == Price{10004});
        CHECK(e2.trades[2].qty == Qty{100});
        REQUIRE(e2.filled_qty == Qty{350});
        REQUIRE(e2.resting_qty == Qty{0});
        REQUIRE(e2.cancelled_qty == Qty{0});
        REQUIRE(book.best_ask() == Price{10004});
        REQUIRE(book.depth_at(Side::Sell, Price{10004}) == Qty{150});

        // E3: cancel B1.
        const auto e3 = book.cancel(OrderId{11});
        REQUIRE(e3.ok());
        REQUIRE(e3.cancelled_qty == Qty{200});
        REQUIRE(book.best_bid() == Price{10002});
        REQUIRE(book.depth_at(Side::Buy, Price{10002}) == Qty{100});

        // E4: sell 500 @ 100.01 takes B2 then 400 of B3.
        const auto e4 = book.submit(Order{OrderId{7}, Side::Sell, Price{10001}, Qty{500}, 0});
        REQUIRE(e4.ok());
        REQUIRE(e4.trades.size() == 2);
        CHECK(e4.trades[0].maker_id == OrderId{12});
        CHECK(e4.trades[0].price == Price{10002});
        CHECK(e4.trades[0].qty == Qty{100});
        CHECK(e4.trades[1].maker_id == OrderId{13});
        CHECK(e4.trades[1].price == Price{10001});
        CHECK(e4.trades[1].qty == Qty{400});
        REQUIRE(e4.resting_qty == Qty{0});

        REQUIRE(book.best_bid() == Price{10001});
        REQUIRE(book.best_ask() == Price{10004});
        REQUIRE(book.depth_at(Side::Buy, Price{10001}) == Qty{100});
        REQUIRE_FALSE(book.check_invariants().has_value());
    }
}

} // namespace lobsim
