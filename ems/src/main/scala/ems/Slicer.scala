package ems

/** Splits a parent quantity into child quantities. Everything is whole shares and always adds up. */
object Slicer:

  /** Equal slices. Any leftover shares go to the earliest slices, one each. */
  def twap(quantity: Long, slices: Int): Vector[Long] =
    require(slices > 0, "need at least one slice")
    require(quantity >= 0, "quantity can't be negative")
    val base = quantity / slices
    val extra = (quantity % slices).toInt
    Vector.tabulate(slices)(i => if i < extra then base + 1 else base)

  /** Slices in proportion to a volume profile, e.g. more at the open and close.
    * Rounds down, then hands the leftover shares to the slices that lost the most to rounding.
    */
  def vwap(quantity: Long, profile: Vector[Double]): Vector[Long] =
    require(profile.nonEmpty, "profile is empty")
    require(profile.forall(_ >= 0) && profile.sum > 0, "profile weights must be positive")
    require(quantity >= 0, "quantity can't be negative")
    val total = profile.sum
    val exact = profile.map(w => quantity * w / total)
    val floors = exact.map(_.toLong)
    val leftover = (quantity - floors.sum).toInt
    val byLostFraction = exact.indices.sortBy(i => -(exact(i) - floors(i)))
    val bumped = byLostFraction.take(leftover).toSet
    Vector.tabulate(profile.length)(i => if bumped(i) then floors(i) + 1 else floors(i))

  /** Stretch or shrink a profile to a different number of slices by averaging neighbours. */
  def resample(profile: Vector[Double], slices: Int): Vector[Double] =
    require(slices > 0 && profile.nonEmpty)
    Vector.tabulate(slices) { i =>
      val from = i.toDouble * profile.length / slices
      val to = (i + 1).toDouble * profile.length / slices
      (from.toInt until math.ceil(to).toInt).map { j =>
        val overlap = math.min(to, j + 1.0) - math.max(from, j.toDouble)
        profile(j) * overlap
      }.sum
    }
