package io.github.xyifirth.focusguard

import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts.RequestMultiplePermissions
import androidx.activity.result.contract.ActivityResultContracts.RequestPermission
import androidx.activity.viewModels
import androidx.core.content.ContextCompat
import com.meta.wearable.dat.core.Wearables
import com.meta.wearable.dat.core.types.Permission
import com.meta.wearable.dat.core.types.PermissionStatus
import io.github.xyifirth.focusguard.ui.FocusGuardScreen
import kotlin.coroutines.resume
import kotlinx.coroutines.CancellableContinuation
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock

class MainActivity : ComponentActivity() {

  private val viewModel: FocusGuardViewModel by viewModels()
  private var sdkInitialized = false

  // Android permissions the DAT SDK needs before Wearables.initialize().
  private val androidPermissions: Array<String> =
      buildList {
            add(Manifest.permission.BLUETOOTH)
            add(Manifest.permission.BLUETOOTH_CONNECT)
            add(Manifest.permission.INTERNET)
            if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
          }
          .toTypedArray()

  private val androidPermissionLauncher =
      registerForActivityResult(RequestMultiplePermissions()) { result ->
        val bluetoothOk =
            result[Manifest.permission.BLUETOOTH_CONNECT] != false &&
                ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) ==
                    PackageManager.PERMISSION_GRANTED
        if (bluetoothOk) initSdk()
      }

  private val phoneCameraLauncher =
      registerForActivityResult(RequestPermission()) { granted ->
        if (granted) viewModel.useMockGlasses()
      }

  // Wearable permissions go through the Meta AI app.
  private var permissionContinuation: CancellableContinuation<PermissionStatus>? = null
  private val permissionMutex = Mutex()
  private val wearablePermissionLauncher =
      registerForActivityResult(Wearables.RequestPermissionContract()) { result ->
        val status = result.getOrDefault(PermissionStatus.Denied)
        permissionContinuation?.resume(status)
        permissionContinuation = null
      }

  private suspend fun requestWearablePermission(permission: Permission): PermissionStatus =
      permissionMutex.withLock {
        suspendCancellableCoroutine { cont ->
          permissionContinuation = cont
          cont.invokeOnCancellation { permissionContinuation = null }
          wearablePermissionLauncher.launch(permission)
        }
      }

  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)
    enableEdgeToEdge()
    setContent {
      FocusGuardScreen(
          viewModel = viewModel,
          onConnect = { Wearables.startRegistration(this) },
          onDisconnect = { Wearables.startUnregistration(this) },
          onTryWithoutGlasses = {
            if (
                ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA) ==
                    PackageManager.PERMISSION_GRANTED
            ) {
              viewModel.useMockGlasses()
            } else {
              phoneCameraLauncher.launch(Manifest.permission.CAMERA)
            }
          },
          onStart = { viewModel.startSession(::requestWearablePermission) },
          onOpenDndSettings = { startActivity(viewModel.dndSettingsIntent()) },
      )
    }
  }

  override fun onStart() {
    super.onStart()
    if (!sdkInitialized) androidPermissionLauncher.launch(androidPermissions)
  }

  override fun onResume() {
    super.onResume()
    viewModel.refreshDndAccess()
  }

  private fun initSdk() {
    if (sdkInitialized) return
    sdkInitialized = true
    try {
      Wearables.initialize(this)
    } catch (e: Exception) {
      Log.e("FocusGuard", "Wearables.initialize failed", e)
    }
    viewModel.onSdkReady()
  }
}
