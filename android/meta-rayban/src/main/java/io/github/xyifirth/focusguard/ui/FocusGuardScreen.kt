package io.github.xyifirth.focusguard.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.meta.wearable.dat.core.types.RegistrationState
import io.github.xyifirth.focusguard.FocusGuardViewModel
import io.github.xyifirth.focusguard.FocusUiState
import io.github.xyifirth.focusguard.LiveStats
import io.github.xyifirth.focusguard.Phase
import io.github.xyifirth.focusguard.analysis.FrameAnalyzer

private val Ink = Color(0xFF0E1013)
private val Panel = Color(0xFF171A1F)
private val Line = Color(0xFF262A31)
private val Fg = Color(0xFFE8ECF2)
private val Dim = Color(0xFF8B93A1)
private val Accent = Color(0xFF6FA8FF)
private val Warm = Color(0xFFFFB86B)
private val Alert = Color(0xFFFF6B6B)

@Composable
fun FocusGuardScreen(
    viewModel: FocusGuardViewModel,
    onConnect: () -> Unit,
    onDisconnect: () -> Unit,
    onTryWithoutGlasses: () -> Unit,
    onStart: () -> Unit,
    onOpenDndSettings: () -> Unit,
) {
  val ui by viewModel.ui.collectAsStateWithLifecycle()
  val preview by viewModel.preview.collectAsStateWithLifecycle()
  val snackbar = remember { SnackbarHostState() }

  LaunchedEffect(ui.message) {
    val msg = ui.message ?: return@LaunchedEffect
    snackbar.showSnackbar(msg)
    viewModel.dismissMessage()
  }

  MaterialTheme(
      colorScheme =
          darkColorScheme(
              primary = Accent,
              onPrimary = Ink,
              background = Ink,
              surface = Panel,
              onSurface = Fg,
              onBackground = Fg,
              outline = Line,
          ),
  ) {
    Scaffold(
        containerColor = Ink,
        snackbarHost = { SnackbarHost(snackbar) },
    ) { padding ->
      Column(
          modifier =
              Modifier.fillMaxSize()
                  .padding(padding)
                  .verticalScroll(rememberScrollState())
                  .padding(horizontal = 18.dp, vertical = 12.dp),
          verticalArrangement = Arrangement.spacedBy(14.dp),
      ) {
        Header()
        GlassesCard(ui, onConnect, onDisconnect, onTryWithoutGlasses)
        if (ui.phase == Phase.IDLE) {
          ui.summary?.let { SummaryCard(it) }
          SettingsCard(ui, viewModel, onOpenDndSettings)
          val ready = ui.registration == RegistrationState.REGISTERED || ui.mockActive
          Button(
              onClick = onStart,
              enabled = ready,
              modifier = Modifier.fillMaxWidth().height(54.dp),
              shape = RoundedCornerShape(14.dp),
          ) {
            Text("Start focus session", fontSize = 16.sp, fontWeight = FontWeight.SemiBold)
          }
          if (!ready) {
            Text(
                "Connect your glasses, or try it with the phone camera first.",
                color = Dim,
                fontSize = 13.sp,
            )
          }
          HowItWorks()
        } else {
          LiveCard(ui, preview?.asImageBitmap(), ui.settings.zoneRx, ui.settings.zoneRy)
          StatsRow(ui.stats)
          Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            OutlinedButton(
                onClick = viewModel::setTaskView,
                enabled = ui.phase == Phase.RUNNING,
                modifier = Modifier.weight(1f).height(48.dp),
            ) {
              Text("Set task view")
            }
            Button(
                onClick = viewModel::stopSession,
                enabled = ui.phase != Phase.STOPPING,
                colors = ButtonDefaults.buttonColors(containerColor = Alert, contentColor = Ink),
                modifier = Modifier.weight(1f).height(48.dp),
            ) {
              Text("End session", fontWeight = FontWeight.SemiBold)
            }
          }
          SettingsCard(ui, viewModel, onOpenDndSettings)
        }
        Spacer(Modifier.height(24.dp))
      }
    }
  }
}

@Composable
private fun Header() {
  Column(modifier = Modifier.padding(top = 8.dp)) {
    Text("Focus Guard", color = Fg, fontSize = 28.sp, fontWeight = FontWeight.Bold)
    Text(
        "Visual noise cancelling for Ray-Ban Meta",
        color = Dim,
        fontSize = 14.sp,
    )
  }
}

