package ems

/** What the engine sends back. See docs/protocol.md. */
sealed trait EngineMsg
case class Ack(id: String, restingQty: Long, filledQty: Long) extends EngineMsg
case class Reject(id: String, reason: String) extends EngineMsg
case class Fill(id: String, price: Long, qty: Long, remaining: Long) extends EngineMsg
case class BookTop(symbol: String, bid: Long, bidQty: Long, ask: Long, askQty: Long) extends EngineMsg

object Messages:
  def parse(line: String): Option[EngineMsg] =
    try
      val j = ujson.read(line)
      j("type").str match
        case "ACK"    => Some(Ack(j("id").str, j("resting_qty").num.toLong, j("filled_qty").num.toLong))
        case "REJECT" => Some(Reject(j("id").str, j("reason").str))
        case "FILL"   => Some(Fill(j("id").str, j("price").num.toLong, j("qty").num.toLong, j("remaining").num.toLong))
        case "BOOK_TOP" =>
          Some(BookTop(j("symbol").str, j("bid").num.toLong, j("bid_qty").num.toLong, j("ask").num.toLong,
            j("ask_qty").num.toLong))
        case _ => None
    catch case _: Exception => None

  def newLimit(id: String, symbol: String, side: Side, price: Long, qty: Long): String =
    ujson.Obj("type" -> "NEW", "id" -> id, "symbol" -> symbol, "side" -> side.wire, "order_type" -> "LIMIT",
      "price" -> ujson.Num(price.toDouble), "qty" -> ujson.Num(qty.toDouble)).render()

  def newMarket(id: String, symbol: String, side: Side, qty: Long): String =
    ujson.Obj("type" -> "NEW", "id" -> id, "symbol" -> symbol, "side" -> side.wire, "order_type" -> "MARKET",
      "qty" -> ujson.Num(qty.toDouble)).render()

  def cancel(id: String): String = ujson.Obj("type" -> "CANCEL", "id" -> id).render()
