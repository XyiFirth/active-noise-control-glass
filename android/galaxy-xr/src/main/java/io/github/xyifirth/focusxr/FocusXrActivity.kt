package io.github.xyifirth.focusxr

import android.Manifest
import android.app.NativeActivity
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.PorterDuff
import android.graphics.RectF
import android.graphics.Typeface
import android.os.Bundle

/**
 * Hosts the native OpenXR app (libfocusxr.so, android_main in main.cpp) and does the few jobs that
 * are simpler in Kotlin. The native side calls [hasPermission], [loadAsset] and [renderHud] over JNI
 * from its render thread.
 */
class FocusXrActivity : NativeActivity() {

  companion object {
    private const val HAND_TRACKING = "android.permission.HAND_TRACKING"
    private const val HUD_W = 1024
    private const val HUD_H = 512
  }

  private val hud: Bitmap = Bitmap.createBitmap(HUD_W, HUD_H, Bitmap.Config.ARGB_8888)
  private val canvas = Canvas(hud)
  private val paint = Paint(Paint.ANTI_ALIAS_FLAG)

  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    val missing =
        arrayOf(Manifest.permission.CAMERA, HAND_TRACKING).filter {
          checkSelfPermission(it) != PackageManager.PERMISSION_GRANTED
        }
    if (missing.isNotEmpty()) requestPermissions(missing.toTypedArray(), 1)
  }

  // ------------------------------------------------------------ called from native code

  fun hasPermission(name: String): Boolean =
      checkSelfPermission(name) == PackageManager.PERMISSION_GRANTED

  fun loadAsset(path: String): Bitmap? =
      try {
        assets.open(path).use { stream ->
          val opts =
              BitmapFactory.Options().apply {
                inPreferredConfig = Bitmap.Config.ARGB_8888
                inScaled = false
              }
          BitmapFactory.decodeStream(stream, null, opts)
        }
      } catch (e: Exception) {
        null
      }

  /** Draws the peripheral HUD. [spec] is "key=value" lines produced by hudSpec() in main.cpp. */
  fun renderHud(spec: String): Bitmap {
    val v = HashMap<String, String>()
    spec.lineSequence().forEach { line ->
      val i = line.indexOf('=')
      if (i > 0) v[line.substring(0, i)] = line.substring(i + 1)
    }
    val mode = v["mode"] ?: ""
    val off = mode == "Off"
    val toast = v["toast"] ?: ""
    val toastAlpha = v["toastAlpha"]?.toFloatOrNull() ?: 0f
    val hint = v["hint"] ?: ""

    canvas.drawColor(Color.TRANSPARENT, PorterDuff.Mode.CLEAR)

    // Glass panel.
    paint.style = Paint.Style.FILL
    paint.color = Color.argb(118, 12, 14, 18)
    val panel = RectF(8f, 8f, 700f, 300f)
    canvas.drawRoundRect(panel, 36f, 36f, paint)
    paint.style = Paint.Style.STROKE
    paint.strokeWidth = 2f
    paint.color = Color.argb(40, 255, 255, 255)
    canvas.drawRoundRect(panel, 36f, 36f, paint)
    paint.style = Paint.Style.FILL

    // Mode pill.
    val accent = if (off) Color.rgb(150, 156, 168) else Color.rgb(111, 168, 255)
    paint.color = Color.argb(60, Color.red(accent), Color.green(accent), Color.blue(accent))
    canvas.drawRoundRect(RectF(36f, 36f, 480f, 96f), 30f, 30f, paint)
    paint.color = accent
    canvas.drawCircle(68f, 66f, 10f, paint)
    text(if (off) "FOCUS OFF" else "FOCUS  ·  ${mode.uppercase()}", 92f, 79f, 34f, Color.WHITE, true)

    text("Deep work", 40f, 160f, 30f, Color.argb(170, 255, 255, 255), false)
    text(v["focus"] ?: "0:00", 220f, 166f, 56f, Color.WHITE, true)
    val stats = "Held back ${v["held"] ?: 0}   ·   Peeks ${v["peeks"] ?: 0}   ·   Cleared ${v["cleared"] ?: 0}%"
    text(stats, 40f, 222f, 28f, Color.argb(200, 255, 255, 255), false)

    val warning =
        when {
          v["passthrough"] == "off" -> "Passthrough blending unavailable on this device"
          mode == "Frost" && v["camera"] != "on" -> "Camera off: plain frost"
          v["safety"] == "1" -> "Room visible for safety"
          v["peek"] == "1" -> "Peeking"
          else -> ""
        }
    if (warning.isNotEmpty()) text(warning, 40f, 272f, 26f, Color.rgb(255, 184, 107), false)

    if (toast.isNotEmpty() && toastAlpha > 0.01f) {
      val a = (toastAlpha * 255).toInt().coerceIn(0, 255)
      paint.textSize = 32f
      paint.typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
      val w = paint.measureText(toast)
      paint.color = Color.argb((a * 0.6f).toInt(), 12, 14, 18)
      canvas.drawRoundRect(RectF(8f, 326f, 56f + w, 396f), 34f, 34f, paint)
      text(toast, 32f, 373f, 32f, Color.argb(a, 255, 255, 255), true)
    }
    if (hint.isNotEmpty()) text(hint, 16f, 450f, 24f, Color.argb(170, 255, 255, 255), false)
    return hud
  }

  private fun text(s: String, x: Float, y: Float, size: Float, color: Int, bold: Boolean) {
    paint.style = Paint.Style.FILL
    paint.textSize = size
    paint.typeface = Typeface.create(Typeface.DEFAULT, if (bold) Typeface.BOLD else Typeface.NORMAL)
    paint.color = color
    paint.setShadowLayer(6f, 0f, 1f, Color.argb(120, 0, 0, 0))
    canvas.drawText(s, x, y, paint)
    paint.clearShadowLayer()
  }
}
