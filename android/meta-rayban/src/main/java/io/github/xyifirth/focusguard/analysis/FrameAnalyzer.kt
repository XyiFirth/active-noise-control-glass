package io.github.xyifirth.focusguard.analysis

import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

/**
 * Finds visual noise in the wearer's view: things that move around the task while the head is
 * still. Works on small grayscale thumbnails (see [Luma]) so it runs on the phone at stream rate.
 *
 * Per frame:
 * 1. Global shift between this frame and the last one (head motion), by SAD block matching.
 * 2. Residual motion after removing that shift, with an edge-aware threshold and a speckle filter.
 * 3. Visual noise = share of moving pixels outside the task zone (a centered ellipse). Smoothed
 *    with a fast attack and a slow release, then turned into discrete noise events with hysteresis.
 * 4. On-task check: normalized cross-correlation between the current view and a reference view of
 *    the task, searched over small offsets. Sustained low similarity = the wearer looked away.
 *
 * Not thread-safe. Feed frames from one thread.
 */
class FrameAnalyzer(val w: Int, val h: Int, config: Config = Config()) {

  data class Config(
      /** Task zone radii as a fraction of frame width / height. */
      val zoneRx: Float = 0.30f,
      val zoneRy: Float = 0.26f,
      /** Search range for head motion between frames, in thumbnail pixels. */
      val searchRadius: Int = 6,
      /** Per-pixel change (0..255) that counts as motion on a flat surface. */
      val diffThreshold: Int = 16,
      /** Extra threshold per unit of local gradient, to ignore sub-pixel edge shimmer. */
      val edgeFactor: Float = 0.6f,
      /** A shift this large (thumbnail px per frame) means the head is moving. */
      val headShiftPx: Int = 2,
      /** Smoothed peripheral motion share that starts a noise event. */
      val eventLevel: Float = 0.03f,
      val eventHoldSec: Double = 0.6,
      val eventReleaseSec: Double = 1.2,
      val attackSec: Double = 0.25,
      val releaseSec: Double = 1.6,
      /** Similarity to the task view above which the wearer is back on task. */
      val onTaskSimilarity: Float = 0.55f,
      /** Similarity below which (held) the wearer counts as looking away. */
      val offTaskSimilarity: Float = 0.40f,
      val offTaskHoldSec: Double = 2.0,
      val onTaskHoldSec: Double = 1.0,
      /** Head still this long with no task view yet: take the current view as the task. */
      val autoCalibrateSec: Double = 1.5,
  )

  enum class Side {
    LEFT,
    RIGHT,
    ABOVE,
    BELOW,
  }

  class Result(
      val shiftX: Int,
      val shiftY: Int,
      val headMoving: Boolean,
      /** Share of peripheral pixels moving in this frame, 0..1 (0 while the head moves). */
      val rawNoise: Float,
      /** Smoothed visual noise level, 0..1. */
      val noise: Float,
      val inNoiseEvent: Boolean,
      /** True only on the frame a noise event begins. */
      val noiseEventStarted: Boolean,
      val noiseSide: Side?,
      val calibrated: Boolean,
      /** True only on the frame the task view was captured. */
      val justCalibrated: Boolean,
      /** Similarity of the view to the task view, -1..1, or NaN before calibration. */
      val taskSimilarity: Float,
      val offTask: Boolean,
      /** True only on the frame an off-task episode begins. */
      val offTaskStarted: Boolean,
      /** Length of the current off-task episode in seconds (0 when on task). */
      val offTaskSec: Double,
  )

  var config: Config = config
    set(value) {
      field = value
      buildZone()
    }

  /** 1 where residual motion was found in the last frame (thumbnail resolution). */
  val motionMask = ByteArray(w * h)

  /** 1 inside the task zone. */
  val zoneMask = BooleanArray(w * h)

  private val hw = w / 2
  private val hh = h / 2
  private var prev: ByteArray? = null
  private val raw = ByteArray(w * h)
  private val half = ByteArray(hw * hh)

