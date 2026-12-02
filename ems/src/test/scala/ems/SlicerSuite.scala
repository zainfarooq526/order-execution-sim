package ems

class SlicerSuite extends munit.FunSuite:

  test("twap splits evenly") {
    assertEquals(Slicer.twap(1000, 10), Vector.fill(10)(100L))
  }

  test("twap gives leftover shares to the first slices") {
    assertEquals(Slicer.twap(1003, 10), Vector(101L, 101L, 101L, 100L, 100L, 100L, 100L, 100L, 100L, 100L))
  }

  test("twap always adds up to the parent quantity") {
    for qty <- Seq(0L, 1L, 7L, 999L, 50000L); n <- Seq(1, 3, 10, 13) do
      assertEquals(Slicer.twap(qty, n).sum, qty, s"qty=$qty slices=$n")
  }

  test("twap with more slices than shares leaves some slices empty") {
    assertEquals(Slicer.twap(3, 5), Vector(1L, 1L, 1L, 0L, 0L))
  }

  test("twap rejects zero slices") {
    intercept[IllegalArgumentException](Slicer.twap(100, 0))
  }

  test("vwap follows the profile") {
    assertEquals(Slicer.vwap(1000, Vector(0.5, 0.3, 0.2)), Vector(500L, 300L, 200L))
  }

  test("vwap works with weights that don't sum to 1") {
    assertEquals(Slicer.vwap(100, Vector(2.0, 1.0, 1.0)), Vector(50L, 25L, 25L))
  }

  test("vwap hands rounding leftovers to the slices that lost the most") {
    // exact shares are 3.33, 3.33, 3.33 -> floors are 3, 3, 3 and one share is left over
    val slices = Slicer.vwap(10, Vector(1.0, 1.0, 1.0))
    assertEquals(slices.sum, 10L)
    assertEquals(slices.sorted, Vector(3L, 3L, 4L))
    // exact shares are 0.7, 0.2, 0.1 of 7 = 4.9, 1.4, 0.7 -> floors 4, 1, 0, two left: to 4.9 and 0.7
    assertEquals(Slicer.vwap(7, Vector(0.7, 0.2, 0.1)), Vector(5L, 1L, 1L))
  }

  test("vwap always adds up to the parent quantity") {
    val profile = Vector(0.18, 0.12, 0.09, 0.07, 0.05, 0.05, 0.07, 0.09, 0.12, 0.16)
    for qty <- Seq(0L, 1L, 9L, 5000L, 12345L) do assertEquals(Slicer.vwap(qty, profile).sum, qty)
  }

  test("vwap with a U-shaped profile trades more at the ends than in the middle") {
    val slices = Slicer.vwap(10000, Vector(0.18, 0.12, 0.09, 0.07, 0.05, 0.05, 0.07, 0.09, 0.12, 0.16))
    assert(slices.head > slices(4) * 3)
    assert(slices.last > slices(5) * 3)
  }

  test("vwap rejects an empty or all-zero profile") {
    intercept[IllegalArgumentException](Slicer.vwap(100, Vector.empty))
    intercept[IllegalArgumentException](Slicer.vwap(100, Vector(0.0, 0.0)))
  }

  test("resample to the same length changes nothing") {
    val profile = Vector(0.5, 0.3, 0.2)
    assertEquals(Slicer.resample(profile, 3), profile)
  }

  test("resample to half the length merges neighbours and keeps the total") {
    val merged = Slicer.resample(Vector(0.4, 0.2, 0.1, 0.3), 2)
    assertEqualsDouble(merged(0), 0.6, 1e-9)
    assertEqualsDouble(merged(1), 0.4, 1e-9)
  }

  test("resample to more slices keeps the total") {
    assertEqualsDouble(Slicer.resample(Vector(0.6, 0.4), 5).sum, 1.0, 1e-9)
  }
