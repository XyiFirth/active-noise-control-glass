package io.github.xyifirth.focusguard.audio

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.sin
import kotlin.random.Random

/**
 * Sound for the open-ear speakers in the glasses (media audio follows the Bluetooth route, so it
 * plays through the glasses when they are connected, otherwise through the phone).
 *
 * - Sound mask: soft brown noise whose level follows the visual noise level. It rises quickly when
 *   something moves around the task and fades slowly, the way a white-noise machine covers a
 *   conversation. Silent when the view is calm.
 * - Chime: two quiet tones used to nudge the wearer back to the task.
 */
class FocusAudio {

  private val sampleRate = 44_100
  private val block = 882 // 20 ms

  @Volatile private var running = false
  @Volatile private var target = 0f
  @Volatile private var chimeRequested = false
  @Volatile var maskEnabled = true
  @Volatile var maxMaskGain = 0.35f

  private var thread: Thread? = null

  /** 0..1 visual noise level; mapped to the mask volume. */
  fun setNoiseLevel(level: Float) {
    target = (level / 0.08f).coerceIn(0f, 1f)
  }

  fun chime() {
    chimeRequested = true
  }

  fun start() {
    if (running) return
    running = true
    thread = Thread({ loop() }, "focus-audio").apply {
      priority = Thread.MAX_PRIORITY
      start()
    }
  }

  fun stop() {
    running = false
    thread?.join(300)
    thread = null
  }

  private fun loop() {
    val minBuf =
        AudioTrack.getMinBufferSize(
            sampleRate,
            AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT,
        )
    val track =
        AudioTrack.Builder()
            .setAudioAttributes(
                AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build(),
            )
            .setAudioFormat(
                AudioFormat.Builder()
                    .setSampleRate(sampleRate)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .build(),
            )
            .setBufferSizeInBytes(maxOf(minBuf, block * 2 * 4))
            .setTransferMode(AudioTrack.MODE_STREAM)
            .build()
    val buf = ShortArray(block)
    val rnd = Random(42)
    var brown = 0f
    var lp = 0f
    var gain = 0f
    var chimeT = -1.0
    val dtBlock = block.toFloat() / sampleRate
    try {
      track.play()
      while (running) {
        val goal = if (maskEnabled) target * maxMaskGain else 0f
        // Attack about 0.4 s, release about 4 s, so the mask swells and then lingers.
        val tau = if (goal > gain) 0.4f else 4f
        val gStart = gain
        gain += (goal - gain) * (1f - exp(-dtBlock / tau))
        if (chimeRequested) {
          chimeRequested = false
          chimeT = 0.0
        }
        for (i in 0 until block) {
          val g = gStart + (gain - gStart) * i / block
          val white = rnd.nextFloat() * 2f - 1f
          brown = (brown + 0.02f * white) / 1.02f
          lp += (brown * 3.5f - lp) * 0.35f
          var s = lp * g
          if (chimeT >= 0) {
            s += chimeSample(chimeT)
            chimeT += 1.0 / sampleRate
            if (chimeT > 0.9) chimeT = -1.0
          }
          buf[i] = (s.coerceIn(-1f, 1f) * 32000f).toInt().toShort()
        }
        track.write(buf, 0, block)
      }
    } finally {
      try {
        track.stop()
      } catch (_: IllegalStateException) {}
      track.release()
    }
  }

  /** Two soft sine tones (E5 then A5) with quick fade-in and exponential decay. */
  private fun chimeSample(t: Double): Float {
    fun tone(t0: Double, f: Double): Double {
      val u = t - t0
      if (u < 0 || u > 0.6) return 0.0
      val env = (u / 0.01).coerceAtMost(1.0) * exp(-u * 7.0)
      return sin(2 * PI * f * u) * env
    }
    return (0.22 * (tone(0.0, 659.25) + tone(0.22, 880.0))).toFloat()
  }
}
