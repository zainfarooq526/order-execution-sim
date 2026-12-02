# Wire protocol

TCP, one JSON object per line (newline-delimited JSON). Prices are whole numbers of ticks. Quantities are whole shares.

Real trading systems use FIX for this. I used JSON lines because the point of the project is the matching logic and the execution algos, and a hand-rolled FIX parser would have been most of the code without teaching me much about either. The message set below maps onto FIX directly: `NEW` is NewOrderSingle (35=D), `CANCEL` is OrderCancelRequest (35=F), `AMEND` is OrderCancelReplaceRequest (35=G), and `ACK` / `REJECT` / `FILL` are all ExecutionReports (35=8) with different ExecType values.

## Client to engine

### NEW

```json
{"type": "NEW", "id": "TWAP.s0", "symbol": "ACME", "side": "BUY", "order_type": "LIMIT", "price": 10000, "qty": 500}
{"type": "NEW", "id": "TWAP.s0x", "symbol": "ACME", "side": "BUY", "order_type": "MARKET", "qty": 120}
```

- `id` is chosen by the client and must be unique among live orders. It can be reused once the order is gone.
- `side` is `BUY` or `SELL`. `order_type` is `LIMIT` (default) or `MARKET`.
- A limit order trades against anything it crosses and the rest sits on the book.
- A market order trades against whatever is there. Anything it can't fill is dropped. It never rests.

### CANCEL

```json
{"type": "CANCEL", "id": "TWAP.s0"}
```

Only the connection that sent an order can cancel or amend it.

### AMEND

```json
{"type": "AMEND", "id": "TWAP.s0", "price": 10001, "qty": 300}
```

- Lower quantity at the same price: the order keeps its place in the queue.
- New price, or higher quantity: the order goes to the back of the queue at that price. A new price that crosses the book trades.

## Engine to client

### ACK

```json
{"type": "ACK", "id": "TWAP.s0", "resting_qty": 380, "filled_qty": 120}
```

Sent to the sender for every accepted NEW, CANCEL and AMEND. `filled_qty` is how much traded immediately, and that many shares of `FILL` messages follow straight after. `resting_qty` is what is left on the book. A market order always has `resting_qty` 0.

### REJECT

```json
{"type": "REJECT", "id": "TWAP.s0", "reason": "unknown order"}
```

Reasons: `not valid JSON`, `missing id`, `unknown type`, `missing symbol`, `side must be BUY or SELL`, `order_type must be LIMIT or MARKET`, `duplicate id`, `qty must be positive`, `price must be positive`, `price and qty must be positive`, `unknown order`, `not your order`, `bad field type`.

A `CANCEL` for an order that has already filled gets `unknown order`. That is normal when a fill and a cancel cross on the wire.

### FILL

```json
{"type": "FILL", "id": "TWAP.s0", "symbol": "ACME", "price": 10000, "qty": 120, "remaining": 380}
```

One per trade, sent to the owner of each side. The price is always the resting order's price. `remaining` is what is left of that order after this trade.

### BOOK_TOP

```json
{"type": "BOOK_TOP", "symbol": "ACME", "bid": 9999, "bid_qty": 640, "ask": 10001, "ask_qty": 210}
```

Sent to every connection whenever the best bid or ask (price or size) changes. A side with no orders is `0`.

## Event log

Every event is appended to a CSV (default `logs/events.csv`, set with `--log`):

```
ts_ns,event,client,order_id,symbol,side,order_type,price,qty,remaining,bid,ask,note
```

`event` is `NEW`, `ACK`, `REJECT`, `CANCEL`, `AMEND`, `FILL` or `BOOK_TOP`. Each trade is written as two `FILL` rows, one per side, with `note` set to `taker` or `maker`. `client` is `c1`, `c2`, ... in connection order.

## Not handled

- No self-trade prevention: a client can trade with its own resting order.
- No authentication, sessions or sequence numbers, so no replay after a disconnect.
- When a client disconnects its resting orders stay on the book.
