package io.github.xyifirth.focusguard

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder
import android.os.PowerManager
import android.util.Log
import androidx.core.app.NotificationCompat

/**
 * Foreground service that keeps the process alive while a focus session streams from the glasses
 * with the phone screen off. The session itself lives in [FocusGuardViewModel].
 */
class FocusSessionService : Service() {

  companion object {
    private const val TAG = "FocusSessionService"
    private const val CHANNEL_ID = "focus_session"
    private const val NOTIFICATION_ID = 7001
    private const val ACTION_STOP = "io.github.xyifirth.focusguard.STOP_SERVICE"
    private const val WAKELOCK_TIMEOUT_MS = 4L * 60L * 60L * 1000L

    fun start(context: Context) {
      context.startForegroundService(
          Intent(context, FocusSessionService::class.java).setPackage(context.packageName),
      )
    }

    fun stop(context: Context) {
      // Route the stop through onStartCommand so startForeground() always runs first.
      context.startForegroundService(
          Intent(context, FocusSessionService::class.java)
              .setPackage(context.packageName)
              .setAction(ACTION_STOP),
      )
    }
  }

  private var wakeLock: PowerManager.WakeLock? = null

  override fun onBind(intent: Intent?): IBinder? = null

  override fun onCreate() {
    super.onCreate()
    val channel =
        NotificationChannel(
            CHANNEL_ID,
            getString(R.string.notification_channel_name),
            NotificationManager.IMPORTANCE_LOW,
        )
    channel.description = getString(R.string.notification_channel_description)
    channel.setShowBadge(false)
    getSystemService(NotificationManager::class.java).createNotificationChannel(channel)
  }

  override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
    try {
      startForeground(
          NOTIFICATION_ID,
          buildNotification(),
          ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE,
      )
    } catch (e: Exception) {
      Log.e(TAG, "Could not enter the foreground", e)
      stopSelf()
      return START_NOT_STICKY
    }
    if (intent?.action == ACTION_STOP) {
      releaseWakeLock()
      stopForeground(STOP_FOREGROUND_REMOVE)
      stopSelf()
      return START_NOT_STICKY
    }
    if (wakeLock == null) {
      wakeLock =
          getSystemService(PowerManager::class.java)
              .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "FocusGuard::Session")
              .apply { acquire(WAKELOCK_TIMEOUT_MS) }
    }
    return START_NOT_STICKY
  }

  override fun onDestroy() {
    releaseWakeLock()
    super.onDestroy()
  }

  private fun releaseWakeLock() {
    wakeLock?.let { if (it.isHeld) it.release() }
    wakeLock = null
  }

  private fun buildNotification(): Notification {
    val open =
        PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java)
                .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
    return NotificationCompat.Builder(this, CHANNEL_ID)
        .setContentTitle(getString(R.string.notification_title))
        .setContentText(getString(R.string.notification_body))
        .setSmallIcon(R.drawable.ic_stat_focus)
        .setOngoing(true)
        .setContentIntent(open)
        .setPriority(NotificationCompat.PRIORITY_LOW)
        .setCategory(NotificationCompat.CATEGORY_SERVICE)
        .build()
  }
}