@Composable
private fun Section(title: String, content: @Composable () -> Unit) {
  Card(
      colors = CardDefaults.cardColors(containerColor = Panel),
      shape = RoundedCornerShape(16.dp),
      modifier = Modifier.fillMaxWidth(),
  ) {
    Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
      Text(title.uppercase(), color = Dim, fontSize = 11.sp, letterSpacing = 1.4.sp)
      content()
    }
  }
}

@Composable
private fun GlassesCard(
    ui: FocusUiState,
    onConnect: () -> Unit,
    onDisconnect: () -> Unit,
    onTryWithoutGlasses: () -> Unit,
) {
  Section("Glasses") {
    val (label, color) =
        when {
          ui.mockActive -> "Mock glasses (phone camera)" to Warm
          !ui.sdkReady -> "Waiting for Bluetooth permission" to Dim
          ui.registration == RegistrationState.REGISTERED ->
              (if (ui.deviceCount > 0) "Connected via Meta AI" else "Registered, glasses not in range") to
                  Accent
          ui.registration == RegistrationState.REGISTERING -> "Finishing in the Meta AI app…" to Warm
          ui.registration == RegistrationState.UNAVAILABLE -> "Meta AI app not found" to Dim
          else -> "Not connected" to Dim
        }
    Row(verticalAlignment = Alignment.CenterVertically) {
      Box(Modifier.size(9.dp).clip(RoundedCornerShape(5.dp)).background(color))
      Spacer(Modifier.width(10.dp))
      Text(label, color = Fg, fontSize = 15.sp)
    }
    if (ui.phase == Phase.IDLE) {
      Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        if (ui.registration == RegistrationState.REGISTERED) {
          OutlinedButton(onClick = onDisconnect, modifier = Modifier.weight(1f)) {
            Text("Disconnect")
          }
        } else {
          Button(onClick = onConnect, enabled = ui.sdkReady, modifier = Modifier.weight(1f)) {
            Text("Connect glasses")
          }
        }
        OutlinedButton(
            onClick = onTryWithoutGlasses,
            enabled = ui.sdkReady && !ui.mockActive,
            modifier = Modifier.weight(1f),
        ) {
          Text("Try without glasses")
        }
      }
    }
  }
}

@Composable
private fun SettingsCard(
    ui: FocusUiState,
    viewModel: FocusGuardViewModel,
    onOpenDndSettings: () -> Unit,
) {
  val s = ui.settings
  Section("Cancelling") {
    ToggleRow(
        "Sound mask",
        "Soft noise in the glasses speakers rises when something moves around your task.",
        s.soundMask,
    ) { v ->
      viewModel.updateSettings { it.copy(soundMask = v) }
    }
    HorizontalDivider(color = Line)
    ToggleRow(
        "Nudge when I look away",
        "A quiet chime after ${s.nudgeAfterSec} s off task.",
        s.nudge,
    ) { v ->
      viewModel.updateSettings { it.copy(nudge = v) }
    }
    HorizontalDivider(color = Line)
    ToggleRow(
        "Hold phone notifications",
        if (ui.dndAccess) "Do Not Disturb (priority only) while a session runs."
        else "Needs Do Not Disturb access.",
        s.holdNotifications && ui.dndAccess,
    ) { v ->
      if (!ui.dndAccess) onOpenDndSettings() else viewModel.updateSettings { it.copy(holdNotifications = v) }
    }
    HorizontalDivider(color = Line)
    Text("Task zone size", color = Fg, fontSize = 15.sp)
    Text(
        "The middle of your view that is never treated as noise (hands, screen, page).",
        color = Dim,
        fontSize = 12.sp,
    )
    Slider(
        value = s.zoneSize,
        onValueChange = { v -> viewModel.updateSettings { it.copy(zoneSize = v) } },
    )
  }
}

@Composable
private fun ToggleRow(title: String, body: String, checked: Boolean, onChange: (Boolean) -> Unit) {
  Row(verticalAlignment = Alignment.CenterVertically) {
    Column(Modifier.weight(1f).padding(end = 12.dp)) {
      Text(title, color = Fg, fontSize = 15.sp)
      Text(body, color = Dim, fontSize = 12.sp)
    }
    Switch(checked = checked, onCheckedChange = onChange)
  }
}

