package ems

import scala.collection.mutable

/** Stands in for the engine. Time only moves when the executor waits and nothing is queued,
  * so a 10-slice order runs in microseconds and the tests are deterministic.
  */
class FakeEngine(respond: (FakeEngine, ujson.Value) => Unit) extends Connection with Clock:
  private val outbox = mutable.Queue.empty[String]
  val received = mutable.Buffer.empty[ujson.Value]
  private var time = 0L

  def nowMillis: Long = time
  def send(line: String): Unit =
    val msg = ujson.read(line)
    received += msg
    respond(this, msg)
  def receive(timeoutMillis: Long): Option[String] =
    if outbox.nonEmpty then Some(outbox.dequeue())
    else
      time += timeoutMillis
      None

  def ack(id: String, resting: Long, filled: Long = 0): Unit =
    outbox += s"""{"type":"ACK","id":"$id","resting_qty":$resting,"filled_qty":$filled}"""
  def fill(id: String, price: Long, qty: Long, remaining: Long): Unit =
    outbox += s"""{"type":"FILL","id":"$id","price":$price,"qty":$qty,"remaining":$remaining}"""
  def reject(id: String, reason: String): Unit =
    outbox += s"""{"type":"REJECT","id":"$id","reason":"$reason"}"""
  def top(bid: Long, ask: Long): Unit =
    outbox += s"""{"type":"BOOK_TOP","symbol":"ACME","bid":$bid,"bid_qty":500,"ask":$ask,"ask_qty":500}"""

  def sent(kind: String): Seq[ujson.Value] = received.filter(_("type").str == kind).toSeq
  def newOrders: Seq[ujson.Value] = sent("NEW")

