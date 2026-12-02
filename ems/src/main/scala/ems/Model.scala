package ems

enum Side:
  case Buy, Sell
  def wire: String = if this == Buy then "BUY" else "SELL"

enum Algo:
  case Twap, Vwap

/** The big order a trader hands to the EMS. Prices are in ticks. */
case class ParentOrder(
    id: String,
    symbol: String,
    side: Side,
    quantity: Long,
    algo: Algo,
    slices: Int,
    sliceMillis: Long,
    limitPrice: Option[Long] = None
)

enum ChildStatus:
  case Sent, Working, Filled, Cancelled, Rejected

/** One order actually sent to the engine. */
class ChildOrder(val id: String, val quantity: Long):
  var status: ChildStatus = ChildStatus.Sent
  var filled: Long = 0
  var notional: Long = 0 // sum of price * quantity over its fills
  def remaining: Long = quantity - filled

  def onFill(price: Long, qty: Long): Unit =
    filled += qty
    notional += price * qty
    if remaining == 0 then status = ChildStatus.Filled

/** Running totals for a parent order. */
class ParentState(val order: ParentOrder):
  var children: Vector[ChildOrder] = Vector.empty
  var rejects: Int = 0

  def sent: Long = children.filter(_.status != ChildStatus.Rejected).map(_.quantity).sum
  def filled: Long = children.map(_.filled).sum
  def remaining: Long = order.quantity - filled
  def fillRate: Double = if order.quantity == 0 then 0.0 else filled.toDouble / order.quantity
  def averageFillPrice: Option[Double] =
    if filled == 0 then None else Some(children.map(_.notional).sum.toDouble / filled)
