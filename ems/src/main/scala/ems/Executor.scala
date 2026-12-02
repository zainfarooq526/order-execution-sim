package ems

/** Works one parent order: for each slice, rest a limit order at the touch, and if it hasn't
  * filled by the end of the slice, cancel it and cross the spread for what's left.
  */
class Executor(conn: Connection, clock: Clock = SystemClock, log: String => Unit = _ => ()):
  private var top: Option[BookTop] = None
  private var live = Map.empty[String, ChildOrder]

  def run(order: ParentOrder, profile: Vector[Double] = Vector.empty): ParentState =
    val state = new ParentState(order)
    val quantities = order.algo match
      case Algo.Twap => Slicer.twap(order.quantity, order.slices)
      case Algo.Vwap => Slicer.vwap(order.quantity, Slicer.resample(profile, order.slices))

    val start = clock.nowMillis
    waitForTop(order.symbol, start + order.sliceMillis)
    for (qty, i) <- quantities.zipWithIndex if qty > 0 do
      val sliceEnd = start + (i + 1) * order.sliceMillis
      runSlice(state, s"${order.id}.s$i", qty, sliceEnd)
    state

  private def runSlice(state: ParentState, childId: String, qty: Long, sliceEnd: Long): Unit =
    val order = state.order
    // 1. passive: join the queue on our own side of the book
    passivePrice(order) match
      case Some(price) =>
        val child = submit(state, childId, qty, Messages.newLimit(childId, order.symbol, order.side, price, qty))
        pumpUntil(sliceEnd, stopWhen = () => child.status != ChildStatus.Working)
        if child.status == ChildStatus.Working then cancel(child)
      case None =>
        log(s"$childId: no price on our side yet, skipping the passive order")
        pumpUntil(sliceEnd, stopWhen = () => false)

    // 2. aggressive: whatever this slice still owes, take from the other side
    val shortfall = qty - state.children.filter(_.id.startsWith(childId)).map(_.filled).sum
    if shortfall > 0 then
      val crossId = childId + "x"
      val message = order.limitPrice match
        case Some(limit) => Messages.newLimit(crossId, order.symbol, order.side, limit, shortfall)
        case None        => Messages.newMarket(crossId, order.symbol, order.side, shortfall)
      val cross = submit(state, crossId, shortfall, message)
      // a marketable limit order can leave a remainder resting. Don't leave it there.
      if cross.status == ChildStatus.Working then cancel(cross)

  /** Send a new order and wait for the engine to answer, including the fills it announced. */
  private def submit(state: ParentState, id: String, qty: Long, message: String): ChildOrder =
    val child = new ChildOrder(id, qty)
    state.children :+= child
    live += id -> child
    conn.send(message)
    var expectedFills = -1L
    val deadline = clock.nowMillis + 2000
    while child.status == ChildStatus.Sent && clock.nowMillis < deadline do
      next(deadline) match
        case Some(Ack(`id`, resting, filledNow)) =>
          expectedFills = filledNow
          child.status = if resting > 0 then ChildStatus.Working else ChildStatus.Cancelled
        case Some(Reject(`id`, reason)) =>
          log(s"$id rejected: $reason")
          child.status = ChildStatus.Rejected
          state.rejects += 1
        case _ => ()
    // the ACK comes before its FILL lines, so read until we have seen them all
    while child.filled < expectedFills && clock.nowMillis < deadline do next(deadline)
    if child.remaining == 0 then child.status = ChildStatus.Filled
    if child.status != ChildStatus.Working then live -= id
    child

  private def cancel(child: ChildOrder): Unit =
    conn.send(Messages.cancel(child.id))
    val deadline = clock.nowMillis + 2000
    var answered = false
    while !answered && clock.nowMillis < deadline do
      next(deadline) match
        case Some(Ack(id, _, _)) if id == child.id =>
          answered = true
          if child.status == ChildStatus.Working then child.status = ChildStatus.Cancelled
        case Some(Reject(id, _)) if id == child.id =>
          // "unknown order": it filled completely while our cancel was on the wire
          answered = true
        case _ => ()
    live -= child.id

  private def pumpUntil(deadline: Long, stopWhen: () => Boolean): Unit =
    while !stopWhen() && clock.nowMillis < deadline do next(deadline)

  private def waitForTop(symbol: String, deadline: Long): Unit =
    while top.forall(_.symbol != symbol) && clock.nowMillis < deadline do next(deadline)

  /** Read one message and apply fills and book updates. Returns it so callers can react to ACK/REJECT. */
  private def next(deadline: Long): Option[EngineMsg] =
    val wait = math.max(1, math.min(50, deadline - clock.nowMillis))
    conn.receive(wait).flatMap(Messages.parse).map { msg =>
      msg match
        case Fill(id, price, qty, _) => live.get(id).foreach(_.onFill(price, qty))
        case t: BookTop              => top = Some(t)
        case _                       => ()
      msg
    }

  /** Best price on our own side, never worse than the parent's limit. */
  private def passivePrice(order: ParentOrder): Option[Long] =
    val touch = top.filter(_.symbol == order.symbol).map(t => if order.side == Side.Buy then t.bid else t.ask)
    touch.filter(_ > 0).map { price =>
      order.limitPrice match
        case Some(limit) if order.side == Side.Buy  => math.min(price, limit)
        case Some(limit) if order.side == Side.Sell => math.max(price, limit)
        case _                                      => price
    }