class ExecutorSuite extends munit.FunSuite:

  def parent(qty: Long = 300, slices: Int = 3, algo: Algo = Algo.Twap, limit: Option[Long] = None) =
    ParentOrder("P1", "ACME", Side.Buy, qty, algo, slices, sliceMillis = 100, limitPrice = limit)

  def run(order: ParentOrder, profile: Vector[Double] = Vector.empty)(
      respond: (FakeEngine, ujson.Value) => Unit
  ): (ParentState, FakeEngine) =
    val engine = new FakeEngine(respond)
    engine.top(bid = 10000, ask = 10002)
    (new Executor(engine, engine).run(order, profile), engine)

  def id(msg: ujson.Value) = msg("id").str
  def qty(msg: ujson.Value) = msg("qty").num.toLong

  test("passive order that fills completely needs no crossing order") {
    val (state, engine) = run(parent()) { (e, msg) =>
      if msg("type").str == "NEW" then
        e.ack(id(msg), resting = qty(msg))
        e.fill(id(msg), 10000, qty(msg), 0)
    }
    assertEquals(state.filled, 300L)
    assertEquals(state.remaining, 0L)
    assertEquals(engine.newOrders.map(id), Seq("P1.s0", "P1.s1", "P1.s2"))
    assert(engine.newOrders.forall(m => m("order_type").str == "LIMIT" && m("price").num == 10000))
    assertEquals(engine.sent("CANCEL").size, 0)
    assertEquals(state.averageFillPrice, Some(10000.0))
  }

  test("unfilled passive order is cancelled and the slice crosses the spread") {
    val (state, engine) = run(parent(qty = 100, slices = 1)) { (e, msg) =>
      (msg("type").str, msg.obj.get("order_type").map(_.str)) match
        case ("NEW", Some("LIMIT")) => e.ack(id(msg), resting = qty(msg))
        case ("CANCEL", _)          => e.ack(id(msg), resting = 0)
        case ("NEW", Some("MARKET")) =>
          e.ack(id(msg), resting = 0, filled = qty(msg))
          e.fill(id(msg), 10002, qty(msg), 0)
        case _ => ()
    }
    assertEquals(engine.received.map(_("type").str).toSeq, Seq("NEW", "CANCEL", "NEW"))
    assertEquals(id(engine.newOrders(1)), "P1.s0x")
    assertEquals(state.filled, 100L)
    assertEquals(state.averageFillPrice, Some(10002.0))
    assertEquals(state.children.map(_.status), Vector(ChildStatus.Cancelled, ChildStatus.Filled))
  }

  test("partial passive fill: only the shortfall is crossed") {
    val (state, engine) = run(parent(qty = 100, slices = 1)) { (e, msg) =>
      (msg("type").str, msg.obj.get("order_type").map(_.str)) match
        case ("NEW", Some("LIMIT")) =>
          e.ack(id(msg), resting = 100)
          e.fill(id(msg), 10000, 40, 60)
        case ("CANCEL", _) => e.ack(id(msg), resting = 0)
        case ("NEW", Some("MARKET")) =>
          e.ack(id(msg), resting = 0, filled = 60)
          e.fill(id(msg), 10002, 60, 0)
        case _ => ()
    }
    assertEquals(qty(engine.newOrders(1)), 60L)
    assertEquals(state.filled, 100L)
    // 40 at 10000 and 60 at 10002
    assertEqualsDouble(state.averageFillPrice.get, 10001.2, 1e-9)
    assertEquals(state.fillRate, 1.0)
  }

  test("a fill that lands while the cancel is on the wire is still counted") {
    val (state, engine) = run(parent(qty = 100, slices = 1)) { (e, msg) =>
      msg("type").str match
        case "NEW" => e.ack(id(msg), resting = 100)
        case "CANCEL" =>
          e.fill(id(msg), 10000, 100, 0)
          e.reject(id(msg), "unknown order")
        case _ => ()
    }
    assertEquals(state.filled, 100L)
    assertEquals(engine.newOrders.size, 1) // no crossing order needed
    assertEquals(state.rejects, 0) // a rejected cancel is not a rejected order
  }

  test("rejected child is counted and the slice still tries to cross") {
    val (state, engine) = run(parent(qty = 100, slices = 1)) { (e, msg) =>
      (msg("type").str, msg.obj.get("order_type").map(_.str)) match
        case ("NEW", Some("LIMIT")) => e.reject(id(msg), "price must be positive")
        case ("NEW", Some("MARKET")) =>
          e.ack(id(msg), resting = 0, filled = 100)
          e.fill(id(msg), 10002, 100, 0)
        case _ => ()
    }
    assertEquals(state.rejects, 1)
    assertEquals(state.children.head.status, ChildStatus.Rejected)
    assertEquals(state.filled, 100L)
    assertEquals(state.sent, 100L) // the rejected child doesn't count as sent
    assertEquals(engine.sent("CANCEL").size, 0)
  }

  test("market order into an empty book leaves the quantity unfilled") {
    val (state, _) = run(parent(qty = 100, slices = 1)) { (e, msg) =>
      (msg("type").str, msg.obj.get("order_type").map(_.str)) match
        case ("NEW", Some("LIMIT"))  => e.ack(id(msg), resting = 100)
        case ("CANCEL", _)           => e.ack(id(msg), resting = 0)
        case ("NEW", Some("MARKET")) => e.ack(id(msg), resting = 0, filled = 0)
        case _                       => ()
    }
    assertEquals(state.filled, 0L)
    assertEquals(state.remaining, 100L)
    assertEquals(state.fillRate, 0.0)
    assertEquals(state.averageFillPrice, None)
  }

  test("with a limit price the crossing order is a limit order and its leftover is cancelled") {
    val (state, engine) = run(parent(qty = 100, slices = 1, limit = Some(10001))) { (e, msg) =>
      msg("type").str match
        case "NEW" if id(msg).endsWith("x") =>
          e.ack(id(msg), resting = 70, filled = 30)
          e.fill(id(msg), 10001, 30, 70)
        case "NEW"    => e.ack(id(msg), resting = 100)
        case "CANCEL" => e.ack(id(msg), resting = 0)
        case _        => ()
    }
    val cross = engine.newOrders(1)
    assertEquals(cross("order_type").str, "LIMIT")
    assertEquals(cross("price").num.toLong, 10001L)
    assertEquals(engine.sent("CANCEL").map(id), Seq("P1.s0", "P1.s0x"))
    assertEquals(state.filled, 30L)
    assertEquals(state.remaining, 70L)
  }

  test("passive price never goes above a buy limit") {
    val (_, engine) = run(parent(qty = 100, slices = 1, limit = Some(9990))) { (e, msg) =>
      if msg("type").str == "NEW" then
        e.ack(id(msg), resting = 0, filled = 100)
        e.fill(id(msg), 9990, 100, 0)
    }
    assertEquals(engine.newOrders.head("price").num.toLong, 9990L)
  }

  test("sell orders rest at the ask") {
    val order = parent(qty = 100, slices = 1).copy(side = Side.Sell)
    val (_, engine) = run(order) { (e, msg) =>
      if msg("type").str == "NEW" then
        e.ack(id(msg), resting = 0, filled = 100)
        e.fill(id(msg), 10002, 100, 0)
    }
    assertEquals(engine.newOrders.head("side").str, "SELL")
    assertEquals(engine.newOrders.head("price").num.toLong, 10002L)
  }

  test("vwap sends child sizes that follow the profile") {
    val (state, engine) = run(parent(qty = 1000, slices = 4, algo = Algo.Vwap), Vector(0.4, 0.1, 0.1, 0.4)) { (e, msg) =>
      if msg("type").str == "NEW" then
        e.ack(id(msg), resting = 0, filled = qty(msg))
        e.fill(id(msg), 10000, qty(msg), 0)
    }
    assertEquals(engine.newOrders.map(qty), Seq(400L, 100L, 100L, 400L))
    assertEquals(state.filled, 1000L)
  }

  test("each slice waits for its time window before the next one starts") {
    val (_, engine) = run(parent(qty = 300, slices = 3)) { (e, msg) =>
      (msg("type").str, msg.obj.get("order_type").map(_.str)) match
        case ("NEW", Some("LIMIT")) => e.ack(id(msg), resting = qty(msg))
        case ("CANCEL", _)          => e.ack(id(msg), resting = 0)
        case ("NEW", Some("MARKET")) =>
          e.ack(id(msg), resting = 0, filled = qty(msg))
          e.fill(id(msg), 10002, qty(msg), 0)
        case _ => ()
    }
    // 3 slices of 100 ms each, nothing filled passively, so the whole schedule is used
    assert(engine.nowMillis >= 300, s"finished at ${engine.nowMillis} ms")
    assert(engine.nowMillis < 400)
  }

  test("garbage and unrelated messages from the engine are ignored") {
    assertEquals(Messages.parse("not json"), None)
    assertEquals(Messages.parse("""{"type":"HELLO"}"""), None)
    assertEquals(Messages.parse("""{"type":"FILL","id":"a","price":5,"qty":2,"remaining":0}"""), Some(Fill("a", 5, 2, 0)))
  }
