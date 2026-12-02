#include "order_book.hpp"

namespace ob {

template <typename Book>
void OrderBook::match(Book& book, OrderId taker, Side side, std::optional<Price> limit, Qty& qty,
                      std::vector<Fill>& fills) {
    while (qty > 0 && !book.empty()) {
        auto level = book.begin();
        const Price price = level->first;
        if (limit) {
            const bool crosses = side == Side::Buy ? price <= *limit : price >= *limit;
            if (!crosses) break;
        }
        Queue& queue = level->second;
        while (qty > 0 && !queue.empty()) {
            Order& maker = queue.front();
            const Qty traded = qty < maker.qty ? qty : maker.qty;
            qty -= traded;
            maker.qty -= traded;
            fills.push_back({taker, maker.id, price, traded, qty, maker.qty});
            if (maker.qty == 0) {
                index_.erase(maker.id);
                queue.pop_front();
            }
        }
        if (queue.empty()) book.erase(level);
    }
}

void OrderBook::rest(OrderId id, Side side, Price price, Qty qty) {
    Queue& queue = side == Side::Buy ? bids_[price] : asks_[price];
    queue.push_back({id, qty});
    index_[id] = {side, price, std::prev(queue.end())};
}

std::optional<std::vector<Fill>> OrderBook::add_limit(OrderId id, Side side, Price price, Qty qty) {
    if (qty <= 0 || price <= 0 || contains(id)) return std::nullopt;
    std::vector<Fill> fills;
    if (side == Side::Buy) {
        match(asks_, id, side, price, qty, fills);
    } else {
        match(bids_, id, side, price, qty, fills);
    }
    if (qty > 0) rest(id, side, price, qty);
    return fills;
}

std::optional<std::vector<Fill>> OrderBook::add_market(OrderId id, Side side, Qty qty) {
    if (qty <= 0 || contains(id)) return std::nullopt;
    std::vector<Fill> fills;
    if (side == Side::Buy) {
        match(asks_, id, side, std::nullopt, qty, fills);
    } else {
        match(bids_, id, side, std::nullopt, qty, fills);
    }
    return fills;
}

bool OrderBook::cancel(OrderId id) {
    auto found = index_.find(id);
    if (found == index_.end()) return false;
    const Locator loc = found->second;
    if (loc.side == Side::Buy) {
        auto level = bids_.find(loc.price);
        level->second.erase(loc.it);
        if (level->second.empty()) bids_.erase(level);
    } else {
        auto level = asks_.find(loc.price);
        level->second.erase(loc.it);
        if (level->second.empty()) asks_.erase(level);
    }
    index_.erase(found);
    return true;
}

AmendResult OrderBook::amend(OrderId id, Price new_price, Qty new_qty, std::vector<Fill>* fills) {
    auto found = index_.find(id);
    if (found == index_.end()) return AmendResult::NotFound;
    if (new_qty <= 0 || new_price <= 0) return AmendResult::Invalid;

    const Locator loc = found->second;
    if (new_price == loc.price && new_qty <= loc.it->qty) {
        loc.it->qty = new_qty;  // smaller size at the same price: keep the place in the queue
        return AmendResult::Ok;
    }
    // anything else is a cancel and a new order, so it goes to the back
    cancel(id);
    auto result = add_limit(id, loc.side, new_price, new_qty);
    if (fills && result) *fills = std::move(*result);
    return AmendResult::Ok;
}

std::optional<Level> OrderBook::best_bid() const {
    auto levels = depth(Side::Buy, 1);
    if (levels.empty()) return std::nullopt;
    return levels.front();
}

std::optional<Level> OrderBook::best_ask() const {
    auto levels = depth(Side::Sell, 1);
    if (levels.empty()) return std::nullopt;
    return levels.front();
}

template <typename Book>
static std::vector<Level> collect(const Book& book, std::size_t levels) {
    std::vector<Level> out;
    for (auto it = book.begin(); it != book.end() && out.size() < levels; ++it) {
        Qty total = 0;
        for (const auto& order : it->second) total += order.qty;
        out.push_back({it->first, total});
    }
    return out;
}

std::vector<Level> OrderBook::depth(Side side, std::size_t levels) const {
    return side == Side::Buy ? collect(bids_, levels) : collect(asks_, levels);
}

Qty OrderBook::remaining(OrderId id) const {
    auto found = index_.find(id);
    return found == index_.end() ? 0 : found->second.it->qty;
}

}  // namespace ob