  private var lastT = Double.NaN
  private var noise = 0f
  private var inEvent = false
  private var aboveSince = -1.0
  private var belowSince = -1.0

  private var ref: FloatArray? = null
  private var refNorm = 0f
  private var refFlat = false
  private var refRaw: ByteArray? = null
  private var stillSince = -1.0

  private var offTask = false
  private var lowSince = -1.0
  private var highSince = -1.0
  private var offStart = -1.0

  // Reference patch geometry in the half-resolution image.
  private val pw = max(4, (hw * 0.6f).toInt())
  private val ph = max(4, (hh * 0.6f).toInt())
  private val px0 = (hw - pw) / 2
  private val py0 = (hh - ph) / 2
  private val taskSearch = max(2, (hw * 0.22f).toInt())

  init {
    require(w >= 16 && h >= 16) { "thumbnail too small" }
    buildZone()
  }

  private fun buildZone() {
    val rx = config.zoneRx * w
    val ry = config.zoneRy * h
    for (y in 0 until h) {
      for (x in 0 until w) {
        val dx = (x + 0.5f - w / 2f) / rx
        val dy = (y + 0.5f - h / 2f) / ry
        zoneMask[y * w + x] = dx * dx + dy * dy <= 1f
      }
    }
  }

  val isCalibrated: Boolean
    get() = ref != null

  /** Forget the task view; the next still moment becomes the new one. */
  fun clearTask() {
    ref = null
    refRaw = null
    stillSince = -1.0
    offTask = false
    lowSince = -1.0
    highSince = -1.0
    offStart = -1.0
  }

  /** Use the most recent frame as the task view. Returns false before the first frame. */
  fun calibrateNow(): Boolean {
    if (prev == null) return false
    setReference(half)
    return true
  }

  fun reset() {
    prev = null
    lastT = Double.NaN
    noise = 0f
    inEvent = false
    aboveSince = -1.0
    belowSince = -1.0
    clearTask()
    motionMask.fill(0)
  }

