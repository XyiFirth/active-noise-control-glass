// Focus XR for Galaxy XR (Android XR, video passthrough), native OpenXR + OpenGL ES 3.
//
// The headset shows passthrough by alpha blending. Every frame this app draws a replaced world
// (a defocused study space, or the world camera frosted) and then cuts soft holes where the real
// world must stay visible: a box around the desk (the work area) and the wearer's hands.
// A small head-locked HUD is a separate quad layer drawn with Android Canvas (see FocusXrActivity).

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>

#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "camera_feed.h"
#include "focus_logic.h"
#include "jni_bridge.h"
#include "renderer.h"
#include "xr_math.h"

#define LOG_TAG "FocusXR"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#ifndef GL_SRGB8_ALPHA8
#define GL_SRGB8_ALPHA8 0x8C43
#endif

namespace {

bool xrOk(XrResult r, const char* what) {
  if (XR_FAILED(r)) {
    LOGE("%s failed: %d", what, static_cast<int>(r));
    return false;
  }
  return true;
}

xm::Pose toPose(const XrPosef& p) {
  xm::Pose r;
  r.q = xm::Quat{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
  r.p = xm::V3{p.position.x, p.position.y, p.position.z};
  return r;
}

XrPosef identityPose() {
  XrPosef p{};
  p.orientation.w = 1;
  return p;
}

struct Swapchain {
  XrSwapchain handle = XR_NULL_HANDLE;
  int32_t width = 0, height = 0;
  std::vector<XrSwapchainImageOpenGLESKHR> images;
  std::vector<GLuint> fbos;
};

struct App {
  android_app* android = nullptr;
  JNIEnv* env = nullptr;
  bool resumed = false;

  // EGL
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLConfig config = nullptr;
  EGLContext context = EGL_NO_CONTEXT;
  EGLSurface surface = EGL_NO_SURFACE;

  // OpenXR
  XrInstance instance = XR_NULL_HANDLE;
  XrSystemId system = XR_NULL_SYSTEM_ID;
  XrSession session = XR_NULL_HANDLE;
  XrSpace local = XR_NULL_HANDLE;
  XrSpace view = XR_NULL_HANDLE;
  XrSessionState state = XR_SESSION_STATE_UNKNOWN;
  bool sessionRunning = false;
  XrEnvironmentBlendMode blendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
  bool passthroughByAlpha = false;
  int64_t colorFormat = 0;
  std::vector<XrViewConfigurationView> configViews;
  std::vector<XrView> views;
  std::vector<Swapchain> eyes;
  Swapchain hud;

  bool handExtension = false;
  bool handSupported = false;
  XrHandTrackerEXT hands[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
  PFN_xrCreateHandTrackerEXT xrCreateHandTrackerEXT_ = nullptr;
  PFN_xrDestroyHandTrackerEXT xrDestroyHandTrackerEXT_ = nullptr;
  PFN_xrLocateHandJointsEXT xrLocateHandJointsEXT_ = nullptr;
  double nextHandTry = 0;

  Renderer renderer;
  CameraFeed camera;
  JniBridge bridge;
  focus::Controller ctl;
  bool rendererReady = false;
  double nextCameraTry = 0;
  std::vector<uint8_t> camPixels;

  XrTime lastTime = 0;
  double clock = 0;
  double nextHud = 0;
  std::string lastHudSpec;
  std::vector<uint8_t> hudPixels;
  bool hudReady = false;
  xm::Pose lastHead;
  bool haveHead = false;
};

void handleCmd(android_app* app, int32_t cmd) {
  App* a = static_cast<App*>(app->userData);
  switch (cmd) {
    case APP_CMD_RESUME: a->resumed = true; break;
    case APP_CMD_PAUSE: a->resumed = false; break;
    case APP_CMD_DESTROY: a->resumed = false; break;
    default: break;
  }
}

// ------------------------------------------------------------------ EGL

bool initEgl(App& a) {
  a.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(a.display, nullptr, nullptr)) return false;
  const EGLint attribs[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE,
                            EGL_PBUFFER_BIT, EGL_NONE};
  EGLint n = 0;
  if (!eglChooseConfig(a.display, attribs, &a.config, 1, &n) || n < 1) return false;
  const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  a.context = eglCreateContext(a.display, a.config, EGL_NO_CONTEXT, ctxAttribs);
  if (a.context == EGL_NO_CONTEXT) return false;
  const EGLint pb[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  a.surface = eglCreatePbufferSurface(a.display, a.config, pb);
  return eglMakeCurrent(a.display, a.surface, a.surface, a.context) == EGL_TRUE;
}

// ------------------------------------------------------------------ OpenXR setup

bool initLoader(App& a) {
  PFN_xrInitializeLoaderKHR initLoader = nullptr;
  if (XR_FAILED(xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                                      reinterpret_cast<PFN_xrVoidFunction*>(&initLoader))) ||
      !initLoader) {
    return false;
  }
  XrLoaderInitInfoAndroidKHR li{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
  li.applicationVM = a.android->activity->vm;
  li.applicationContext = a.android->activity->clazz;
  return xrOk(initLoader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&li)),
              "xrInitializeLoaderKHR");
}

bool hasExtension(const std::vector<XrExtensionProperties>& exts, const char* name) {
  for (const auto& e : exts)
    if (std::strcmp(e.extensionName, name) == 0) return true;
  return false;
}

bool createInstance(App& a) {
  uint32_t count = 0;
  xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
  std::vector<XrExtensionProperties> exts(count, {XR_TYPE_EXTENSION_PROPERTIES});
  xrEnumerateInstanceExtensionProperties(nullptr, count, &count, exts.data());

  std::vector<const char*> enable = {XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
                                     XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
  for (const char* e : enable) {
    if (!hasExtension(exts, e)) {
      LOGE("required extension missing: %s", e);
      return false;
    }
  }
  a.handExtension = hasExtension(exts, XR_EXT_HAND_TRACKING_EXTENSION_NAME);
  if (a.handExtension) enable.push_back(XR_EXT_HAND_TRACKING_EXTENSION_NAME);

  XrInstanceCreateInfoAndroidKHR android{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
  android.applicationVM = a.android->activity->vm;
  android.applicationActivity = a.android->activity->clazz;

  XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
  ci.next = &android;
  std::strncpy(ci.applicationInfo.applicationName, "Focus XR", XR_MAX_APPLICATION_NAME_SIZE - 1);
  ci.applicationInfo.applicationVersion = 1;
  std::strncpy(ci.applicationInfo.engineName, "focus-glasses", XR_MAX_ENGINE_NAME_SIZE - 1);
  ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;
  ci.enabledExtensionCount = static_cast<uint32_t>(enable.size());
  ci.enabledExtensionNames = enable.data();
  if (!xrOk(xrCreateInstance(&ci, &a.instance), "xrCreateInstance")) return false;

  XrSystemGetInfo sg{XR_TYPE_SYSTEM_GET_INFO};
  sg.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  if (!xrOk(xrGetSystem(a.instance, &sg, &a.system), "xrGetSystem")) return false;

  if (a.handExtension) {
    XrSystemHandTrackingPropertiesEXT hp{XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT};
    XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
    sp.next = &hp;
    if (XR_SUCCEEDED(xrGetSystemProperties(a.instance, a.system, &sp))) {
      a.handSupported = hp.supportsHandTracking == XR_TRUE;
    }
    xrGetInstanceProcAddr(a.instance, "xrCreateHandTrackerEXT",
                          reinterpret_cast<PFN_xrVoidFunction*>(&a.xrCreateHandTrackerEXT_));
    xrGetInstanceProcAddr(a.instance, "xrDestroyHandTrackerEXT",
                          reinterpret_cast<PFN_xrVoidFunction*>(&a.xrDestroyHandTrackerEXT_));
    xrGetInstanceProcAddr(a.instance, "xrLocateHandJointsEXT",
                          reinterpret_cast<PFN_xrVoidFunction*>(&a.xrLocateHandJointsEXT_));
  }

  // Passthrough on Android XR is alpha blending of the app's layers over the camera view.
  uint32_t nb = 0;
  xrEnumerateEnvironmentBlendModes(a.instance, a.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                   0, &nb, nullptr);
  std::vector<XrEnvironmentBlendMode> modes(nb);
  xrEnumerateEnvironmentBlendModes(a.instance, a.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                   nb, &nb, modes.data());
  a.blendMode = nb > 0 ? modes[0] : XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
  for (auto m : modes) {
    if (m == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND) a.blendMode = m;
  }
  a.passthroughByAlpha = a.blendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
  LOGI("blend mode %d, hand tracking %d", static_cast<int>(a.blendMode), a.handSupported);
  return true;
}

bool createSwapchain(App& a, Swapchain& sc, int32_t w, int32_t h) {
  XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
  ci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
  ci.format = a.colorFormat;
  ci.sampleCount = 1;
  ci.width = static_cast<uint32_t>(w);
  ci.height = static_cast<uint32_t>(h);
  ci.faceCount = 1;
  ci.arraySize = 1;
  ci.mipCount = 1;
  if (!xrOk(xrCreateSwapchain(a.session, &ci, &sc.handle), "xrCreateSwapchain")) return false;
  sc.width = w;
  sc.height = h;
  uint32_t n = 0;
  xrEnumerateSwapchainImages(sc.handle, 0, &n, nullptr);
  sc.images.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
  xrEnumerateSwapchainImages(sc.handle, n, &n,
                             reinterpret_cast<XrSwapchainImageBaseHeader*>(sc.images.data()));
  sc.fbos.resize(n);
  glGenFramebuffers(static_cast<GLsizei>(n), sc.fbos.data());
  for (uint32_t i = 0; i < n; ++i) {
    glBindFramebuffer(GL_FRAMEBUFFER, sc.fbos[i]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sc.images[i].image,
                           0);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return true;
}

bool createSession(App& a) {
  PFN_xrGetOpenGLESGraphicsRequirementsKHR getReq = nullptr;
  xrGetInstanceProcAddr(a.instance, "xrGetOpenGLESGraphicsRequirementsKHR",
                        reinterpret_cast<PFN_xrVoidFunction*>(&getReq));
  if (!getReq) return false;
  XrGraphicsRequirementsOpenGLESKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
  if (!xrOk(getReq(a.instance, a.system, &req), "graphics requirements")) return false;

  XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
  binding.display = a.display;
  binding.config = a.config;
  binding.context = a.context;
  XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
  sci.next = &binding;
  sci.systemId = a.system;
  if (!xrOk(xrCreateSession(a.instance, &sci, &a.session), "xrCreateSession")) return false;

  XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
  rs.poseInReferenceSpace = identityPose();
  rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
  if (!xrOk(xrCreateReferenceSpace(a.session, &rs, &a.local), "local space")) return false;
  rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
  if (!xrOk(xrCreateReferenceSpace(a.session, &rs, &a.view), "view space")) return false;

  // Colour format: sRGB if offered.
  uint32_t nf = 0;
  xrEnumerateSwapchainFormats(a.session, 0, &nf, nullptr);
  std::vector<int64_t> formats(nf);
  xrEnumerateSwapchainFormats(a.session, nf, &nf, formats.data());
  a.colorFormat = 0;
  for (int64_t f : formats)
    if (f == GL_SRGB8_ALPHA8) a.colorFormat = f;
  if (!a.colorFormat)
    for (int64_t f : formats)
      if (f == GL_RGBA8) a.colorFormat = f;
  if (!a.colorFormat && nf > 0) a.colorFormat = formats[0];

  uint32_t nv = 0;
  xrEnumerateViewConfigurationViews(a.instance, a.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                    0, &nv, nullptr);
  a.configViews.assign(nv, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
  xrEnumerateViewConfigurationViews(a.instance, a.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                    nv, &nv, a.configViews.data());
  a.views.assign(nv, {XR_TYPE_VIEW});
  a.eyes.resize(nv);
  for (uint32_t i = 0; i < nv; ++i) {
    // The replaced world is soft and blurry; 80% of the recommended resolution is plenty.
    int32_t w = static_cast<int32_t>(a.configViews[i].recommendedImageRectWidth * 0.8f);
    int32_t h = static_cast<int32_t>(a.configViews[i].recommendedImageRectHeight * 0.8f);
    if (!createSwapchain(a, a.eyes[i], w, h)) return false;
  }
  if (!createSwapchain(a, a.hud, 1024, 512)) return false;
  return true;
}

void tryCreateHandTrackers(App& a) {
  if (!a.handSupported || !a.xrCreateHandTrackerEXT_ || a.hands[0] != XR_NULL_HANDLE) return;
  if (a.clock < a.nextHandTry) return;
  a.nextHandTry = a.clock + 2.0;
  if (!a.bridge.hasPermission("android.permission.HAND_TRACKING")) return;
  for (int i = 0; i < 2; ++i) {
    XrHandTrackerCreateInfoEXT ci{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
    ci.hand = i == 0 ? XR_HAND_LEFT_EXT : XR_HAND_RIGHT_EXT;
    ci.handJointSet = XR_HAND_JOINT_SET_DEFAULT_EXT;
    if (XR_FAILED(a.xrCreateHandTrackerEXT_(a.session, &ci, &a.hands[i]))) {
      a.hands[i] = XR_NULL_HANDLE;
    }
  }
  if (a.hands[0] == XR_NULL_HANDLE || a.hands[1] == XR_NULL_HANDLE) {
    for (auto& h : a.hands) {
      if (h != XR_NULL_HANDLE) a.xrDestroyHandTrackerEXT_(h);
      h = XR_NULL_HANDLE;
    }
  } else {
    LOGI("hand trackers ready");
  }
}

void loadSpaces(App& a) {
  const char* files[3] = {"spaces/library.jpg", "spaces/window.jpg", "spaces/night.jpg"};
  for (int i = 0; i < 3; ++i) {
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (a.bridge.loadAsset(files[i], px, w, h)) {
      a.renderer.setSpaceTexture(i, px.data(), w, h);
    } else {
      LOGW("could not load %s", files[i]);
    }
  }
}

// ------------------------------------------------------------------ events

void handleSessionState(App& a, const XrEventDataSessionStateChanged& e) {
  a.state = e.state;
  LOGI("session state %d", static_cast<int>(e.state));
  switch (e.state) {
    case XR_SESSION_STATE_READY: {
      XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
      bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
      if (xrOk(xrBeginSession(a.session, &bi), "xrBeginSession")) a.sessionRunning = true;
      break;
    }
    case XR_SESSION_STATE_STOPPING:
      a.sessionRunning = false;
      xrEndSession(a.session);
      break;
    case XR_SESSION_STATE_EXITING:
    case XR_SESSION_STATE_LOSS_PENDING:
      a.sessionRunning = false;
      ANativeActivity_finish(a.android->activity);
      break;
    default: break;
  }
}

void pollXrEvents(App& a) {
  XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
  while (xrPollEvent(a.instance, &ev) == XR_SUCCESS) {
    if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
      handleSessionState(a, *reinterpret_cast<XrEventDataSessionStateChanged*>(&ev));
    } else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {
      ANativeActivity_finish(a.android->activity);
    }
    ev = {XR_TYPE_EVENT_DATA_BUFFER};
  }
}

// ------------------------------------------------------------------ per frame

/** Hand joints to world-space spheres (joints plus two in-between spheres per bone). */
void handSpheres(const XrHandJointLocationEXT* j, std::vector<float>& out) {
  auto valid = [&](int i) {
    return (j[i].locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) != 0;
  };
  auto push = [&](const XrVector3f& p, float r) {
    out.push_back(p.x);
    out.push_back(p.y);
    out.push_back(p.z);
    out.push_back(r);
  };
  for (int i = 0; i < XR_HAND_JOINT_COUNT_EXT; ++i) {
    if (valid(i)) push(j[i].pose.position, std::fmax(j[i].radius, 0.008f) * 1.15f);
  }
  // Finger chains: thumb 2..5, index 6..10, middle 11..15, ring 16..20, little 21..25.
  const int chains[5][2] = {{2, 5}, {6, 10}, {11, 15}, {16, 20}, {21, 25}};
  for (const auto& c : chains) {
    for (int i = c[0]; i < c[1]; ++i) {
      if (!valid(i) || !valid(i + 1)) continue;
      const XrVector3f& a = j[i].pose.position;
      const XrVector3f& b = j[i + 1].pose.position;
      float r = std::fmax(std::fmin(j[i].radius, j[i + 1].radius), 0.007f) * 1.15f;
      for (float t : {0.33f, 0.66f}) {
        XrVector3f p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
        push(p, r);
      }
    }
  }
  // Palm fill: wrist to each metacarpal.
  if (valid(XR_HAND_JOINT_WRIST_EXT)) {
    for (int m : {6, 11, 16, 21}) {
      if (!valid(m)) continue;
      const XrVector3f& a = j[XR_HAND_JOINT_WRIST_EXT].pose.position;
      const XrVector3f& b = j[m].pose.position;
      XrVector3f p{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
      push(p, 0.022f);
    }
  }
}

std::string hudSpec(App& a) {
  focus::Hud h = a.ctl.hud();
  char buf[1024];
  long fm = h.focusSec / 60, fs = h.focusSec % 60;
  const char* cam = a.camera.running() ? "on" : "off";
  std::snprintf(buf, sizeof(buf),
                "mode=%s\ncleared=%d\nfocus=%ld:%02ld\nheld=%d\npeeks=%d\ntoast=%s\ntoastAlpha=%.2f\n"
                "hint=%s\ncamera=%s\npassthrough=%s\npeek=%d\nsafety=%d\n",
                h.mode.c_str(), h.clearedPercent, fm, fs, h.held, h.peeks, h.toast.c_str(),
                h.toastAlpha, h.hint.c_str(), cam, a.passthroughByAlpha ? "on" : "off",
                a.ctl.peeking ? 1 : 0, a.ctl.safety ? 1 : 0);
  return buf;
}

void updateHud(App& a) {
  if (a.clock < a.nextHud) return;
  a.nextHud = a.clock + 0.2;
  std::string spec = hudSpec(a);
  if (spec == a.lastHudSpec) return;
  int w = 0, h = 0;
  if (!a.bridge.renderHud(spec, a.hudPixels, w, h) || w != a.hud.width || h != a.hud.height) return;
  a.lastHudSpec = spec;
  uint32_t idx = 0;
  XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
  if (XR_FAILED(xrAcquireSwapchainImage(a.hud.handle, &ai, &idx))) return;
  XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
  wi.timeout = XR_INFINITE_DURATION;
  xrWaitSwapchainImage(a.hud.handle, &wi);
  glBindTexture(GL_TEXTURE_2D, a.hud.images[idx].image);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, a.hudPixels.data());
  glBindTexture(GL_TEXTURE_2D, 0);
  XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
  xrReleaseSwapchainImage(a.hud.handle, &ri);
  a.hudReady = true;
}

void renderFrame(App& a) {
  XrFrameWaitInfo fwi{XR_TYPE_FRAME_WAIT_INFO};
  XrFrameState fs{XR_TYPE_FRAME_STATE};
  if (XR_FAILED(xrWaitFrame(a.session, &fwi, &fs))) return;
  XrFrameBeginInfo fbi{XR_TYPE_FRAME_BEGIN_INFO};
  if (XR_FAILED(xrBeginFrame(a.session, &fbi))) return;

  float dt = a.lastTime ? static_cast<float>((fs.predictedDisplayTime - a.lastTime) * 1e-9) : 0;
  a.lastTime = fs.predictedDisplayTime;
  a.clock += dt;

  // Head.
  focus::Inputs in;
  in.dt = dt;
  XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};
  if (XR_SUCCEEDED(xrLocateSpace(a.view, a.local, fs.predictedDisplayTime, &head))) {
    const XrSpaceLocationFlags need =
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    if ((head.locationFlags & need) == need) {
      in.headValid = true;
      in.head = toPose(head.pose);
    }
  }
  if (in.headValid) {
    float speed = (a.haveHead && dt > 0) ? xm::angleBetween(a.lastHead.q, in.head.q) / dt : 0;
    a.camera.setHeadSpeed(speed);
    a.lastHead = in.head;
    a.haveHead = true;
  }

  // Hands.
  tryCreateHandTrackers(a);
  std::vector<float> spheres;
  for (int i = 0; i < 2; ++i) {
    if (a.hands[i] == XR_NULL_HANDLE) continue;
    XrHandJointLocationEXT joints[XR_HAND_JOINT_COUNT_EXT];
    XrHandJointLocationsEXT locs{XR_TYPE_HAND_JOINT_LOCATIONS_EXT};
    locs.jointCount = XR_HAND_JOINT_COUNT_EXT;
    locs.jointLocations = joints;
    XrHandJointsLocateInfoEXT li{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT};
    li.baseSpace = a.local;
    li.time = fs.predictedDisplayTime;
    if (XR_FAILED(a.xrLocateHandJointsEXT_(a.hands[i], &li, &locs)) || !locs.isActive) continue;
    const XrHandJointLocationEXT& t = joints[XR_HAND_JOINT_THUMB_TIP_EXT];
    const XrHandJointLocationEXT& x = joints[XR_HAND_JOINT_INDEX_TIP_EXT];
    focus::Hand hand;
    if ((t.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) &&
        (x.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
      hand.tracked = true;
      float dx = t.pose.position.x - x.pose.position.x;
      float dy = t.pose.position.y - x.pose.position.y;
      float dz = t.pose.position.z - x.pose.position.z;
      hand.pinch = std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    (i == 0 ? in.left : in.right) = hand;
    handSpheres(joints, spheres);
  }

  // Camera: start once permitted, upload frames, feed motion to the controller.
  if (!a.camera.running() && a.clock >= a.nextCameraTry) {
    a.nextCameraTry = a.clock + 3.0;
    if (a.bridge.hasPermission("android.permission.CAMERA")) a.camera.start();
  }
  in.roomMotion = a.camera.motion();
  if (a.camera.running() && a.camera.takeFrame(a.camPixels)) {
    a.renderer.updateCamera(a.camPixels.data(), CameraFeed::kOutW, CameraFeed::kOutH);
  }

  a.ctl.update(in);
  updateHud(a);

  std::vector<XrCompositionLayerBaseHeader*> layers;
  XrCompositionLayerProjection proj{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
  std::vector<XrCompositionLayerProjectionView> projViews;
  XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};

  if (fs.shouldRender && a.rendererReady) {
    XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
    vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    vli.displayTime = fs.predictedDisplayTime;
    vli.space = a.local;
    XrViewState vs{XR_TYPE_VIEW_STATE};
    uint32_t nv = 0;
    bool viewsOk =
        XR_SUCCEEDED(xrLocateViews(a.session, &vli, &vs, static_cast<uint32_t>(a.views.size()), &nv,
                                   a.views.data())) &&
        (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) &&
        (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT);

    if (viewsOk) {
      SceneParams sp;
      sp.mode = a.ctl.mode;
      sp.envAlpha = a.passthroughByAlpha ? a.ctl.envAlpha : 0.0f;
      sp.sweep = a.ctl.sweep;
      sp.area = a.ctl.area;
      if (a.ctl.area.valid) {
        sp.sweepForward = xm::V3{-std::sin(a.ctl.area.yaw), 0, -std::cos(a.ctl.area.yaw)};
        sp.spaceYaw = a.ctl.area.yaw;
      } else if (in.headValid) {
        sp.sweepForward = xm::forward(in.head);
      }
      sp.cameraValid = a.camera.running();
      sp.camTanX = a.camera.tanHalfX();
      sp.camTanY = a.camera.tanHalfY();
      sp.camRotation = a.camera.rotationQuarterTurns();
      sp.time = static_cast<float>(a.clock);
      sp.encodeSrgb = a.colorFormat != GL_SRGB8_ALPHA8;
      sp.handSpheres.swap(spheres);

      projViews.resize(nv);
      for (uint32_t i = 0; i < nv; ++i) {
        Swapchain& sc = a.eyes[i];
        uint32_t idx = 0;
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        xrAcquireSwapchainImage(sc.handle, &ai, &idx);
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        xrWaitSwapchainImage(sc.handle, &wi);

        EyeView ev;
        ev.pose = toPose(a.views[i].pose);
        ev.view = xm::inverseRigid(xm::fromPose(ev.pose));
        const XrFovf& f = a.views[i].fov;
        ev.proj = xm::projection(f.angleLeft, f.angleRight, f.angleUp, f.angleDown, 0.05f, 100.0f);
        a.renderer.renderEye(sc.fbos[idx], sc.width, sc.height, ev, sp);

        XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        xrReleaseSwapchainImage(sc.handle, &ri);

        projViews[i] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        projViews[i].pose = a.views[i].pose;
        projViews[i].fov = a.views[i].fov;
        projViews[i].subImage.swapchain = sc.handle;
        projViews[i].subImage.imageRect.offset = {0, 0};
        projViews[i].subImage.imageRect.extent = {sc.width, sc.height};
        projViews[i].subImage.imageArrayIndex = 0;
      }
      proj.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
      proj.space = a.local;
      proj.viewCount = nv;
      proj.views = projViews.data();
      layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&proj));

      if (a.hudReady) {
        // Head-locked, low and to the left, turned to face the eye.
        XrPosef hp = identityPose();
        hp.position = {-0.26f, -0.20f, -0.95f};
        xm::V3 n = xm::normalize(xm::V3{0.26f, 0.20f, 0.95f});
        float yaw = std::atan2(n.x, n.z);
        float pitch = -std::asin(n.y);
        xm::Quat qy{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)};
        xm::Quat qx{std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
        xm::Quat q = xm::mul(qy, qx);
        hp.orientation = {q.x, q.y, q.z, q.w};
        quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        quad.space = a.view;
        quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quad.subImage.swapchain = a.hud.handle;
        quad.subImage.imageRect.offset = {0, 0};
        quad.subImage.imageRect.extent = {a.hud.width, a.hud.height};
        quad.subImage.imageArrayIndex = 0;
        quad.pose = hp;
        quad.size = {0.30f, 0.15f};
        layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&quad));
      }
    }
  }

  XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO};
  fei.displayTime = fs.predictedDisplayTime;
  fei.environmentBlendMode = a.blendMode;
  fei.layerCount = static_cast<uint32_t>(layers.size());
  fei.layers = layers.data();
  xrEndFrame(a.session, &fei);
}

void shutdown(App& a) {
  a.camera.stop();
  for (auto& h : a.hands) {
    if (h != XR_NULL_HANDLE && a.xrDestroyHandTrackerEXT_) a.xrDestroyHandTrackerEXT_(h);
    h = XR_NULL_HANDLE;
  }
  if (a.rendererReady) a.renderer.destroy();
  for (auto& sc : a.eyes) {
    if (!sc.fbos.empty()) glDeleteFramebuffers(static_cast<GLsizei>(sc.fbos.size()), sc.fbos.data());
    if (sc.handle != XR_NULL_HANDLE) xrDestroySwapchain(sc.handle);
  }
  if (!a.hud.fbos.empty())
    glDeleteFramebuffers(static_cast<GLsizei>(a.hud.fbos.size()), a.hud.fbos.data());
  if (a.hud.handle != XR_NULL_HANDLE) xrDestroySwapchain(a.hud.handle);
  if (a.local != XR_NULL_HANDLE) xrDestroySpace(a.local);
  if (a.view != XR_NULL_HANDLE) xrDestroySpace(a.view);
  if (a.session != XR_NULL_HANDLE) xrDestroySession(a.session);
  if (a.instance != XR_NULL_HANDLE) xrDestroyInstance(a.instance);
  if (a.display != EGL_NO_DISPLAY) {
    eglMakeCurrent(a.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (a.surface != EGL_NO_SURFACE) eglDestroySurface(a.display, a.surface);
    if (a.context != EGL_NO_CONTEXT) eglDestroyContext(a.display, a.context);
    eglTerminate(a.display);
  }
}

}  // namespace

void android_main(android_app* app) {
  App a;
  a.android = app;
  app->userData = &a;
  app->onAppCmd = handleCmd;
  app->activity->vm->AttachCurrentThread(&a.env, nullptr);

  bool ok = a.bridge.init(a.env, app->activity->clazz) && initEgl(a) && initLoader(a) &&
            createInstance(a) && createSession(a);
  if (ok) {
    a.rendererReady = a.renderer.init();
    if (a.rendererReady) loadSpaces(a);
  } else {
    LOGE("startup failed; finishing");
    ANativeActivity_finish(app->activity);
  }

  while (!app->destroyRequested) {
    for (;;) {
      int timeout = (!a.resumed && !a.sessionRunning && !app->destroyRequested) ? -1 : 0;
      int events = 0;
      android_poll_source* source = nullptr;
      int r = ALooper_pollOnce(timeout, nullptr, &events, reinterpret_cast<void**>(&source));
      if (r == ALOOPER_POLL_TIMEOUT || r == ALOOPER_POLL_ERROR) break;
      if (source) source->process(app, source);
      if (app->destroyRequested) break;
      if (r == ALOOPER_POLL_WAKE || r == ALOOPER_POLL_CALLBACK) {
        if (timeout == 0) break;
      }
    }
    if (!ok) continue;
    pollXrEvents(a);
    if (a.sessionRunning) {
      renderFrame(a);
    } else {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }

  shutdown(a);
  app->activity->vm->DetachCurrentThread();
}
