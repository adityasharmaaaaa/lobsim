#pragma once

#include <compare>
#include <cstdint>

namespace lobsim {

// prices are represented as integer ticks, never floating-point values.
struct Price {
    std::int64_t ticks{};
    auto operator<=>(const Price &) const = default;
};

// signed deliberately: rest() must be able to reject negative input safely.
struct Qty {
    std::int64_t value{};
    auto operator<=>(const Qty &) const = default;
};

struct OrderId {
    std::uint64_t value{};
    auto operator<=>(const OrderId &) const = default;
};

enum class Side : std::uint8_t { Buy, Sell };

enum class OrderType : std::uint8_t { Limit, Market };

enum class TimeInForce : std::uint8_t { GTC, IOC, FOK };

struct Order {
    OrderId id{};
    Side side{};
    Price price{}; // must be zero for market orders
    Qty qty{};
    // Assigned by Book::rest; caller-provided values are ignored.
    std::uint64_t seq{};
    // Declared after seq so existing positional initializers stay valid.
    OrderType type{OrderType::Limit};
    TimeInForce tif{TimeInForce::GTC};
};

} // namespace lobsim
