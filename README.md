# Order Book and Execution Simulator

[![CI](https://github.com/zainfarooq526/order-execution-sim/actions/workflows/ci.yml/badge.svg)](https://github.com/zainfarooq526/order-execution-sim/actions/workflows/ci.yml)

A limit order book matching engine in C++, a Scala client that works large orders into it with TWAP and VWAP, a Python market simulator to trade against, and a report that measures how well each algo did.

**Stack:** C++20 · CMake · GoogleTest · Scala 3 · sbt · munit · Python · matplotlib · GitHub Actions

![Slippage per run](docs/slippage.png)

## What's in it

```mermaid
flowchart LR
    F[sim/flow.py: seeded background orders] -- NEW / CANCEL --> E[C++ matching engine, TCP]
    S[Scala EMS: TWAP / VWAP] -- child orders --> E
    E -- ACK / FILL / BOOK_TOP --> S
    E --> L[(logs/events.csv)]
    L --> R[report/execution_report.py]
    R --> D[docs/execution-report.md]
```

| Part | Where | What it does |
|---|---|---|
| Matching engine | `engine/` | Limit order book with price-time priority. Limit, market, cancel and amend. Runs as a single-threaded TCP server and logs every event to CSV. |
| Execution client | `ems/` | Takes one large "parent" order and splits it into child orders over time. This is what an execution management system (EMS) does for a trader. |
| Market simulator | `sim/` | Sends a seeded stream of random orders so there is a market to trade against, and runs the scenarios. |
| Report | `report/` | Reads the event logs and works out slippage, fill rate and child-order counts for each parent order. |

## Run it locally

Needs a C++20 compiler, CMake, a JDK, sbt and Python 3.10+.

```bash
python -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
make build      # engine with CMake, EMS with sbt
make test       # 31 C++ tests, 26 Scala tests, 3 Python tests
make bench      # order book throughput and latency
make run        # 20 seeded markets x TWAP and VWAP, about 5 minutes
make report     # writes docs/execution-report.md and docs/slippage.png
```

To watch one run by hand, in three terminals:

```bash
./engine/build/engine --port 9001 --log logs/events.csv
python sim/flow.py --port 9001 --seed 1 --duration 6
cd ems && sbt "run --algo twap --side buy --qty 5000 --slices 10 --slice-ms 400"
```

## The order book

Prices are integers (ticks). There is no floating point anywhere near money.

- Each side is a `std::map` from price to a FIFO queue (`std::list`) of orders. Bids sort high to low and asks low to high, so the best price is always `begin()`.
- A hash map from order id to (side, price, list iterator) finds any order without searching.

| Operation | Cost | Why |
|---|---|---|
| Best bid / ask | O(1) | `begin()` of the map |
| Add at an existing price | O(log P) | find the level, push to the back of its queue |
| Add at a new price | O(log P) | insert a level |
| Cancel | O(1) average, O(log P) if it empties the level | hash lookup, then erase through the stored list iterator |
| Amend down in size | O(1) average | changed in place, keeps its place in the queue |
| Amend price or size up | cancel + add | goes to the back of the queue |
| Match | O(fills + levels emptied) | walks from the best price |

P is the number of price levels on that side. `std::list` is used for the queues because erasing from the middle doesn't invalidate the iterators stored for every other order.

Matching is price-time priority: best price first, and at the same price whoever arrived first. A trade always happens at the resting order's price. A market order takes what is there and the rest is dropped.

### Benchmark

Order book alone, one core, 2,000,000 operations (60% new limit orders, 30% cancels, 10% market orders):

| | |
|---|---|
| Throughput | 4.76 million operations/sec |
| p50 latency | 125 ns |
| p99 latency | 625 ns |

Apple M4, Release build. Details and caveats in [docs/benchmark.md](docs/benchmark.md). This does not include the network or logging: through the TCP server every order also pays for JSON parsing and a flushed log line.

## The protocol

Newline-delimited JSON over TCP. In: `NEW`, `CANCEL`, `AMEND`. Out: `ACK`, `REJECT`, `FILL` to the order's owner, and `BOOK_TOP` to everyone when the best bid or ask changes.

```json
{"type": "NEW", "id": "TWAP.s0", "symbol": "ACME", "side": "BUY", "order_type": "LIMIT", "price": 10000, "qty": 500}
{"type": "ACK", "id": "TWAP.s0", "resting_qty": 380, "filled_qty": 120}
{"type": "FILL", "id": "TWAP.s0", "symbol": "ACME", "price": 10000, "qty": 120, "remaining": 380}
```

Full reference, including how each message maps to FIX: [docs/protocol.md](docs/protocol.md).

## The execution algos

Both split the parent order into slices over time. In each slice the client:

1. places a limit order at the touch (best bid when buying), so it earns the spread if someone trades with it,
2. at the end of the slice, cancels whatever is unfilled and crosses the spread for the shortfall (a market order, or a limit order at the parent's limit price if it has one).

The algos differ only in how big each slice is:

- **TWAP** (time-weighted): equal slices.
- **VWAP** (volume-weighted): slices in proportion to a volume profile from `config/volume_profile.json`. The profile is U-shaped, more at the start and end and less in the middle, like a real trading day. The idea is to trade more when the market is busier and your order is a smaller part of it.

The client keeps per-parent state (sent, filled, remaining, average fill price) and handles rejects, partial fills, and the case where a fill and a cancel cross on the wire. The executor talks to a small `Connection` trait, so the tests run it against a fake engine with a fake clock: a 10-slice order runs in microseconds and every test is deterministic.

## Execution results

The same parent order (buy 5,000 shares in 10 slices of 400 ms) was run with each algo against the same 20 seeded markets.

| Algo | Mean slippage vs arrival | Median | Worst run | Mean vs market VWAP | Fill rate | Avg child orders |
|---|---|---|---|---|---|---|
| TWAP | +2.82 bps | +2.45 bps | +8.61 bps | +0.36 bps | 100% | 15.4 |
| VWAP | +2.55 bps | +2.02 bps | +8.77 bps | +0.38 bps | 100% | 14.8 |

Slippage is the average fill price against the mid price when the order arrived. Positive means paying more than the arrival price.

**The two algos came out the same.** VWAP had lower slippage in 10 of the 20 runs, and a 0.27 bps difference in the mean is well inside the run-to-run spread of about 3 bps. I think that is the right result for this simulator: the background price is a random walk that doesn't react to my order, so there is no market impact for VWAP to reduce by trading in the busy periods. What decides each run is which way the price drifted while the order was working. Per-run numbers and the reasoning are in [docs/execution-report.md](docs/execution-report.md).

## Tests

| | Count | Covers |
|---|---|---|
| C++ (GoogleTest) | 31 | resting, crossing, partial fills across levels, time priority, market orders on empty and thin books, cancel of a partly filled order, amends that keep and lose priority, rejects |
| Scala (munit) | 26 | slicing math always sums to the parent quantity, each executor path against a fake engine: passive fill, cancel and cross, partial fill, reject, cancel/fill race, limit price |
| Python (pytest) | 3 | slippage and VWAP maths on a hand-built event log |

CI builds and tests the engine with both gcc and clang on Ubuntu, runs the Scala tests, and runs two full seeded scenarios end to end (engine + flow + EMS + report).

## Design decisions

- **Integer ticks for prices.** Floating point can't represent 0.1 exactly, and an order book compares prices for equality all the time. With integers, two orders at the same price are always at the same level.
- **`std::map` + `std::list` + a hash index.** It is the textbook structure and every operation's cost is easy to state. A flat array indexed by price would be faster and more cache-friendly, but needs a bounded price range, and 4.7 million operations a second is far more than this simulator needs.
- **One thread.** The engine is a single `poll()` loop. Orders are processed in the order they arrive, so there are no locks and no question about which order came first. Real exchanges also keep the matching core for one book single-threaded for this reason.
- **JSON lines instead of FIX.** I can read the traffic with `nc` and parse the log with five lines of Python. FIX would be the right choice for talking to real counterparties, and the protocol doc shows how the messages map across.
- **`filled_qty` in the ACK.** The client needs to know when it has seen all the fills for an order it just sent. Telling it up front how much filled immediately is simpler than a timeout.
- **The algos are tested without a network or a clock.** The executor depends on a `Connection` and a `Clock` trait. That made the cancel/fill race testable, which would be nearly impossible to hit on purpose with real sockets.

## What I'd do next

- Self-trade prevention. Right now a client can trade with its own resting order.
- Make the scenarios deterministic by driving everything from simulated time instead of wall-clock sleeps. Today the same seed gives the same background orders but not the same interleaving with the EMS.
- A participation-rate (POV) algo, and letting VWAP adapt to the volume it actually sees instead of a fixed profile.
- Benchmark the TCP path, then move logging off the matching thread.
- A Docker Compose file so the whole thing runs with one command and no local toolchain.

## License

MIT
