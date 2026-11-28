package io.github.xyifirth.focusguard

import android.app.Application
import android.graphics.Bitmap
import android.os.SystemClock
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.meta.wearable.dat.camera.Camera
import com.meta.wearable.dat.camera.addCamera
import com.meta.wearable.dat.camera.types.StreamConfiguration
import com.meta.wearable.dat.camera.types.StreamState
import com.meta.wearable.dat.camera.types.VideoFrame
import com.meta.wearable.dat.camera.types.VideoQuality
import com.meta.wearable.dat.core.Wearables
import com.meta.wearable.dat.core.selectors.AutoDeviceSelector
import com.meta.wearable.dat.core.session.DeviceSession
import com.meta.wearable.dat.core.session.DeviceSessionState
import com.meta.wearable.dat.core.types.Permission
import com.meta.wearable.dat.core.types.PermissionStatus
import com.meta.wearable.dat.core.types.RegistrationState
import com.meta.wearable.dat.mockdevice.MockDeviceKit
import com.meta.wearable.dat.mockdevice.api.GlassesModel
import com.meta.wearable.dat.mockdevice.api.MockGlasses
import com.meta.wearable.dat.mockdevice.api.camera.CameraFacing
import io.github.xyifirth.focusguard.analysis.FrameAnalyzer
import io.github.xyifirth.focusguard.analysis.Luma
import io.github.xyifirth.focusguard.audio.FocusAudio
import io.github.xyifirth.focusguard.focus.DndController
import java.util.concurrent.Executors
import kotlinx.coroutines.Job
import kotlinx.coroutines.asCoroutineDispatcher
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

enum class Phase {
  IDLE,
  STARTING,
  RUNNING,
  STOPPING,
}

data class FocusSettings(
    val soundMask: Boolean = true,
    val nudge: Boolean = true,
    val nudgeAfterSec: Int = 20,
    val holdNotifications: Boolean = true,
    /** 0..1, size of the task zone in the middle of the view. */
    val zoneSize: Float = 0.5f,
) {
  val zoneRx: Float
    get() = 0.18f + 0.30f * zoneSize

  val zoneRy: Float
    get() = 0.14f + 0.26f * zoneSize
}

data class LiveStats(
    val elapsedSec: Long = 0,
    val focusedSec: Long = 0,
    val heldBack: Int = 0,
    val lookedAway: Int = 0,
    val noise: Float = 0f,
    val inNoise: Boolean = false,
    val side: FrameAnalyzer.Side? = null,
    val headMoving: Boolean = false,
    val offTask: Boolean = false,
    val calibrated: Boolean = false,
    val fps: Float = 0f,
)

data class FocusUiState(
    val sdkReady: Boolean = false,
    val registration: RegistrationState = RegistrationState.UNAVAILABLE,
    val deviceCount: Int = 0,
    val mockActive: Boolean = false,
    val phase: Phase = Phase.IDLE,
    val streamState: String = "",
    val paused: Boolean = false,
    val stats: LiveStats = LiveStats(),
    val summary: LiveStats? = null,
    val settings: FocusSettings = FocusSettings(),
    val dndAccess: Boolean = false,
    val message: String? = null,
)

class FocusGuardViewModel(application: Application) : AndroidViewModel(application) {

  companion object {
    private const val TAG = "FocusGuard"
  }

  private val _ui = MutableStateFlow(FocusUiState())
  val ui: StateFlow<FocusUiState> = _ui.asStateFlow()

  private val _preview = MutableStateFlow<Bitmap?>(null)
  val preview: StateFlow<Bitmap?> = _preview.asStateFlow()

  private val audio = FocusAudio()
  private val dnd = DndController(application)
  private val frameExecutor = Executors.newSingleThreadExecutor { r -> Thread(r, "focus-frames") }
  private val frameDispatcher = frameExecutor.asCoroutineDispatcher()

  private var sdkObserving = false
  private var session: DeviceSession? = null
  private var camera: Camera? = null
  private val sessionJobs = mutableListOf<Job>()
  private val streamJobs = mutableListOf<Job>()
  private var mockGlasses: MockGlasses? = null

