// Throughput and latency of the order book alone (no network), one core.
// Mix: 60% new limit orders near the touch, 30% cancels of a random live order, 10% market orders.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "order_book.hpp"

using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
    const int ops = argc > 1 ? std::atoi(argv[1]) : 2'000'000;
    std::mt19937_64 rng(12345);
    std::uniform_int_distribution<int> pick(0, 99);
    std::uniform_int_distribution<ob::Price> offset(0, 20);
    std::uniform_int_distribution<ob::Qty> size(1, 100);

    ob::OrderBook book;
    std::vector<ob::OrderId> live;
    live.reserve(ops);
    std::vector<std::uint32_t> latency_ns;
    latency_ns.reserve(ops);
    ob::OrderId next_id = 1;
    const ob::Price mid = 10'000;
    long long fills = 0;

    // start with some depth so the first market orders have something to hit
    for (int i = 0; i < 2000; ++i) {
        const bool buy = i % 2 == 0;
        book.add_limit(next_id, buy ? ob::Side::Buy : ob::Side::Sell, buy ? mid - 1 - offset(rng) : mid + 1 + offset(rng),
                       size(rng));
        live.push_back(next_id++);
    }

    const auto start = Clock::now();
    for (int i = 0; i < ops; ++i) {
        const int roll = pick(rng);
        const auto t0 = Clock::now();
        if (roll < 60) {
            const bool buy = rng() & 1;
            // some of these land on the other side of the mid and trade
            const ob::Price price = buy ? mid + 2 - offset(rng) : mid - 2 + offset(rng);
            auto result = book.add_limit(next_id, buy ? ob::Side::Buy : ob::Side::Sell, price, size(rng));
            fills += static_cast<long long>(result->size());
            live.push_back(next_id++);
        } else if (roll < 90 && !live.empty()) {
            const size_t at = rng() % live.size();
            book.cancel(live[at]);  // may already be filled, which is a cheap miss
            live[at] = live.back();
            live.pop_back();
        } else {
            auto result = book.add_market(next_id++, (rng() & 1) ? ob::Side::Buy : ob::Side::Sell, size(rng));
            fills += static_cast<long long>(result->size());
        }
        latency_ns.push_back(static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count()));
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - start).count();

    std::sort(latency_ns.begin(), latency_ns.end());
    auto pct = [&](double p) { return latency_ns[static_cast<size_t>(p * (latency_ns.size() - 1))]; };
    std::printf("operations:      %d\n", ops);
    std::printf("fills:           %lld\n", fills);
    std::printf("resting at end:  %zu\n", book.size());
    std::printf("throughput:      %.0f ops/sec\n", ops / seconds);
    std::printf("latency p50:     %u ns\n", pct(0.50));
    std::printf("latency p99:     %u ns\n", pct(0.99));
    std::printf("latency p99.9:   %u ns\n", pct(0.999));
    return 0;
}
