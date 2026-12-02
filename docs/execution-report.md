# Execution report: TWAP vs VWAP

Parent order: buy 5,000 shares of ACME in 10 slices. Each algo was run against the same 20 seeded markets (`sim/flow.py`).

Reproduce: `make build && python sim/run_scenarios.py && python report/execution_report.py`. Order arrival is driven by wall-clock sleeps, so numbers move a little from one machine and run to the next.

- **Slippage** is average fill price against the mid price when the parent order arrived, in basis points. Positive means we paid more than the arrival price.
- **vs market VWAP** is average fill price against the volume-weighted price of everything that traded while the order was working.

| Algo | Mean slippage | Median | Worst run | Std dev | Mean vs market VWAP | Fill rate | Child orders |
|---|---|---|---|---|---|---|---|
| TWAP | +2.82 bps | +2.45 bps | +8.61 bps | 3.09 | +0.36 bps | 100.0% | 15.4 |
| VWAP | +2.55 bps | +2.02 bps | +8.77 bps | 3.31 | +0.38 bps | 100.0% | 14.8 |

VWAP had lower slippage than TWAP in 10 of 20 runs.

![Slippage per run](slippage.png)

## Every run

| Seed | Algo | Arrival | Avg fill | Slippage | vs market VWAP | Fill rate | Child orders |
|---|---|---|---|---|---|---|---|
| 1 | TWAP | 10009.0 | 10011.15 | +2.15 bps | -0.66 bps | 100% | 20 |
| 1 | VWAP | 10009.0 | 10011.39 | +2.39 bps | -0.49 bps | 100% | 19 |
| 2 | TWAP | 9998.5 | 9998.00 | -0.50 bps | +2.02 bps | 100% | 10 |
| 2 | VWAP | 9999.5 | 9999.00 | -0.50 bps | +2.77 bps | 100% | 10 |
| 3 | TWAP | 9994.5 | 9994.00 | -0.50 bps | +2.52 bps | 100% | 10 |
| 3 | VWAP | 9995.5 | 9995.00 | -0.50 bps | +3.24 bps | 100% | 10 |
| 4 | TWAP | 9997.5 | 9999.23 | +1.74 bps | +1.53 bps | 100% | 15 |
| 4 | VWAP | 9997.5 | 9999.33 | +1.83 bps | +1.65 bps | 100% | 15 |
| 5 | TWAP | 9996.0 | 9997.13 | +1.13 bps | +2.88 bps | 100% | 11 |
| 5 | VWAP | 9996.0 | 9997.30 | +1.30 bps | +3.18 bps | 100% | 11 |
| 6 | TWAP | 9997.5 | 9997.00 | -0.50 bps | -0.67 bps | 100% | 10 |
| 6 | VWAP | 9997.5 | 9996.99 | -0.51 bps | -0.60 bps | 100% | 10 |
| 7 | TWAP | 9999.5 | 9999.00 | -0.50 bps | +5.74 bps | 100% | 10 |
| 7 | VWAP | 9999.5 | 9998.15 | -1.35 bps | +5.15 bps | 100% | 13 |
| 8 | TWAP | 9999.5 | 10001.07 | +1.57 bps | -1.29 bps | 100% | 15 |
| 8 | VWAP | 10000.5 | 10000.92 | +0.42 bps | -1.45 bps | 100% | 12 |
| 9 | TWAP | 10001.5 | 10009.18 | +7.68 bps | -3.00 bps | 100% | 20 |
| 9 | VWAP | 10001.5 | 10010.27 | +8.77 bps | -1.94 bps | 100% | 20 |
| 10 | TWAP | 9992.5 | 9996.14 | +3.64 bps | -0.40 bps | 100% | 19 |
| 10 | VWAP | 9992.5 | 9995.95 | +3.45 bps | -0.58 bps | 100% | 20 |
| 11 | TWAP | 9996.5 | 9999.27 | +2.77 bps | -1.54 bps | 100% | 15 |
| 11 | VWAP | 9998.0 | 9997.20 | -0.80 bps | -3.14 bps | 100% | 11 |
| 12 | TWAP | 10002.5 | 10007.46 | +4.95 bps | +1.19 bps | 100% | 16 |
| 12 | VWAP | 10003.0 | 10007.07 | +4.07 bps | +1.01 bps | 100% | 16 |
| 13 | TWAP | 10002.5 | 10006.13 | +3.63 bps | -1.12 bps | 100% | 17 |
| 13 | VWAP | 10002.5 | 10006.28 | +3.77 bps | -0.88 bps | 100% | 17 |
| 14 | TWAP | 9994.5 | 10003.10 | +8.61 bps | -1.27 bps | 100% | 20 |
| 14 | VWAP | 9994.5 | 10002.85 | +8.36 bps | -1.42 bps | 100% | 20 |
| 15 | TWAP | 10002.0 | 10005.64 | +3.64 bps | -1.50 bps | 100% | 19 |
| 15 | VWAP | 10002.0 | 10005.84 | +3.84 bps | -1.37 bps | 100% | 20 |
| 16 | TWAP | 9990.5 | 9990.29 | -0.21 bps | +0.94 bps | 100% | 14 |
| 16 | VWAP | 9990.5 | 9990.00 | -0.50 bps | +0.67 bps | 100% | 10 |
| 17 | TWAP | 9998.5 | 9997.19 | -1.31 bps | +2.12 bps | 100% | 12 |
| 17 | VWAP | 9998.5 | 9997.47 | -1.03 bps | +2.36 bps | 100% | 12 |
| 18 | TWAP | 10005.0 | 10013.05 | +8.05 bps | -0.09 bps | 100% | 20 |
| 18 | VWAP | 10005.0 | 10013.19 | +8.18 bps | -0.11 bps | 100% | 20 |
| 19 | TWAP | 9999.5 | 10002.26 | +2.76 bps | -0.31 bps | 100% | 16 |
| 19 | VWAP | 9999.5 | 10001.71 | +2.21 bps | -0.50 bps | 100% | 12 |
| 20 | TWAP | 9996.5 | 10004.18 | +7.68 bps | +0.18 bps | 100% | 19 |
| 20 | VWAP | 9996.5 | 10004.04 | +7.54 bps | +0.07 bps | 100% | 18 |

## Notes

- There is no real difference between the two algos here. Mean slippage is 2.82 bps for TWAP and 2.55 bps for VWAP, the spread between runs is about 3 bps, and VWAP won exactly half of them. A 0.27 bps gap is noise at 20 runs.
- That is the expected result for this setup, not a bug. Both algos use the same slice logic (rest at the touch, cross at the end), and the simulated market's price is a random walk that doesn't react to our order. VWAP's advantage in a real market comes from hiding in the busy periods so you move the price less, and this market has no price impact beyond eating the visible book.
- What decides slippage in a run is which way the market drifted. In the runs with +7 to +9 bps the mid walked up while a buy order was working. In the runs at -0.5 bps it walked down, the passive bids were all hit, and the order never had to cross.
- Against the market's own VWAP both algos are within about 0.4 bps on average, which is what a schedule-following algo should manage.
- Every run filled 100%, because the crossing order at the end of each slice is a market order and the book always had enough depth.