  // Frame-thread state.
  private var analyzer: FrameAnalyzer? = null
  private var thumb = ByteArray(0)
  private var t0 = 0L
  private var lastT = 0.0
  private var lastPublish = 0.0
  private var frameCount = 0
  private var fpsWindowStart = 0.0
  private var fps = 0f
  private var focused = 0.0
  private var heldBack = 0
  private var lookedAway = 0
  private var nudged = false
  @Volatile private var settings = FocusSettings()
  @Volatile private var calibrateRequested = false

  init {
    _ui.update { it.copy(dndAccess = dnd.hasAccess) }
  }

  // ---------------------------------------------------------------- SDK and registration

  /** Called once Android permissions are granted and Wearables.initialize() has run. */
  fun onSdkReady() {
    _ui.update { it.copy(sdkReady = true) }
    if (sdkObserving) return
    sdkObserving = true
    viewModelScope.launch {
      Wearables.registrationState.collect { state -> _ui.update { it.copy(registration = state) } }
    }
    viewModelScope.launch {
      Wearables.devices.collect { devices -> _ui.update { it.copy(deviceCount = devices.size) } }
    }
  }

  fun refreshDndAccess() {
    _ui.update { it.copy(dndAccess = dnd.hasAccess) }
  }

  fun dndSettingsIntent() = dnd.accessSettingsIntent()

  /**
   * Simulated Ray-Ban Meta glasses whose camera is the phone's back camera, for trying the app
   * without hardware. The phone CAMERA permission must already be granted.
   */
  fun useMockGlasses() {
    if (mockGlasses != null) return
    viewModelScope.launch {
      try {
        val kit = MockDeviceKit.getInstance(getApplication<Application>())
        if (!kit.isEnabled) kit.enable()
        var paired: MockGlasses? = null
        var error: String? = null
        kit.pairGlasses(GlassesModel.RAYBAN_META)
            .onSuccess { paired = it }
            .onFailure { e, _ -> error = e.toString() }
        val glasses = paired
        if (glasses == null) {
          say("Could not create mock glasses: ${error ?: "unknown error"}")
          return@launch
        }
        glasses.powerOn()
        glasses.unfold()
        glasses.don()
        glasses.services.camera.setCameraFeed(CameraFacing.BACK)
        mockGlasses = glasses
        _ui.update { it.copy(mockActive = true) }
        say("Mock glasses ready. Point the phone's back camera at your desk.")
      } catch (e: Exception) {
        Log.e(TAG, "Mock glasses failed", e)
        say("Mock glasses failed: ${e.message}")
      }
    }
  }

  // ---------------------------------------------------------------- settings

  fun updateSettings(transform: (FocusSettings) -> FocusSettings) {
    val next = transform(_ui.value.settings)
    settings = next
    audio.maskEnabled = next.soundMask
    _ui.update { it.copy(settings = next) }
    if (_ui.value.phase == Phase.RUNNING || _ui.value.phase == Phase.STARTING) {
      if (next.holdNotifications) dnd.hold() else dnd.release()
    }
  }

  fun setTaskView() {
    calibrateRequested = true
  }

  fun dismissMessage() {
    _ui.update { it.copy(message = null) }
  }

  private fun say(msg: String) {
    _ui.update { it.copy(message = msg) }
  }

  // ---------------------------------------------------------------- session

  fun startSession(requestPermission: suspend (Permission) -> PermissionStatus) {
    if (_ui.value.phase != Phase.IDLE) return
    _ui.update { it.copy(phase = Phase.STARTING, summary = null, paused = false, streamState = "") }
    resetFrameState()
    FocusSessionService.start(getApplication<Application>())
    viewModelScope.launch {
      if (!ensureCameraPermission(requestPermission)) {
        say("Camera access on the glasses was not granted.")
        finishSession()
        return@launch
      }
      // The user may have ended the session while the permission prompt was open.
      if (_ui.value.phase != Phase.STARTING) return@launch
      Wearables.createSession(AutoDeviceSelector())
          .onSuccess { created ->
            session = created
            observeSession(created)
            created.start()
          }
          .onFailure { error, _ ->
            say("Could not start a session: ${error.description}")
            finishSession()
          }
    }
  }

