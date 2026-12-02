#pragma once

#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace ob {

using OrderId = std::uint64_t;
using Price = std::int64_t;  // ticks, never floating point
using Qty = std::int64_t;

enum class Side { Buy, Sell };

struct Fill {
    OrderId taker_id;
    OrderId maker_id;
    Price price;  // always the resting (maker) order's price
    Qty qty;
    Qty taker_remaining;
    Qty maker_remaining;
};

struct Level {
    Price price;
    Qty qty;
};

enum class AmendResult { Ok, NotFound, Invalid };

class OrderBook {
public:
    // Each returns the fills the order caused. Returns std::nullopt if the order is rejected
    // (duplicate id, non-positive quantity or price).
    std::optional<std::vector<Fill>> add_limit(OrderId id, Side side, Price price, Qty qty);
    // Whatever a market order can't fill is dropped, it never rests.
    std::optional<std::vector<Fill>> add_market(OrderId id, Side side, Qty qty);

    bool cancel(OrderId id);

    // Lowering the quantity keeps the order's place in the queue. Changing the price or raising
    // the quantity sends it to the back, and a new price can cross and trade (fills go in `fills`).
    AmendResult amend(OrderId id, Price new_price, Qty new_qty, std::vector<Fill>* fills = nullptr);

    std::optional<Level> best_bid() const;
    std::optional<Level> best_ask() const;
    std::vector<Level> depth(Side side, std::size_t levels) const;

    bool contains(OrderId id) const { return index_.count(id) > 0; }
    Qty remaining(OrderId id) const;
    std::size_t size() const { return index_.size(); }

private:
    struct Order {
        OrderId id;
        Qty qty;
    };
    using Queue = std::list<Order>;  // FIFO at one price

    struct Locator {
        Side side;
        Price price;
        Queue::iterator it;
    };

    // bids sorted high to low, asks low to high, so begin() is always the best price
    std::map<Price, Queue, std::greater<Price>> bids_;
    std::map<Price, Queue, std::less<Price>> asks_;
    std::unordered_map<OrderId, Locator> index_;

    template <typename Book>
    void match(Book& book, OrderId taker, Side side, std::optional<Price> limit, Qty& qty, std::vector<Fill>& fills);
    void rest(OrderId id, Side side, Price price, Qty qty);
};

}  // namespace ob
