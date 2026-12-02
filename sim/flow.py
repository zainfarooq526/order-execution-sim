"""Background market: sends a stream of random orders to the engine so the EMS has something to trade against.

    python sim/flow.py --port 9001 --seed 1 --duration 5

The mid price does a random walk, orders arrive as a Poisson process whose rate follows the U-shaped
volume profile (busy at the start and end), and the mix is mostly limit orders with some market orders
and cancels. The same seed gives the same sequence of orders.
"""

import argparse
import json
import random
import socket
import threading
import time
from pathlib import Path

PROFILE = Path(__file__).resolve().parent.parent / "config" / "volume_profile.json"


def drain(sock):
    """Read and throw away whatever the engine sends, so its send buffer never fills up."""
    try:
        while sock.recv(65536):
            pass
    except OSError:
        pass


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9001)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--duration", type=float, default=5.0, help="seconds")
    parser.add_argument("--symbol", default="ACME")
    parser.add_argument("--mid", type=int, default=10_000, help="starting mid price in ticks")
    parser.add_argument("--rate", type=float, default=150.0, help="average orders per second")
    args = parser.parse_args()

    rng = random.Random(args.seed)
    weights = json.loads(PROFILE.read_text())["weights"]
    average_weight = sum(weights) / len(weights)

    sock = socket.create_connection((args.host, args.port))
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    threading.Thread(target=drain, args=(sock,), daemon=True).start()

    count = 0
    live = []

    def send(**message):
        sock.sendall((json.dumps(message) + "\n").encode())

    def limit(side, price, qty):
        nonlocal count
        count += 1
        order_id = f"F{args.seed}-{count}"
        send(type="NEW", id=order_id, symbol=args.symbol, side=side, order_type="LIMIT", price=price, qty=qty)
        live.append(order_id)

    # starting book: 8 levels each side
    mid = args.mid
    for level in range(1, 9):
        limit("BUY", mid - level, rng.randint(150, 400))
        limit("SELL", mid + level, rng.randint(150, 400))

    start = time.monotonic()
    while (elapsed := time.monotonic() - start) < args.duration:
        bucket = min(int(elapsed / args.duration * len(weights)), len(weights) - 1)
        rate = args.rate * weights[bucket] / average_weight
        time.sleep(rng.expovariate(rate))

        mid += rng.choice([-1, 0, 0, 0, 1])
        roll = rng.random()
        side = rng.choice(["BUY", "SELL"])
        if roll < 0.70:
            distance = rng.randint(1, 6)
            limit(side, mid - distance if side == "BUY" else mid + distance, rng.randint(50, 300))
        elif roll < 0.90:
            count += 1
            send(type="NEW", id=f"F{args.seed}-{count}", symbol=args.symbol, side=side, order_type="MARKET",
                 qty=rng.randint(20, 150))
        elif live:
            # may already be filled, in which case the engine rejects the cancel. That's fine.
            send(type="CANCEL", id=live.pop(rng.randrange(len(live))))

    sock.close()
    print(f"flow seed {args.seed}: sent {count} orders in {args.duration:.1f}s")


if __name__ == "__main__":
    main()
