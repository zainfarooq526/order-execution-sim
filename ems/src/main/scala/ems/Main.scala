package ems

import scala.io.Source

/** Runs one parent order against a running engine and prints a one-line JSON summary.
  *
  * sbt "run --algo twap --side buy --qty 5000 --slices 10 --slice-ms 300"
  */
object Main:
  def main(args: Array[String]): Unit =
    val opts = args.grouped(2).collect { case Array(key, value) => key.stripPrefix("--") -> value }.toMap
    val algo = if opts.getOrElse("algo", "twap").toLowerCase == "vwap" then Algo.Vwap else Algo.Twap
    val order = ParentOrder(
      id = opts.getOrElse("id", algo.toString.toUpperCase + "-1"),
      symbol = opts.getOrElse("symbol", "ACME"),
      side = if opts.getOrElse("side", "buy").toLowerCase == "sell" then Side.Sell else Side.Buy,
      quantity = opts.getOrElse("qty", "5000").toLong,
      algo = algo,
      slices = opts.getOrElse("slices", "10").toInt,
      sliceMillis = opts.getOrElse("slice-ms", "300").toLong,
      limitPrice = opts.get("limit").map(_.toLong)
    )
    val profile = loadProfile(opts.getOrElse("profile", "../config/volume_profile.json"))

    val conn = new SocketConnection(opts.getOrElse("host", "127.0.0.1"), opts.getOrElse("port", "9001").toInt)
    val state =
      try new Executor(conn, log = line => System.err.println(line)).run(order, profile)
      finally conn.close()

    println(ujson.Obj(
      "parent_id" -> order.id,
      "algo" -> order.algo.toString.toUpperCase,
      "side" -> order.side.wire,
      "quantity" -> ujson.Num(order.quantity.toDouble),
      "filled" -> ujson.Num(state.filled.toDouble),
      "remaining" -> ujson.Num(state.remaining.toDouble),
      "avg_fill_price" -> state.averageFillPrice.map(ujson.Num(_)).getOrElse(ujson.Null),
      "child_orders" -> state.children.size,
      "rejects" -> state.rejects
    ).render())

  private def loadProfile(path: String): Vector[Double] =
    val source = Source.fromFile(path)
    try ujson.read(source.mkString)("weights").arr.map(_.num).toVector
    finally source.close()
