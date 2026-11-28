package io.github.xyifirth.focusguard.focus

import android.app.NotificationManager
import android.content.Context
import android.content.Intent
import android.provider.Settings

/** Holds phone notifications (priority-only Do Not Disturb) for the length of a session. */
class DndController(context: Context) {
  private val nm = context.getSystemService(NotificationManager::class.java)
  private var previousFilter: Int? = null

  val hasAccess: Boolean
    get() = nm.isNotificationPolicyAccessGranted

  fun accessSettingsIntent(): Intent =
      Intent(Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS)
          .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)

  fun hold(): Boolean {
    if (!hasAccess) return false
    if (previousFilter == null) previousFilter = nm.currentInterruptionFilter
    nm.setInterruptionFilter(NotificationManager.INTERRUPTION_FILTER_PRIORITY)
    return true
  }

  fun release() {
    val prev = previousFilter ?: return
    previousFilter = null
    if (hasAccess) nm.setInterruptionFilter(prev)
  }
}
