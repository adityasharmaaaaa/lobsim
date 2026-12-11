#include "../fixtures/book_test_access.hpp"
#include "lobsim/book/book.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace lobsim {

namespace {

Order limit(std::uint64_t id, Side side, std::int64_t price, std::int64_t qty,
            TimeInForce tif = TimeInForce::GTC) {
    return Order{.id = OrderId{id},
                 .side = side,
                 .price = Price{price},
                 .qty = Qty{qty},
                 .type = OrderType::Limit,
                 .tif = tif};
}

Order market(std::uint64_t id, Side side, std::int64_t qty, TimeInForce tif = TimeInForce::IOC) {
    return Order{.id = OrderId{id},
                 .side = side,
                 .price = Price{0},
                 .qty = Qty{qty},
                 .type = OrderType::Market,
                 .tif = tif};
}

// Checks that must hold after every successful submit:
// - conservation: filled + resting + cancelled == submitted quantity
// - the trades add up to the filled quantity
// - the book is still consistent
void require_accounted(const Book &book, const MatchResult &result, const Order &order) {
    REQUIRE(result.ok());
    CHECK(result.filled_qty.value + result.resting_qty.value + result.cancelled_qty.value ==
          order.qty.value);

    std::int64_t traded = 0;
    for (const auto &trade : result.trades) {
        traded += trade.qty.value;
    }
    CHECK(traded == result.filled_qty.value);

    REQUIRE_FALSE(book.check_invariants().has_value());
}

// The book from the Phase 1 guide's worked example: A1 sells 5 @ 101, A2 sells 10 @ 102.
Book make_guide_book() {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 101, 5)));
    REQUIRE(book.rest(limit(2, Side::Sell, 102, 10)));
    return book;
}

} // namespace

TEST_CASE("Phase 1 guide worked example: every row of the order-type table") {
    SECTION("Buy 8 market takes 5 @ 101 then 3 @ 102") {
        Book book = make_guide_book();
        const auto order = market(10, Side::Buy, 8);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        REQUIRE(result.trades.size() == 2);
        CHECK(result.trades[0].maker_id == OrderId{1});
        CHECK(result.trades[0].price == Price{101});
        CHECK(result.trades[0].qty == Qty{5});
        CHECK(result.trades[1].maker_id == OrderId{2});
        CHECK(result.trades[1].price == Price{102});
        CHECK(result.trades[1].qty == Qty{3});
        CHECK(result.filled_qty == Qty{8});
        CHECK(result.cancelled_qty == Qty{0});
        CHECK(book.depth_at(Side::Sell, Price{102}) == Qty{7});
    }

    SECTION("Buy 8 limit 101 IOC fills 5 and cancels 3") {
        Book book = make_guide_book();
        const auto order = limit(10, Side::Buy, 101, 8, TimeInForce::IOC);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        REQUIRE(result.trades.size() == 1);
        CHECK(result.trades[0].price == Price{101});
        CHECK(result.filled_qty == Qty{5});
        CHECK(result.resting_qty == Qty{0});
        CHECK(result.cancelled_qty == Qty{3});
        CHECK_FALSE(book.best_bid().has_value());
        CHECK(book.depth_at(Side::Sell, Price{102}) == Qty{10});
    }

    SECTION("Buy 8 limit 101 GTC fills 5 and rests 3") {
        Book book = make_guide_book();
        const auto order = limit(10, Side::Buy, 101, 8);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        CHECK(result.filled_qty == Qty{5});
        CHECK(result.resting_qty == Qty{3});
        CHECK(result.cancelled_qty == Qty{0});
        CHECK(book.best_bid() == Price{101});
        CHECK(book.depth_at(Side::Buy, Price{101}) == Qty{3});
    }

    SECTION("Buy 20 limit 102 FOK cannot fill and leaves the book unchanged") {
        Book book = make_guide_book();
        const auto before = book.snapshot();
        const auto order = limit(10, Side::Buy, 102, 20, TimeInForce::FOK);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        CHECK(result.trades.empty());
        CHECK(result.filled_qty == Qty{0});
        CHECK(result.cancelled_qty == Qty{20});
        CHECK(book.snapshot() == before);
    }

    SECTION("Buy 12 limit 102 FOK takes 5 @ 101 and 7 @ 102") {
        Book book = make_guide_book();
        const auto order = limit(10, Side::Buy, 102, 12, TimeInForce::FOK);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        REQUIRE(result.trades.size() == 2);
        CHECK(result.trades[0].qty == Qty{5});
        CHECK(result.trades[1].qty == Qty{7});
        CHECK(result.filled_qty == Qty{12});
        CHECK(result.cancelled_qty == Qty{0});
        CHECK(book.depth_at(Side::Sell, Price{102}) == Qty{3});
    }

    SECTION("Buy 5 market against an empty ask side cancels everything") {
        Book book;
        const auto order = market(10, Side::Buy, 5);
        const auto result = book.submit(order);
        require_accounted(book, result, order);

        CHECK(result.trades.empty());
        CHECK(result.filled_qty == Qty{0});
        CHECK(result.cancelled_qty == Qty{5});
    }
}