@Composable
private fun LiveCard(
    ui: FocusUiState,
    image: androidx.compose.ui.graphics.ImageBitmap?,
    zoneRx: Float,
    zoneRy: Float,
) {
  val st = ui.stats
  Section("Through your glasses") {
    Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
      Box(
          modifier =
              Modifier.width(132.dp)
                  .aspectRatio(9f / 16f)
                  .clip(RoundedCornerShape(12.dp))
                  .background(Color.Black),
      ) {
        if (image != null) {
          Image(
              bitmap = image,
              contentDescription = "Analysis view from the glasses camera",
              contentScale = ContentScale.Crop,
              filterQuality = FilterQuality.Medium,
              modifier = Modifier.fillMaxSize(),
          )
          Canvas(Modifier.fillMaxSize()) {
            val rx = size.width * zoneRx
            val ry = size.height * zoneRy
            drawOval(
                color = Accent.copy(alpha = 0.9f),
                topLeft = Offset(size.width / 2 - rx, size.height / 2 - ry),
                size = Size(rx * 2, ry * 2),
                style = Stroke(width = 2.dp.toPx()),
            )
          }
        } else {
          Text(
              if (ui.phase == Phase.STARTING) "Connecting…" else "No frames yet",
              color = Dim,
              fontSize = 12.sp,
              modifier = Modifier.align(Alignment.Center),
          )
        }
      }
      Column(verticalArrangement = Arrangement.spacedBy(8.dp), modifier = Modifier.weight(1f)) {
        val (status, color) = statusLine(ui)
        Text(status, color = color, fontSize = 16.sp, fontWeight = FontWeight.SemiBold)
        Text("Visual noise", color = Dim, fontSize = 12.sp)
        LinearProgressIndicator(
            progress = { (st.noise / 0.12f).coerceIn(0f, 1f) },
            color = if (st.inNoise) Warm else Accent,
            trackColor = Line,
            modifier = Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)),
        )
        Text(
            "${"%.0f".format(st.fps)} fps · ${ui.streamState.lowercase()}",
            color = Dim,
            fontSize = 11.sp,
            fontFamily = FontFamily.Monospace,
        )
      }
    }
  }
}

private fun statusLine(ui: FocusUiState): Pair<String, Color> {
  val st = ui.stats
  return when {
    ui.phase == Phase.STARTING -> "Connecting to the glasses…" to Dim
    ui.paused -> "Paused from the glasses" to Dim
    !st.calibrated -> "Look at your work and hold still" to Warm
    st.offTask -> "Looking away" to Warm
    st.headMoving -> "Head moving" to Dim
    st.inNoise -> "Movement ${sideWord(st.side)} · masked" to Warm
    else -> "Calm. On task." to Accent
  }
}

private fun sideWord(side: FrameAnalyzer.Side?): String =
    when (side) {
      FrameAnalyzer.Side.LEFT -> "on your left"
      FrameAnalyzer.Side.RIGHT -> "on your right"
      FrameAnalyzer.Side.ABOVE -> "above your task"
      FrameAnalyzer.Side.BELOW -> "below your task"
      null -> "nearby"
    }

private fun clock(sec: Long): String = "%d:%02d".format(sec / 60, sec % 60)

@Composable
private fun StatsRow(st: LiveStats) {
  Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
    Stat("Focused", clock(st.focusedSec), Modifier.weight(1f))
    Stat("Held back", st.heldBack.toString(), Modifier.weight(1f))
    Stat("Looked away", st.lookedAway.toString(), Modifier.weight(1f))
  }
}

@Composable
private fun Stat(label: String, value: String, modifier: Modifier) {
  Card(
      colors = CardDefaults.cardColors(containerColor = Panel),
      shape = RoundedCornerShape(14.dp),
      modifier = modifier,
  ) {
    Column(Modifier.padding(12.dp)) {
      Text(value, color = Fg, fontSize = 22.sp, fontWeight = FontWeight.SemiBold)
      Text(label, color = Dim, fontSize = 12.sp)
    }
  }
}

@Composable
private fun SummaryCard(st: LiveStats) {
  Section("Last session") {
    Text(
        "${clock(st.focusedSec)} focused of ${clock(st.elapsedSec)}. " +
            "${st.heldBack} distractions masked, looked away ${st.lookedAway} times.",
        color = Fg,
        fontSize = 15.sp,
    )
  }
}

@Composable
private fun HowItWorks() {
  Section("What this does") {
    val lines =
        listOf(
            "Ray-Ban Meta have no display, so they cannot hide what you see. Focus Guard does the next best thing with the camera and speakers.",
            "It watches the edges of your view for movement while your head is still, and covers it with a soft sound mask in the glasses speakers.",
            "It learns what your task looks like and chimes once if you drift away for too long.",
            "It can hold phone notifications while you work.",
            "Frames are analysed on the phone and never stored or uploaded.",
        )
    lines.forEach { Text("• $it", color = Fg, fontSize = 13.sp, lineHeight = 18.sp) }
  }
}
