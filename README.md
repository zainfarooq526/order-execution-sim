# Order Book and Execution Simulator

[![CI](https://github.com/zainfarooq526/order-execution-sim/actions/workflows/ci.yml/badge.svg)](https://github.com/zainfarooq526/order-execution-sim/actions/workflows/ci.yml)

Three programs that talk to each other:

1. a **matching engine** in C++ (a limit order book behind a TCP server),
2. an **execution client** in Scala that takes a big order and feeds it into the engine in pieces, using TWAP or VWAP,
3. a **fake market** in Python that fires random orders at the engine so there's something to trade against.

Then a report that reads the engine's log and says how well each algo did.

I ran TWAP and VWAP head to head over 20 simulated markets. In theory VWAP should come out ahead. It didn't:

![Slippage per run](docs/slippage.png)

The bars are basically the same height in every run. [Why that happened](#twap-vs-vwap) is further down, and I think it's the most useful thing I got out of the project.

```mermaid
flowchart LR
    F[sim/flow.py: seeded background orders] -- NEW / CANCEL --> E[C++ matching engine, TCP]
    S[Scala EMS: TWAP / VWAP] -- child orders --> E
    E -- ACK / FILL / BOOK_TOP --> S
    E --> L[(logs/events.csv)]
    L --> R[report/execution_report.py]
    R --> D[docs/execution-report.md]
```

## Build and run

You need a C++20 compiler, CMake, a JDK, sbt and Python 3.10+. That's a lot of toolchain, I know.

```bash
python -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
make build      # CMake for the engine, sbt for the Scala client
make test       # 31 C++ tests, 26 Scala, 3 Python
make bench      # order book speed
make run        # 20 markets x 2 algos, takes about 5 minutes
make report     # writes docs/execution-report.md and the chart
```

If you'd like to watch a single run, open three terminals:

```bash
./engine/build/engine --port 9001 --log logs/events.csv
python sim/flow.py --port 9001 --seed 1 --duration 6
cd ems && sbt "run --algo twap --side buy --qty 5000 --slices 10 --slice-ms 400"
```

## The order book (`engine/`)

Prices are integers, in ticks. 0.1 can't be stored exactly as a float, and an order book spends all day asking "are these two prices equal?", so floats are out.

Each side of the book is a `std::map` from price to a queue of orders at that price. Bids are sorted high to low and asks low to high, which makes the best price `begin()` on both sides. The queue is a `std::list`. On top of that there's a hash map from order id to where that order sits (side, price, list iterator), so cancelling doesn't have to search for it.

| Operation | Cost |
|---|---|
| Best bid or ask | O(1) |
| Add an order | O(log P), P = number of price levels on that side |
| Cancel | O(1) on average, O(log P) if it was the last order at its price |
| Amend to a smaller size | O(1), and it keeps its place in line |
| Amend the price, or to a bigger size | a cancel plus an add, so it goes to the back |
| Match | O(number of fills + levels used up) |

Why `std::list` when everyone says never use `std::list`: every resting order has an iterator stored in the hash map, and erasing from the middle of a list doesn't invalidate anyone else's iterator. A vector or deque would.

Matching is price-time priority. Best price goes first, and at the same price whoever got there first. The trade happens at the resting order's price, so if you bid 102 against an offer at 100 you pay 100. Market orders take whatever is on the book and the unfilled part is thrown away.

There are 31 GoogleTest cases. The ones I'd look at first are the amend tests, because "does this amend keep its queue position" is the easiest rule to get subtly wrong.

### How fast

2,000,000 operations on one core: 60% new limit orders, 30% cancels, 10% market orders.

| | |
|---|---|
| Throughput | 4.76 million operations/sec |
| p50 | 125 ns |
| p99 | 625 ns |

That's on an Apple M4, Release build, and it is **only the data structure**. No network, no logging. Through the TCP server each order also gets parsed from JSON and written to a log file that's flushed every line, which is far slower, and I haven't measured that path. Also, the timer calls themselves cost tens of nanoseconds, so don't read much into the exact p50. More in [docs/benchmark.md](docs/benchmark.md).

A flat array indexed by price would beat the map. It needs a bounded price range though, and this is already much faster than anything here needs.

## The wire protocol

One JSON object per line over TCP.

```json
{"type": "NEW", "id": "TWAP.s0", "symbol": "ACME", "side": "BUY", "order_type": "LIMIT", "price": 10000, "qty": 500}
{"type": "ACK", "id": "TWAP.s0", "resting_qty": 380, "filled_qty": 120}
{"type": "FILL", "id": "TWAP.s0", "symbol": "ACME", "price": 10000, "qty": 120, "remaining": 380}
```

Clients send `NEW`, `CANCEL` and `AMEND`. The engine answers with `ACK` or `REJECT`, sends a `FILL` to each side of every trade, and broadcasts `BOOK_TOP` whenever the best bid or ask changes.

Real systems use FIX for this. I went with JSON lines because I can watch the traffic with `nc` and read the log in a few lines of Python, and writing a FIX parser wouldn't have taught me anything about matching or execution. [docs/protocol.md](docs/protocol.md) has the full reference and which FIX message each one corresponds to.

The engine is one thread running a `poll()` loop. Orders are handled strictly in the order they arrive, so there are no locks and never any doubt about who was first.

A small thing that made the client much simpler: the `ACK` says how much filled immediately (`filled_qty`). Otherwise the client has to guess when it has seen the last `FILL` for an order it just sent, and the only way to guess is a timeout.

## The execution client (`ems/`)

A trader who wants 50,000 shares doesn't send one order for 50,000, because that would eat through the book and move the price against them. An execution management system splits the "parent" order into small "child" orders spread over time. This is a small one of those.

Both algos cut the parent order into time slices. In every slice the client does the same two things:

1. Rest a limit order at the touch (the best bid, if buying). If somebody sells into it, you bought without paying the spread.
2. When the slice is up, cancel what didn't fill and cross the spread for the rest. That's a market order, or a limit order at the parent's limit price if it has one.

The only difference is slice size. **TWAP** makes them equal. **VWAP** sizes them by a volume profile in `config/volume_profile.json`, which is U-shaped like a real trading day: busy at the open and the close, quiet in the middle. The theory is that you trade more when there's more volume to hide in.

The part of this I'm happiest with is how it's tested. The executor only talks to a `Connection` trait and a `Clock` trait. In tests both are fakes, and the fake clock only moves when the executor waits. So a 10-slice order "runs" in microseconds, and I can set up the nasty case where a fill arrives after the cancel has been sent but before the engine has answered. Good luck hitting that on purpose with real sockets.

## TWAP vs VWAP

Same parent order (buy 5,000 shares, 10 slices of 400 ms), each algo, same 20 seeded markets.

| | Mean slippage | Median | Worst run | vs market VWAP | Fill rate | Child orders |
|---|---|---|---|---|---|---|
| TWAP | +2.82 bps | +2.45 bps | +8.61 bps | +0.36 bps | 100% | 15.4 |
| VWAP | +2.55 bps | +2.02 bps | +8.77 bps | +0.38 bps | 100% | 14.8 |

Slippage is the average price I paid compared with the mid price when the order arrived. Positive means I paid more.

VWAP "won" 10 of 20 runs. A 0.27 bps difference in the mean, when single runs vary by about 3 bps, is nothing.

Here's why, as far as I can tell. In my fake market the price is a random walk that has no idea my order exists. In a real market a big buy order pushes the price up, and VWAP's whole point is to reduce that push by trading when the market is busy. Mine has no push to reduce. All my order can do is eat the visible book, and both algos do that about equally.

What actually decides each run is luck: which way the price drifted. In the +8 bps runs the market walked up while I was buying. In the -0.5 bps runs it walked down, my resting bids all got hit, and I never had to cross the spread.

So the simulator can't tell the two algos apart, and to make it able to I'd need background orders that react to mine. That's the next thing I'd build. Per-run numbers: [docs/execution-report.md](docs/execution-report.md).

One more caveat. The background orders for a given seed are always the same, but everything runs on real sleeps, so how they interleave with my orders changes a little between runs. You'll get slightly different numbers than I did.

## What's not there

- Self-trade prevention. A client can trade with its own resting order.
- Simulated time. Driving all three programs from one clock would make runs exactly repeatable.
- A market that reacts to my orders (see above).
- A benchmark of the TCP path.
- Docker. Right now you need all four toolchains installed.

CI builds the engine with both gcc and clang, runs the Scala tests, and does two full runs end to end (engine, flow, client, report).

MIT license.
