package io.github.xyifirth.focusguard.analysis

import java.nio.ByteBuffer
import kotlin.random.Random
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FrameAnalyzerTest {

  private val w = 72
  private val h = 128

  /** Smooth random texture, bigger than the frame so it can be panned (head motion). */
  private fun world(seed: Int, ww: Int = 400, wh: Int = 300): ByteArray {
    val rnd = Random(seed)
    val coarse = Array(wh / 8 + 2) { IntArray(ww / 8 + 2) { rnd.nextInt(30, 226) } }
    val out = ByteArray(ww * wh)
    for (y in 0 until wh) {
      for (x in 0 until ww) {
        val gx = x / 8f
        val gy = y / 8f
        val x0 = gx.toInt()
        val y0 = gy.toInt()
        val fx = gx - x0
        val fy = gy - y0
        val v =
            coarse[y0][x0] * (1 - fx) * (1 - fy) +
                coarse[y0][x0 + 1] * fx * (1 - fy) +
                coarse[y0 + 1][x0] * (1 - fx) * fy +
                coarse[y0 + 1][x0 + 1] * fx * fy
        out[y * ww + x] = v.toInt().toByte()
      }
    }
    return out
  }

  private fun view(world: ByteArray, ox: Int, oy: Int, ww: Int = 400): ByteArray {
    val out = ByteArray(w * h)
    for (y in 0 until h) for (x in 0 until w) out[y * w + x] = world[(oy + y) * ww + ox + x]
    return out
  }

  private fun drawSquare(img: ByteArray, cx: Int, cy: Int, r: Int, v: Int) {
    for (y in cy - r..cy + r) for (x in cx - r..cx + r) {
      if (x in 0 until w && y in 0 until h) img[y * w + x] = v.toByte()
    }
  }

  @Test
  fun staticSceneHasNoNoise() {
    val a = FrameAnalyzer(w, h)
    val wd = world(1)
    var r: FrameAnalyzer.Result? = null
    for (i in 0 until 30) r = a.process(view(wd, 100, 80), i / 15.0)
    assertEquals(0f, r!!.noise, 1e-4f)
    assertFalse(r.inNoiseEvent)
  }

  @Test
  fun headPanIsMeasuredAndNotCountedAsNoise() {
    val a = FrameAnalyzer(w, h)
    val wd = world(2)
    a.process(view(wd, 100, 80), 0.0)
    val r = a.process(view(wd, 103, 79), 1 / 15.0)
    // Content moved left by 3 and down by 1 relative to the frame.
    assertEquals(-3, r.shiftX)
    assertEquals(1, r.shiftY)
    assertTrue(r.headMoving)
    assertEquals(0f, r.rawNoise, 1e-6f)
  }

  @Test
  fun smallHeadDriftIsCompensated() {
    val a = FrameAnalyzer(w, h)
    val wd = world(3)
    a.process(view(wd, 100, 80), 0.0)
    val r = a.process(view(wd, 101, 80), 1 / 15.0)
    assertEquals(-1, r.shiftX)
    assertFalse(r.headMoving)
    assertTrue("residual after compensation: ${r.rawNoise}", r.rawNoise < 0.005f)
  }

  @Test
  fun movementInPeripheryStartsAnEventOnTheRightSide() {
    val a = FrameAnalyzer(w, h)
    val wd = world(4)
    var started = false
    var last: FrameAnalyzer.Result? = null
    for (i in 0 until 30) {
      val f = view(wd, 100, 80)
      // Someone walking past on the right edge, outside the task zone.
      drawSquare(f, 62, 20 + (i * 3) % 90, 6, if (i % 2 == 0) 250 else 5)
      last = a.process(f, i / 15.0)
      started = started || last.noiseEventStarted
    }
    assertTrue("noise ${last!!.noise}", last.noise > 0.03f)
    assertTrue(started)
    assertTrue(last.inNoiseEvent)
    assertEquals(FrameAnalyzer.Side.RIGHT, last.noiseSide)
  }

  @Test
  fun movementInsideTaskZoneIsIgnored() {
    val a = FrameAnalyzer(w, h)
    val wd = world(5)
    var last: FrameAnalyzer.Result? = null
    for (i in 0 until 30) {
      val f = view(wd, 100, 80)
      // Hands typing in the middle of the view.
      drawSquare(f, w / 2 + (i % 3) * 2, h / 2, 5, if (i % 2 == 0) 240 else 10)
      last = a.process(f, i / 15.0)
    }
    assertTrue("noise ${last!!.noise}", last.noise < 0.005f)
    assertFalse(last.inNoiseEvent)
  }

  @Test
  fun lookingAwayIsDetectedAndReturningClearsIt() {
    val a = FrameAnalyzer(w, h)
    val wd = world(6)
    var t = 0.0
    var r: FrameAnalyzer.Result? = null
    // Still on the task long enough to auto-capture the task view.
    repeat(40) {
      r = a.process(view(wd, 100, 80), t)
      t += 1 / 15.0
    }
    assertTrue(r!!.calibrated)
    assertTrue("similarity ${r!!.taskSimilarity}", r!!.taskSimilarity > 0.9f)
    // Turn the head far to the side and stay there.
    var started = false
    repeat(60) {
      r = a.process(view(wd, 260, 120), t)
      started = started || r!!.offTaskStarted
      t += 1 / 15.0
    }
    assertTrue(started)
    assertTrue(r!!.offTask)
    assertTrue(r!!.offTaskSec > 1.5)
    // Come back with a small offset.
    repeat(40) {
      r = a.process(view(wd, 104, 82), t)
      t += 1 / 15.0
    }
    assertFalse(r!!.offTask)
  }

  @Test
  fun lumaThumbnailReadsPaddedYuv() {
    val fw = 360
    val fh = 640
    val stride = 384
    val buf = ByteBuffer.allocate(stride * fh * 3 / 2)
    for (y in 0 until fh) for (x in 0 until fw) buf.put(y * stride + x, (if (x < fw / 2) 40 else 200).toByte())
    assertEquals(stride, Luma.inferStride(buf.remaining(), fw, fh))
    val out = ByteArray(w * h)
    assertTrue(Luma.thumbnail(buf, fw, fh, w, h, out))
    assertEquals(40, out[0].toInt() and 0xFF)
    assertEquals(200, out[w - 1].toInt() and 0xFF)
    assertEquals(0, buf.position())
  }
}
