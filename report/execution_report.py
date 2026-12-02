"""Execution quality from the engine's event logs.

    python report/execution_report.py

Reads logs/runs.csv and each run's event log, and writes docs/execution-report.md and docs/slippage.png.
All prices are in ticks.
"""

import csv
import statistics
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LOGS = ROOT / "logs"
DOCS = ROOT / "docs"


def analyse(events, parent_id, side, quantity):
    """Numbers for one parent order, from the rows of one events.csv.

    arrival price   mid of the book just before the parent's first child order
    slippage (bps)  how much worse than arrival we traded. Positive = cost, for buys and sells alike.
    """
    mid = None
    arrival = None
    filled = notional = 0
    children = set()
    market_qty = market_notional = 0

    for e in events:
        ours = e["order_id"] == parent_id or e["order_id"].startswith(parent_id + ".")
        if e["event"] == "BOOK_TOP":
            bid, ask = int(e["bid"]), int(e["ask"])
            if bid > 0 and ask > 0:
                mid = (bid + ask) / 2
        elif e["event"] == "NEW" and ours:
            children.add(e["order_id"])
            if arrival is None:
                arrival = mid
        elif e["event"] == "FILL":
            price, qty = int(e["price"]), int(e["qty"])
            if ours:
                filled += qty
                notional += price * qty
            # every trade is logged twice (taker and maker). Count it once for the market's VWAP,
            # and only while our order is working.
            if e["note"] == "taker" and arrival is not None:
                market_qty += qty
                market_notional += price * qty

    if not filled or arrival is None:
        return {"arrival_price": arrival, "avg_fill_price": None, "slippage_bps": None, "vs_vwap_bps": None,
                "fill_rate": 0.0, "child_orders": len(children)}
    avg = notional / filled
    sign = 1 if side == "BUY" else -1
    market_vwap = market_notional / market_qty
    return {
        "arrival_price": arrival,
        "avg_fill_price": avg,
        "slippage_bps": sign * (avg - arrival) / arrival * 10_000,
        "vs_vwap_bps": sign * (avg - market_vwap) / market_vwap * 10_000,
        "fill_rate": filled / quantity,
        "child_orders": len(children),
    }


def load(path):
    with path.open() as f:
        return list(csv.DictReader(f))


def chart(results, path):
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    seeds = sorted({r["seed"] for r in results})
    fig, ax = plt.subplots(figsize=(9, 4))
    for offset, algo, colour in ((-0.2, "TWAP", "#2f6fed"), (0.2, "VWAP", "#e8833a")):
        values = [next(r["slippage_bps"] for r in results if r["seed"] == s and r["algo"] == algo) for s in seeds]
        ax.bar([s + offset for s in seeds], values, width=0.4, label=algo, color=colour)
    ax.axhline(0, color="black", linewidth=0.8)
    ax.set_xticks(seeds)
    ax.set_xlabel("Run (flow seed)")
    ax.set_ylabel("Slippage vs arrival (bps)")
    ax.set_title("Buy 5,000 shares: slippage per run")
    ax.legend()
    fig.tight_layout()
    fig.savefig(path, dpi=130)


def main():
    runs = load(LOGS / "runs.csv")
    results = []
    for run in runs:
        stats = analyse(load(LOGS / run["log"]), run["parent_id"], run["side"], float(run["quantity"]))
        results.append({"seed": int(run["seed"]), "algo": run["algo"], **stats})
    results = [r for r in results if r["slippage_bps"] is not None]
    if not results:
        sys.exit("no filled runs found")

    seeds = sorted({r["seed"] for r in results})
    lines = [
        "# Execution report: TWAP vs VWAP",
        "",
        f"Parent order: buy {float(runs[0]['quantity']):,.0f} shares of ACME in 10 slices. Each algo was run against "
        f"the same {len(seeds)} seeded markets (`sim/flow.py`).",
        "",
        "Reproduce: `make build && python sim/run_scenarios.py && python report/execution_report.py`. "
        "Order arrival is driven by wall-clock sleeps, so numbers move a little from one machine and run to the next.",
        "",
        "- **Slippage** is average fill price against the mid price when the parent order arrived, in basis points. "
        "Positive means we paid more than the arrival price.",
        "- **vs market VWAP** is average fill price against the volume-weighted price of everything that traded "
        "while the order was working.",
        "",
        "| Algo | Mean slippage | Median | Worst run | Std dev | Mean vs market VWAP | Fill rate | Child orders |",
        "|---|---|---|---|---|---|---|---|",
    ]
    for algo in ("TWAP", "VWAP"):
        rows = [r for r in results if r["algo"] == algo]
        slip = [r["slippage_bps"] for r in rows]
        lines.append(
            f"| {algo} | {statistics.mean(slip):+.2f} bps | {statistics.median(slip):+.2f} bps | {max(slip):+.2f} bps "
            f"| {statistics.pstdev(slip):.2f} | {statistics.mean(r['vs_vwap_bps'] for r in rows):+.2f} bps "
            f"| {statistics.mean(r['fill_rate'] for r in rows) * 100:.1f}% "
            f"| {statistics.mean(r['child_orders'] for r in rows):.1f} |")

    wins = sum(
        1 for s in seeds
        if next(r["slippage_bps"] for r in results if r["seed"] == s and r["algo"] == "VWAP")
        < next(r["slippage_bps"] for r in results if r["seed"] == s and r["algo"] == "TWAP"))
    lines += ["", f"VWAP had lower slippage than TWAP in {wins} of {len(seeds)} runs.", "",
              "![Slippage per run](slippage.png)", "", "## Every run", "",
              "| Seed | Algo | Arrival | Avg fill | Slippage | vs market VWAP | Fill rate | Child orders |",
              "|---|---|---|---|---|---|---|---|"]
    for r in sorted(results, key=lambda r: (r["seed"], r["algo"])):
        lines.append(f"| {r['seed']} | {r['algo']} | {r['arrival_price']:.1f} | {r['avg_fill_price']:.2f} | "
                     f"{r['slippage_bps']:+.2f} bps | {r['vs_vwap_bps']:+.2f} bps | {r['fill_rate'] * 100:.0f}% | "
                     f"{r['child_orders']} |")

    out = DOCS / "execution-report.md"
    notes = out.read_text().split("## Notes", 1)[1] if out.exists() and "## Notes" in out.read_text() else None
    if notes:
        lines += ["", "## Notes" + notes.rstrip()]
    out.write_text("\n".join(lines) + "\n")
    chart(results, DOCS / "slippage.png")
    print(f"wrote {out.relative_to(ROOT)} and docs/slippage.png")


if __name__ == "__main__":
    main()