  fun process(lum: ByteArray, tSec: Double): Result {
    require(lum.size >= w * h)
    val dt = if (lastT.isNaN()) 0.0 else (tSec - lastT).coerceIn(0.0, 0.5)
    lastT = tSec

    downsampleHalf(lum)
    val p = prev
    var sx = 0
    var sy = 0
    var rawNoise = 0f
    var side: Side? = null
    var headMoving = false

    if (p != null) {
      val shift = estimateShift(lum, p)
      sx = shift shr 16
      sy = (shift shl 16) shr 16
      headMoving = abs(sx) >= config.headShiftPx || abs(sy) >= config.headShiftPx
      residual(lum, p, sx, sy)
      if (headMoving) {
        motionMask.fill(0)
      } else {
        var moving = 0
        var total = 0
        var cx = 0f
        var cy = 0f
        val r = config.searchRadius
        for (y in r until h - r) {
          for (x in r until w - r) {
            val i = y * w + x
            if (zoneMask[i]) continue
            total++
            if (motionMask[i].toInt() != 0) {
              moving++
              cx += x + 0.5f - w / 2f
              cy += y + 0.5f - h / 2f
            }
          }
        }
        rawNoise = if (total > 0) moving.toFloat() / total else 0f
        if (moving > 0) {
          cx /= moving * (w / 2f)
          cy /= moving * (h / 2f)
          side =
              if (abs(cx) >= abs(cy)) {
                if (cx < 0) Side.LEFT else Side.RIGHT
              } else {
                if (cy < 0) Side.ABOVE else Side.BELOW
              }
        }
      }
    }

    // Smooth: fast attack, slow release.
    if (dt > 0) {
      val tau = if (rawNoise > noise) config.attackSec else config.releaseSec
      val a = (1.0 - exp(-dt / tau)).toFloat()
      noise += (rawNoise - noise) * a
    } else if (p == null) {
      noise = 0f
    }

    // Noise events with hysteresis.
    var started = false
    if (!inEvent) {
      if (noise > config.eventLevel) {
        if (aboveSince < 0) aboveSince = tSec
        if (tSec - aboveSince >= config.eventHoldSec) {
          inEvent = true
          started = true
          belowSince = -1.0
        }
      } else {
        aboveSince = -1.0
      }
    } else {
      if (noise < config.eventLevel * 0.5f) {
        if (belowSince < 0) belowSince = tSec
        if (tSec - belowSince >= config.eventReleaseSec) {
          inEvent = false
          aboveSince = -1.0
        }
      } else {
        belowSince = -1.0
      }
    }

    // Task view: auto-capture once the head has been still for a moment.
    var justCalibrated = false
    if (ref == null && p != null) {
      if (!headMoving && abs(sx) + abs(sy) == 0) {
        if (stillSince < 0) stillSince = tSec
        if (tSec - stillSince >= config.autoCalibrateSec) {
          setReference(half)
          justCalibrated = true
        }
      } else {
        stillSince = -1.0
      }
    }

    var similarity = Float.NaN
    var offStarted = false
    if (ref != null) {
      similarity = taskSimilarity(half)
      if (!offTask) {
        if (similarity < config.offTaskSimilarity) {
          if (lowSince < 0) lowSince = tSec
          if (tSec - lowSince >= config.offTaskHoldSec) {
            offTask = true
            offStarted = true
            offStart = lowSince
            highSince = -1.0
          }
        } else {
          lowSince = -1.0
        }
      } else {
        if (similarity > config.onTaskSimilarity) {
          if (highSince < 0) highSince = tSec
          if (tSec - highSince >= config.onTaskHoldSec) {
            offTask = false
            lowSince = -1.0
            offStart = -1.0
          }
        } else {
          highSince = -1.0
        }
      }
    }

    val cur = prev ?: ByteArray(w * h).also { prev = it }
    System.arraycopy(lum, 0, cur, 0, w * h)

    return Result(
        shiftX = sx,
        shiftY = sy,
        headMoving = headMoving,
        rawNoise = rawNoise,
        noise = noise,
        inNoiseEvent = inEvent,
        noiseEventStarted = started,
        noiseSide = side,
        calibrated = ref != null,
        justCalibrated = justCalibrated,
        taskSimilarity = similarity,
        offTask = offTask,
        offTaskStarted = offStarted,
        offTaskSec = if (offTask && offStart >= 0) tSec - offStart else 0.0,
    )
  }

  /** Packs the best (dx, dy) into one Int: dx in the high 16 bits, dy in the low 16 bits. */
  private fun estimateShift(cur: ByteArray, prev: ByteArray): Int {
    val r = config.searchRadius
    var best = Float.MAX_VALUE
    var bx = 0
    var by = 0
    for (dy in -r..r) {
      for (dx in -r..r) {
        var sad = 0
        var n = 0
        var y = r
        while (y < h - r) {
          val row = y * w
          val prow = (y - dy) * w
          var x = r
          while (x < w - r) {
            sad += abs((cur[row + x].toInt() and 0xFF) - (prev[prow + x - dx].toInt() and 0xFF))
            n++
            x += 2
          }
          y += 2
        }
        // Small bias toward zero shift so flat scenes do not jitter.
        val cost = sad.toFloat() / n + 0.15f * (abs(dx) + abs(dy))
        if (cost < best) {
          best = cost
          bx = dx
          by = dy
        }
      }
    }
    return (bx shl 16) or (by and 0xFFFF)
  }

