# Order book benchmark

`engine/bench/bench_order_book.cpp`, Release build (`-O3`), one core, order book only (no network, no logging).

Reproduce:

```bash
make build
./engine/build/bench_order_book
```

Workload: 2,000,000 operations on a book pre-loaded with 2,000 orders. 60% new limit orders within 20 ticks of the mid (some cross and trade), 30% cancels of a random live order, 10% market orders. Fixed seed.

| | |
|---|---|
| Throughput | 4.76 million operations/sec |
| Latency p50 | 125 ns |
| Latency p99 | 625 ns |
| Latency p99.9 | 1,708 ns |
| Fills produced | 557,565 |
| Orders resting at the end | 420,994 |

Machine: Apple M4, 16 GB, macOS, Apple clang 14.

Raw output:

```
operations:      2000000
fills:           557565
resting at end:  420994
throughput:      4761123 ops/sec
latency p50:     125 ns
latency p99:     625 ns
latency p99.9:   1708 ns
```

## What this does and doesn't say

- Each operation is timed with two `steady_clock::now()` calls, which cost tens of nanoseconds themselves on this machine. The p50 is close to that floor, so read it as "about a hundred nanoseconds", not as an exact figure.
- This is the data structure by itself. Through the TCP server every order also pays for a JSON parse, a log line flushed to disk, and a `send`, which is orders of magnitude more. I have not benchmarked the server.
- The book grows to about 420,000 resting orders during the run, so the p99 includes `std::map` lookups in a tree with many price levels and the occasional allocation.
