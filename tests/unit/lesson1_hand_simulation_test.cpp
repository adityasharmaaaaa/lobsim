#include "../fixtures/book_test_access.hpp"
#include "lobsim/book/book.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

namespace lobsim {

namespace {

// Mirrors tests/golden/lesson1_hand_simulation.json. Prices are integer ticks
// with a $0.01 tick, so $50.02 is Price{5002}.
Book make_hand_simulation_book() {
    Book book;

    // Bids, high to low; FIFO within each level.
    REQUIRE(book.rest(Order{OrderId{1}, Side::Buy, Price{5000}, Qty{100}, 0})); // X1
    REQUIRE(book.rest(Order{OrderId{2}, Side::Buy, Price{5000}, Qty{300}, 0})); // X2
    REQUIRE(book.rest(Order{OrderId{3}, Side::Buy, Price{4999}, Qty{200}, 0})); // X3

    // Asks, low to high; FIFO within each level.
    REQUIRE(book.rest(Order{OrderId{11}, Side::Sell, Price{5002}, Qty{150}, 0})); // Y1
    REQUIRE(book.rest(Order{OrderId{12}, Side::Sell, Price{5003}, Qty{400}, 0})); // Y2
    REQUIRE(book.rest(Order{OrderId{13}, Side::Sell, Price{5003}, Qty{100}, 0})); // Y3

    REQUIRE_FALSE(book.check_invariants().has_value());
    return book;
}

void check_trade(const Trade &trade, std::uint64_t maker, std::uint64_t taker, std::int64_t price,
                 std::int64_t qty) {
    CHECK(trade.maker_id == OrderId{maker});
    CHECK(trade.taker_id == OrderId{taker});
    CHECK(trade.price == Price{price});
    CHECK(trade.qty == Qty{qty});
}

void check_conserved(const MatchResult &result, std::int64_t submitted) {
    REQUIRE(result.ok());
    CHECK(result.filled_qty.value + result.resting_qty.value + result.cancelled_qty.value ==
          submitted);
}

} // namespace

TEST_CASE("Lesson 1 Section H hand simulation initial book matches the golden file") {
    const Book book = make_hand_simulation_book();

    CHECK(book.best_bid() == Price{5000});
    CHECK(book.best_ask() == Price{5002});
    CHECK(book.spread_ticks() == 2);
    CHECK(book.mid_x2() == 10002);

    CHECK(BookTestAccess::order_ids_at(book, Side::Buy, Price{5000}) ==
          std::vector<OrderId>{OrderId{1}, OrderId{2}});
    CHECK(BookTestAccess::order_ids_at(book, Side::Sell, Price{5003}) ==
          std::vector<OrderId>{OrderId{12}, OrderId{13}});
}

TEST_CASE("Lesson 1 Section H hand simulation replays E1-E5 against the golden file") {
    Book book = make_hand_simulation_book();
    std::int64_t total_traded = 0;
    std::size_t trade_count = 0;

    // E1: buy limit 250 @ 5002 takes Y1 (150) and rests 100.
    const auto e1 = book.submit(Order{OrderId{21}, Side::Buy, Price{5002}, Qty{250}, 0});
    check_conserved(e1, 250);
    REQUIRE(e1.trades.size() == 1);
    check_trade(e1.trades[0], 11, 21, 5002, 150);
    CHECK(e1.filled_qty == Qty{150});
    CHECK(e1.resting_qty == Qty{100});
    CHECK(e1.cancelled_qty == Qty{0});
    CHECK(book.best_bid() == Price{5002});
    CHECK(book.best_ask() == Price{5003});
    CHECK(book.spread_ticks() == 1);
    CHECK(book.mid_x2() == 10005);
    CHECK(book.depth_at(Side::Buy, Price{5002}) == Qty{100});
    REQUIRE_FALSE(book.check_invariants().has_value());
    total_traded += e1.filled_qty.value;
    trade_count += e1.trades.size();

    // E2: sell limit 600 @ 4999 sweeps the E1 remainder, X1, X2 and part of X3.
    const auto e2 = book.submit(Order{OrderId{22}, Side::Sell, Price{4999}, Qty{600}, 0});
    check_conserved(e2, 600);
    REQUIRE(e2.trades.size() == 4);
    check_trade(e2.trades[0], 21, 22, 5002, 100);
    check_trade(e2.trades[1], 1, 22, 5000, 100);
    check_trade(e2.trades[2], 2, 22, 5000, 300);
    check_trade(e2.trades[3], 3, 22, 4999, 100);
    CHECK(e2.filled_qty == Qty{600});
    CHECK(e2.resting_qty == Qty{0});
    CHECK(book.best_bid() == Price{4999});
    CHECK(book.best_ask() == Price{5003});
    CHECK(book.spread_ticks() == 4);
    CHECK(book.mid_x2() == 10002);
    CHECK(book.depth_at(Side::Buy, Price{4999}) == Qty{100});
    REQUIRE_FALSE(book.check_invariants().has_value());
    total_traded += e2.filled_qty.value;
    trade_count += e2.trades.size();

    // E3: cancel Y2.
    const auto e3 = book.cancel(OrderId{12});
    REQUIRE(e3.ok());
    CHECK(e3.cancelled_qty == Qty{400});
    CHECK(BookTestAccess::order_ids_at(book, Side::Sell, Price{5003}) ==
          std::vector<OrderId>{OrderId{13}});
    CHECK(book.spread_ticks() == 4);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // E4: cancel Z9, which never existed.
    const auto snapshot_before_e4 = book.snapshot();
    const auto e4 = book.cancel(OrderId{999});
    CHECK(e4.error == CancelError::OrderNotFound);
    CHECK(book.snapshot() == snapshot_before_e4);

    // E5: market buy 700, IOC. Takes Y3 (100); the other 600 expire.
    const auto e5 = book.submit(Order{.id = OrderId{23},
                                      .side = Side::Buy,
                                      .price = Price{0},
                                      .qty = Qty{700},
                                      .type = OrderType::Market,
                                      .tif = TimeInForce::IOC});
    check_conserved(e5, 700);
    REQUIRE(e5.trades.size() == 1);
    check_trade(e5.trades[0], 13, 23, 5003, 100);
    CHECK(e5.filled_qty == Qty{100});
    CHECK(e5.resting_qty == Qty{0});
    CHECK(e5.cancelled_qty == Qty{600});
    total_traded += e5.filled_qty.value;
    trade_count += e5.trades.size();

    // Book after E5: only X3 (100 @ 4999) remains; the ask side is empty.
    CHECK(book.best_bid() == Price{4999});
    CHECK_FALSE(book.best_ask().has_value());
    CHECK_FALSE(book.spread_ticks().has_value());
    CHECK_FALSE(book.mid_x2().has_value());
    CHECK(BookTestAccess::order_ids_at(book, Side::Buy, Price{4999}) ==
          std::vector<OrderId>{OrderId{3}});
    CHECK(book.depth_at(Side::Buy, Price{4999}) == Qty{100});
    CHECK(book.cancel(OrderId{23}).error == CancelError::OrderNotFound);
    REQUIRE_FALSE(book.check_invariants().has_value());

    // summary_after_e5. The golden file's total_traded_qty says 950, but its own
    // expected trades (150 + 600 + 100) and its order accounting (filled sums to
    // 1700 = 2 x 850) both give 850, so the summary figure is a typo.
    CHECK(trade_count == 6);
    CHECK(total_traded == 850);
    CHECK(e5.trades[0].seq == 6);
}

} // namespace lobsim
