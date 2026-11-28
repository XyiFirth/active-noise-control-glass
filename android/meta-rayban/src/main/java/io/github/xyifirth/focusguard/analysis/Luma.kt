package io.github.xyifirth.focusguard.analysis

import java.nio.ByteBuffer

/**
 * Turns a raw camera frame into a small grayscale thumbnail.
 *
 * The DAT SDK hands over decoded YUV frames. In every planar and semi-planar YUV layout (I420,
 * NV12, NV21) the luma plane comes first, so only that plane is read; the chroma layout does not
 * matter. Row stride is inferred from the buffer size because decoders may pad rows.
 */
object Luma {

  /** Row stride of the luma plane, or -1 if the buffer is too small to be a YUV frame. */
  fun inferStride(byteCount: Int, width: Int, height: Int): Int {
    if (width <= 0 || height <= 0 || byteCount < width * height) return -1
    if (byteCount >= width * height * 3 / 2) {
      // stride * height * 1.5 == byteCount for padded 4:2:0 buffers
      val padded = (byteCount.toLong() * 2 / (3L * height)).toInt()
      if (padded >= width && padded <= width + 256) return padded
    }
    return width
  }

  /**
   * Box-averages the luma plane of [buffer] into an [outW] x [outH] thumbnail.
   * The buffer position is left unchanged. Returns false if the frame could not be read.
   */
  fun thumbnail(
      buffer: ByteBuffer,
      width: Int,
      height: Int,
      outW: Int,
      outH: Int,
      out: ByteArray,
  ): Boolean {
    val base = buffer.position()
    val stride = inferStride(buffer.remaining(), width, height)
    if (stride < 0 || out.size < outW * outH) return false
    for (oy in 0 until outH) {
      val y0 = oy * height / outH
      val y1 = maxOf(y0 + 1, (oy + 1) * height / outH)
      for (ox in 0 until outW) {
        val x0 = ox * width / outW
        val x1 = maxOf(x0 + 1, (ox + 1) * width / outW)
        var sum = 0
        var n = 0
        var y = y0
        while (y < y1) {
          val row = base + y * stride
          var x = x0
          while (x < x1) {
            sum += buffer.get(row + x).toInt() and 0xFF
            n++
            x++
          }
          y++
        }
        out[oy * outW + ox] = (sum / n).toByte()
      }
    }
    return true
  }

  /** Same as [thumbnail] for a plain byte array holding a luma plane with the given stride. */
  fun thumbnail(
      src: ByteArray,
      width: Int,
      height: Int,
      stride: Int,
      outW: Int,
      outH: Int,
      out: ByteArray,
  ) {
    for (oy in 0 until outH) {
      val y0 = oy * height / outH
      val y1 = maxOf(y0 + 1, (oy + 1) * height / outH)
      for (ox in 0 until outW) {
        val x0 = ox * width / outW
        val x1 = maxOf(x0 + 1, (ox + 1) * width / outW)
        var sum = 0
        var n = 0
        for (y in y0 until y1) {
          val row = y * stride
          for (x in x0 until x1) {
            sum += src[row + x].toInt() and 0xFF
            n++
          }
        }
        out[oy * outW + ox] = (sum / n).toByte()
      }
    }
  }
}