  private suspend fun ensureCameraPermission(
      requestPermission: suspend (Permission) -> PermissionStatus,
  ): Boolean {
    var status: PermissionStatus? = null
    Wearables.checkPermissionStatus(Permission.CAMERA)
        .onSuccess { status = it }
        .onFailure { error, _ -> Log.w(TAG, "Permission check failed: ${error.description}") }
    if (status == PermissionStatus.Granted) return true
    return requestPermission(Permission.CAMERA) == PermissionStatus.Granted
  }

  private fun observeSession(s: DeviceSession) {
    sessionJobs +=
        viewModelScope.launch {
          s.state.collect { state -> onSessionState(s, state) }
        }
    sessionJobs +=
        viewModelScope.launch {
          s.errors.collect { error -> say("Glasses: ${error.description}") }
        }
  }

  private fun onSessionState(s: DeviceSession, state: DeviceSessionState) {
    if (state == DeviceSessionState.STARTED && camera == null) {
      attachCamera(s)
    } else if (state == DeviceSessionState.STOPPED && session === s) {
      val phase = _ui.value.phase
      if (phase != Phase.IDLE) {
        if (phase != Phase.STOPPING) say("The glasses ended the session.")
        finishSession()
      }
    }
  }

  private fun attachCamera(s: DeviceSession) {
    // Low resolution is plenty for motion analysis and keeps Bluetooth bandwidth down.
    s.addCamera(StreamConfiguration(videoQuality = VideoQuality.LOW, frameRate = 15))
        .onSuccess { added ->
          camera = added
          val stream = added.stream
          streamJobs +=
              viewModelScope.launch(frameDispatcher) { stream.videoStream.collect { onFrame(it) } }
          streamJobs +=
              viewModelScope.launch {
                stream.state.collect { st ->
                  _ui.update {
                    it.copy(
                        streamState = st.toString(),
                        paused = st == StreamState.PAUSED,
                        phase =
                            if (st == StreamState.STREAMING && it.phase == Phase.STARTING) {
                              Phase.RUNNING
                            } else {
                              it.phase
                            },
                    )
                  }
                  if (st == StreamState.STREAMING) onStreaming()
                }
              }
          streamJobs +=
              viewModelScope.launch {
                stream.errorStream.collect { error -> say("Stream: ${error.description}") }
              }
          stream.start().onFailure { error, _ ->
            say("Could not start the camera stream: ${error.description}")
            stopSession()
          }
        }
        .onFailure { error, _ ->
          say("Could not open the glasses camera: ${error.description}")
          stopSession()
        }
  }

  private var interventionsOn = false

  private fun onStreaming() {
    if (interventionsOn) return
    interventionsOn = true
    audio.maskEnabled = settings.soundMask
    audio.start()
    if (settings.holdNotifications) dnd.hold()
  }

  fun stopSession() {
    val phase = _ui.value.phase
    if (phase == Phase.IDLE || phase == Phase.STOPPING) return
    _ui.update { it.copy(phase = Phase.STOPPING) }
    streamJobs.forEach { it.cancel() }
    streamJobs.clear()
    try {
      camera?.stop()
    } catch (e: Exception) {
      Log.w(TAG, "camera stop", e)
    }
    camera = null
    val s = session
    if (s == null) {
      finishSession()
      return
    }
    try {
      s.stop()
    } catch (e: Exception) {
      Log.w(TAG, "session stop", e)
    }
    // The state collector finishes on STOPPED; do not wait on it if the glasses went away.
    viewModelScope.launch {
      kotlinx.coroutines.delay(1500)
      if (_ui.value.phase == Phase.STOPPING) finishSession()
    }
  }

  private fun finishSession() {
    streamJobs.forEach { it.cancel() }
    streamJobs.clear()
    sessionJobs.forEach { it.cancel() }
    sessionJobs.clear()
    camera = null
    session = null
    interventionsOn = false
    audio.stop()
    dnd.release()
    FocusSessionService.stop(getApplication<Application>())
    val last = _ui.value.stats
    _ui.update {
      it.copy(
          phase = Phase.IDLE,
          paused = false,
          summary = if (last.elapsedSec > 0) last else null,
      )
    }
  }

