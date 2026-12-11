#pragma once

#include "lobsim/book/trade.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace lobsim {

enum class MatchError : std::uint8_t {
    None,
    InvalidOrderId,
    InvalidPrice,
    InvalidQuantity,
    DuplicateOrderId,
    InvalidSide,
    InvalidOrderType,
    InvalidTimeInForce,
    OrderSequenceExhausted,
    TradeSequenceExhausted,
    InconsistentBookState,
};

[[nodiscard]] constexpr std::string_view to_string(MatchError error) noexcept {
    switch (error) {
    case MatchError::None:
        return "None";
    case MatchError::InvalidOrderId:
        return "Invalid order id";
    case MatchError::InvalidPrice:
        return "Invalid price";
    case MatchError::InvalidQuantity:
        return "Invalid quantity";
    case MatchError::DuplicateOrderId:
        return "Duplicate order id";
    case MatchError::InvalidSide:
        return "Invalid side";
    case MatchError::InvalidOrderType:
        return "Invalid order type";
    case MatchError::InvalidTimeInForce:
        return "Invalid time in force";
    case MatchError::OrderSequenceExhausted:
        return "Order sequence exhausted";
    case MatchError::TradeSequenceExhausted:
        return "Trade sequence exhausted";
    case MatchError::InconsistentBookState:
        return "Inconsistent book state";
    }

    return "Unknown error";
}

struct MatchResult {
    MatchError error{MatchError::None};

    std::vector<Trade> trades;

    Qty filled_qty{};
    Qty resting_qty{};
    Qty cancelled_qty{};

    [[nodiscard]] constexpr bool ok() const noexcept {
        return error == MatchError::None;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return ok();
    }
};

} // namespace lobsim