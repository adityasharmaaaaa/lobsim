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

} // namespace

TEST_CASE("Market buy sweeps every ask level regardless of price") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 105, 10)));
    REQUIRE(book.rest(limit(3, Side::Sell, 200, 10)));

    const auto result = book.submit(market(10, Side::Buy, 25));

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 3);
    CHECK(result.trades[0].price == Price{100});
    CHECK(result.trades[1].price == Price{105});
    CHECK(result.trades[2].price == Price{200});
    CHECK(result.trades[2].qty == Qty{5});

    CHECK(result.filled_qty == Qty{25});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{0});

    CHECK(book.depth_at(Side::Sell, Price{200}) == Qty{5});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Market sell cancels the remainder after exhausting bids") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Buy, 100, 10)));

    const auto result = book.submit(market(10, Side::Sell, 30));

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 1);
    CHECK(result.filled_qty == Qty{10});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{20});

    // Nothing rests on either side.
    CHECK_FALSE(book.best_bid().has_value());
    CHECK_FALSE(book.best_ask().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Market order against an empty book cancels everything") {
    Book book;

    const auto result = book.submit(market(10, Side::Buy, 50));

    REQUIRE(result.ok());
    CHECK(result.trades.empty());
    CHECK(result.filled_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{50});
    CHECK_FALSE(book.best_bid().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("IOC limit fills what crosses and cancels the rest") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 110, 10)));

    // Limit 105 crosses only the 100 level.
    const auto result = book.submit(limit(10, Side::Buy, 105, 25, TimeInForce::IOC));

    REQUIRE(result.ok());
    REQUIRE(result.trades.size() == 1);
    CHECK(result.trades[0].price == Price{100});
    CHECK(result.filled_qty == Qty{10});
    CHECK(result.resting_qty == Qty{0});
    CHECK(result.cancelled_qty == Qty{15});

    // The remainder did not rest at 105, and the 110 ask is untouched.
    CHECK_FALSE(book.best_bid().has_value());
    CHECK(book.depth_at(Side::Sell, Price{110}) == Qty{10});
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("FOK fills completely when enough liquidity crosses") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 101, 10)));

    const auto result = book.submit(limit(10, Side::Buy, 101, 20, TimeInForce::FOK));

    REQUIRE(result.ok());
    CHECK(result.trades.size() == 2);
    CHECK(result.filled_qty == Qty{20});
    CHECK(result.cancelled_qty == Qty{0});
    CHECK_FALSE(book.best_ask().has_value());
    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("FOK that cannot fully fill leaves the book and trade sequence untouched") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));
    REQUIRE(book.rest(limit(2, Side::Sell, 101, 10)));

    const auto killed = book.submit(limit(10, Side::Buy, 101, 25, TimeInForce::FOK));

    REQUIRE(killed.ok());
    CHECK(killed.trades.empty());
    CHECK(killed.filled_qty == Qty{0});
    CHECK(killed.resting_qty == Qty{0});
    CHECK(killed.cancelled_qty == Qty{25});

    CHECK(book.depth_at(Side::Sell, Price{100}) == Qty{10});
    CHECK(book.depth_at(Side::Sell, Price{101}) == Qty{10});
    CHECK_FALSE(book.best_bid().has_value());

    // The killed order consumed no trade sequence numbers.
    const auto next = book.submit(limit(11, Side::Buy, 100, 1));
    REQUIRE(next.trades.size() == 1);
    CHECK(next.trades[0].seq == 1);

    REQUIRE_FALSE(book.check_invariants().has_value());
}

TEST_CASE("Submit rejects invalid order type and time in force combinations") {
    Book book;
    REQUIRE(book.rest(limit(1, Side::Sell, 100, 10)));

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
    CHECK(book.depth_at(Side::Sell, Price{100}) == Qty{10});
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