TEST_CASE("Market buy sweeps every ask level at maker prices") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 105, 10)));
    REQUIRE(book.rest(limit(3, Side::Sell, 200, 10)));

    const auto order = market(10, Side::Buy, 25);
    const auto result = book.submit(order);
    require_accounted(book, result, order);

    REQUIRE(result.trades.size() == 3);
    CHECK(result.trades[0].price == Price{100});
    CHECK(result.trades[1].price == Price{105});
    CHECK(result.trades[2].price == Price{200});
    CHECK(result.trades[2].qty == Qty{5});

    CHECK(result.filled_qty == Qty{25});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{0});
    CHECK(book.depth_at(Side::Sell, Price{200}) == Qty{5});
}

TEST_CASE("Market sell cancels the remainder after exhausting bids") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Buy, 100, 10)));

    const auto order = market(10, Side::Sell, 30);
    const auto result = book.submit(order);
    require_accounted(book, result, order);

    REQUIRE(result.trades.size() == 1);
    CHECK(result.filled_qty == Qty{10});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{20});

    // Nothing rests on either side.
    CHECK_FALSE(book.best_bid().has_value());
    CHECK_FALSE(book.best_ask().has_value());
}

TEST_CASE("IOC limit fills what crosses and leaves no resting order behind") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 110, 10)));

    // Limit 105 crosses only the 100 level.
    const auto order = limit(10, Side::Buy, 105, 25, TimeInForce::IOC);
    const auto result = book.submit(order);
    require_accounted(book, result, order);

    REQUIRE(result.trades.size() == 1);
    CHECK(result.trades[0].price == Price{100});
    CHECK(result.filled_qty == Qty{10});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{15});

    // The remainder did not rest at 105, and the 110 ask is untouched.
    CHECK_FALSE(book.best_bid().has_value());
    CHECK(book.depth_at(Side::Sell, Price{110}) == Qty{10});

    // No order with the IOC's ID is on the book.
    CHECK(book.cancel(OrderId{10}).error == CancelError::OrderNotFound);
}

TEST_CASE("FOK fills completely when available quantity exactly matches") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 101, 10)));

    const auto order = limit(10, Side::Buy, 101, 20, TimeInForce::FOK);
    const auto result = book.submit(order);
    require_accounted(book, result, order);

    CHECK(result.trades.size() == 2);
    CHECK(result.filled_qty == Qty{20});
    CHECK(result.cancelled_qty == Qty{0});
    CHECK_FALSE(book.best_ask().has_value());
}

TEST_CASE("FOK that cannot fully fill changes nothing: book, counters, or ID index") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 101, 10)));
    // Same-side liquidity must not count towards the FOK check.
    REQUIRE(book.rest(limit(3, Side::Buy, 99, 50)));

    const auto snapshot_before = book.snapshot();
    const auto next_seq_before = BookTestAccess::next_seq(book);
    const auto next_trade_seq_before = BookTestAccess::next_trade_seq(book);
    const auto index_size_before = BookTestAccess::index_size(book);

    const auto order = limit(10, Side::Buy, 101, 25, TimeInForce::FOK);
    const auto killed = book.submit(order);
    require_accounted(book, killed, order);

    CHECK(killed.trades.empty());
    CHECK(killed.filled_qty == Qty{0});
    CHECK(killed.resting_qty == Qty{0});
    CHECK(killed.cancelled_qty == Qty{25});

    CHECK(book.snapshot() == snapshot_before);
    CHECK(BookTestAccess::next_seq(book) == next_seq_before);
    CHECK(BookTestAccess::next_trade_seq(book) == next_trade_seq_before);
    CHECK(BookTestAccess::index_size(book) == index_size_before);

    // The killed order consumed no trade sequence numbers.
    const auto next_order = limit(11, Side::Buy, 100, 1);
    const auto next = book.submit(next_order);
    require_accounted(book, next, next_order);
    REQUIRE(next.trades.size() == 1);
    CHECK(next.trades[0].seq == 1);
}

TEST_CASE("Submit rejects invalid order type and time in force combinations") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    const auto before = book.snapshot();

    // Market order with a price.
    auto priced_market = market(10, Side::Buy, 5);
    priced_market.price = Price{100};
    CHECK(book.submit(priced_market).error == MatchError::InvalidPrice);

    // Market order with GTC.
    CHECK(book.submit(market(11, Side::Buy, 5, TimeInForce::GTC)).error ==
          MatchError::InvalidTimeInForce);

    // Limit order with zero price.
    CHECK(book.submit(limit(12, Side::Buy, 0, 5)).error == MatchError::InvalidPrice);

    // Out-of-range enum values.
    auto bad_type = limit(13, Side::Buy, 100, 5);
    bad_type.type = static_cast<OrderType>(7);
    CHECK(book.submit(bad_type).error == MatchError::InvalidOrderType);

    auto bad_tif = limit(14, Side::Buy, 100, 5);
    bad_tif.tif = static_cast<TimeInForce>(7);
    CHECK(book.submit(bad_tif).error == MatchError::InvalidTimeInForce);

    // None of the rejected orders touched the book.
    CHECK(book.snapshot() == before);
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("rest() accepts only GTC limit orders") {
    Book book;

    CHECK(book.rest(limit(1, Side::Buy, 100, 10, TimeInForce::IOC)).error ==
          RestError::InvalidTimeInForce);
    CHECK(book.rest(limit(2, Side::Buy, 100, 10, TimeInForce::FOK)).error ==
          RestError::InvalidTimeInForce);
    CHECK(book.rest(market(3, Side::Buy, 10)).error == RestError::InvalidOrderType);

    CHECK_FALSE(book.best_bid().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

} // namespace lobsim