  private fun residual(cur: ByteArray, prev: ByteArray, sx: Int, sy: Int) {
    raw.fill(0)
    val r = config.searchRadius
    val thr = config.diffThreshold
    val ef = config.edgeFactor
    for (y in r until h - r) {
      for (x in r until w - r) {
        val px = x - sx
        val py = y - sy
        if (px < 1 || py < 1 || px >= w - 1 || py >= h - 1) continue
        val pi = py * w + px
        val pv = prev[pi].toInt() and 0xFF
        val gx = abs((prev[pi + 1].toInt() and 0xFF) - (prev[pi - 1].toInt() and 0xFF))
        val gy = abs((prev[pi + w].toInt() and 0xFF) - (prev[pi - w].toInt() and 0xFF))
        val g = max(gx, gy) * 0.5f
        val d = abs((cur[y * w + x].toInt() and 0xFF) - pv)
        if (d > thr + ef * g) raw[y * w + x] = 1
      }
    }
    // Keep pixels with at least two moving neighbours (drops isolated speckle).
    motionMask.fill(0)
    for (y in 1 until h - 1) {
      for (x in 1 until w - 1) {
        val i = y * w + x
        if (raw[i].toInt() == 0) continue
        var c = 0
        c += raw[i - 1] + raw[i + 1] + raw[i - w] + raw[i + w]
        c += raw[i - w - 1] + raw[i - w + 1] + raw[i + w - 1] + raw[i + w + 1]
        if (c >= 2) motionMask[i] = 1
      }
    }
  }

  private fun downsampleHalf(lum: ByteArray) {
    for (y in 0 until hh) {
      for (x in 0 until hw) {
        val i = (2 * y) * w + 2 * x
        val s =
            (lum[i].toInt() and 0xFF) +
                (lum[i + 1].toInt() and 0xFF) +
                (lum[i + w].toInt() and 0xFF) +
                (lum[i + w + 1].toInt() and 0xFF)
        half[y * hw + x] = (s / 4).toByte()
      }
    }
  }

  private fun setReference(img: ByteArray) {
    val n = pw * ph
    val patch = FloatArray(n)
    var mean = 0f
    for (y in 0 until ph) {
      for (x in 0 until pw) {
        val v = (img[(py0 + y) * hw + px0 + x].toInt() and 0xFF).toFloat()
        patch[y * pw + x] = v
        mean += v
      }
    }
    mean /= n
    var ss = 0f
    for (i in 0 until n) {
      patch[i] -= mean
      ss += patch[i] * patch[i]
    }
    ref = patch
    refNorm = sqrt(ss)
    refFlat = sqrt(ss / n) < 4f
    refRaw = img.copyOf()
    stillSince = -1.0
  }

  /** Best normalized cross-correlation of the task patch over small offsets. */
  private fun taskSimilarity(img: ByteArray): Float {
    val patch = ref ?: return Float.NaN
    if (refFlat) {
      // Texture-less task view (blank wall, empty page): compare brightness instead.
      val rr = refRaw ?: return Float.NaN
      var sad = 0L
      for (i in 0 until hw * hh) sad += abs((img[i].toInt() and 0xFF) - (rr[i].toInt() and 0xFF))
      val mad = sad.toFloat() / (hw * hh)
      return (1f - mad / 40f).coerceIn(-1f, 1f)
    }
    val s = taskSearch
    var best = -1f
    val n = pw * ph
    for (oy in -s..s) {
      val y0 = py0 + oy
      if (y0 < 0 || y0 + ph > hh) continue
      for (ox in -s..s) {
        val x0 = px0 + ox
        if (x0 < 0 || x0 + pw > hw) continue
        var sum = 0f
        var sum2 = 0f
        var dot = 0f
        for (y in 0 until ph) {
          val row = (y0 + y) * hw + x0
          val prow = y * pw
          for (x in 0 until pw) {
            val v = (img[row + x].toInt() and 0xFF).toFloat()
            sum += v
            sum2 += v * v
            dot += v * patch[prow + x]
          }
        }
        val varSum = sum2 - sum * sum / n
        if (varSum <= 1e-3f) continue
        val ncc = dot / (sqrt(varSum) * refNorm)
        if (ncc > best) best = ncc
      }
    }
    return min(1f, best)
  }
}