  // ---------------------------------------------------------------- frame thread

  private fun resetFrameState() {
    analyzer = null
    t0 = SystemClock.elapsedRealtimeNanos()
    lastT = 0.0
    lastPublish = 0.0
    frameCount = 0
    fpsWindowStart = 0.0
    fps = 0f
    focused = 0.0
    heldBack = 0
    lookedAway = 0
    nudged = false
    calibrateRequested = false
    _ui.update { it.copy(stats = LiveStats()) }
    _preview.value = null
  }

  private fun onFrame(frame: VideoFrame) {
    if (frame.isCompressed) return
    val fw = frame.width
    val fh = frame.height
    if (fw <= 0 || fh <= 0) return
    val portrait = fh >= fw
    val aw = if (portrait) 72 else 128
    val ah = if (portrait) 128 else 72
    var a = analyzer
    if (a == null || a.w != aw || a.h != ah) {
      a = FrameAnalyzer(aw, ah)
      analyzer = a
      thumb = ByteArray(aw * ah)
    }
    val s = settings
    if (a.config.zoneRx != s.zoneRx || a.config.zoneRy != s.zoneRy) {
      a.config = a.config.copy(zoneRx = s.zoneRx, zoneRy = s.zoneRy)
    }
    if (!Luma.thumbnail(frame.buffer, fw, fh, aw, ah, thumb)) return

    val t = (SystemClock.elapsedRealtimeNanos() - t0) / 1e9
    val dt = (t - lastT).coerceIn(0.0, 0.5)
    lastT = t
    if (calibrateRequested && a.calibrateNow()) calibrateRequested = false
    val r = a.process(thumb, t)

    // Interventions.
    audio.setNoiseLevel(r.noise)
    if (r.noiseEventStarted && !r.offTask) heldBack++
    if (r.offTaskStarted) {
      lookedAway++
      nudged = false
    }
    if (s.nudge && r.offTask && !nudged && r.offTaskSec >= s.nudgeAfterSec) {
      audio.chime()
      nudged = true
    }
    if (r.calibrated && !r.offTask) focused += dt
    if (r.justCalibrated) say("Task view set. Keep working; Focus Guard watches the edges.")

    frameCount++
    if (t - fpsWindowStart >= 1.0) {
      fps = (frameCount / (t - fpsWindowStart)).toFloat()
      frameCount = 0
      fpsWindowStart = t
    }

    if (t - lastPublish >= 0.12) {
      lastPublish = t
      _ui.update {
        it.copy(
            stats =
                LiveStats(
                    elapsedSec = t.toLong(),
                    focusedSec = focused.toLong(),
                    heldBack = heldBack,
                    lookedAway = lookedAway,
                    noise = r.noise,
                    inNoise = r.inNoiseEvent,
                    side = r.noiseSide,
                    headMoving = r.headMoving,
                    offTask = r.offTask,
                    calibrated = r.calibrated,
                    fps = fps,
                ),
        )
      }
      _preview.value = renderPreview(a)
    }
  }

  /** Grayscale view with moving pixels outside the task zone tinted red. */
  private fun renderPreview(a: FrameAnalyzer): Bitmap {
    val n = a.w * a.h
    val px = IntArray(n)
    for (i in 0 until n) {
      val v = thumb[i].toInt() and 0xFF
      px[i] =
          if (a.motionMask[i].toInt() != 0 && !a.zoneMask[i]) {
            val r = minOf(255, 90 + v)
            val g = v / 3
            val b = v / 3
            (0xFF shl 24) or (r shl 16) or (g shl 8) or b
          } else {
            (0xFF shl 24) or (v shl 16) or (v shl 8) or v
          }
    }
    return Bitmap.createBitmap(px, a.w, a.h, Bitmap.Config.ARGB_8888)
  }

  override fun onCleared() {
    if (_ui.value.phase != Phase.IDLE) {
      stopSession()
      // The coroutine that would finish the stop dies with the ViewModel; finish now so the
      // foreground service and Do Not Disturb are released.
      finishSession()
    }
    audio.stop()
    dnd.release()
    frameDispatcher.close()
    super.onCleared()
  }
}
