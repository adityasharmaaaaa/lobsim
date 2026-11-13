#pragma once

#include "lobsim/core/order.hpp"

#include <cstdint>
#include <string_view>

namespace lobsim {

enum class CancelError : std::uint8_t {
    None,
    InvalidOrderId,
    OrderNotFound,
    InconsistentBookState
};

[[nodiscard]] constexpr std::string_view to_string(CancelError error) noexcept {
    switch (error) {
    case CancelError::None:
        return "None";
    case CancelError::InvalidOrderId:
        return "Invalid order id";
    case CancelError::OrderNotFound:
        return "Order not found";
    case CancelError::InconsistentBookState:
        return "Inconsistent book state";
    }

    return "Unknown Error";
}

struct CancelResult {
    CancelError error{CancelError::None};
    Qty cancelled_qty{};

    [[nodiscard]] constexpr bool ok() const noexcept {
        return error == CancelError::None;
    }

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return ok();
    }
};

} // namespace lobsim