#pragma once

#include "lobsim/core/order.hpp"

#include <cstdint>

namespace lobsim {

struct Trade {
    OrderId maker_id{};
    OrderId taker_id{};
    Price price{};
    Qty qty{};
    std::uint64_t seq{};
};

} // namespace lobsim