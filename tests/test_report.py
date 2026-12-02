import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "report"))

from execution_report import analyse  # noqa: E402


def row(event, order_id="", price=0, qty=0, bid=0, ask=0, note=""):
    return {"event": event, "order_id": order_id, "price": str(price), "qty": str(qty), "bid": str(bid),
            "ask": str(ask), "note": note}


EVENTS = [
    row("BOOK_TOP", bid=9998, ask=10002),            # mid 10000 when our order arrives
    row("FILL", "F1-1", 9999, 500, note="taker"),    # before we arrive: not part of the market VWAP
    row("NEW", "TWAP.s0"),
    row("FILL", "TWAP.s0", 10000, 60, note="maker"),
    row("FILL", "F1-9", 10000, 60, note="taker"),
    row("BOOK_TOP", bid=10001, ask=10003),           # the market moved, arrival stays 10000
    row("NEW", "TWAP.s0x"),
    row("FILL", "TWAP.s0x", 10005, 40, note="taker"),
    row("FILL", "F1-3", 10005, 40, note="maker"),
    row("FILL", "TWAPX.s0", 1, 999, note="maker"),   # a different parent whose id starts the same
]


def test_buy_order_numbers():
    r = analyse(EVENTS, "TWAP", "BUY", 200)
    assert r["arrival_price"] == 10000
    assert r["avg_fill_price"] == 10002           # (60 * 10000 + 40 * 10005) / 100
    assert round(r["slippage_bps"], 6) == 2.0     # 2 ticks on 10000
    assert r["fill_rate"] == 0.5
    assert r["child_orders"] == 2
    # the market traded 60 @ 10000 and 40 @ 10005 while we worked: same as our average
    assert round(r["vs_vwap_bps"], 6) == 0.0


def test_selling_higher_than_arrival_is_negative_slippage():
    r = analyse(EVENTS, "TWAP", "SELL", 100)
    assert round(r["slippage_bps"], 6) == -2.0


def test_nothing_filled():
    r = analyse([row("BOOK_TOP", bid=99, ask=101), row("NEW", "P.s0")], "P", "BUY", 100)
    assert r["fill_rate"] == 0.0
    assert r["slippage_bps"] is None
    assert r["child_orders"] == 1
