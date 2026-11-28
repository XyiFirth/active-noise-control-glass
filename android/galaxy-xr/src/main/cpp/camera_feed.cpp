#include "camera_feed.h"

#include <android/log.h>
#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadata.h>
#include <camera/NdkCaptureRequest.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

#define LOG_TAG "FocusXR"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

namespace {

double nowSec() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

/** Picks camera "0" if present (Android XR: main world-facing camera), else the first back camera. */
std::string chooseCamera(ACameraManager* mgr) {
  ACameraIdList* ids = nullptr;
  if (ACameraManager_getCameraIdList(mgr, &ids) != ACAMERA_OK || !ids) return "";
  std::string chosen;
  for (int i = 0; i < ids->numCameras; ++i) {
    if (std::strcmp(ids->cameraIds[i], "0") == 0) chosen = "0";
  }
  if (chosen.empty()) {
    for (int i = 0; i < ids->numCameras && chosen.empty(); ++i) {
      ACameraMetadata* meta = nullptr;
      if (ACameraManager_getCameraCharacteristics(mgr, ids->cameraIds[i], &meta) != ACAMERA_OK) {
        continue;
      }
      ACameraMetadata_const_entry e;
      if (ACameraMetadata_getConstEntry(meta, ACAMERA_LENS_FACING, &e) == ACAMERA_OK &&
          e.count > 0 && e.data.u8[0] != ACAMERA_LENS_FACING_FRONT) {
        chosen = ids->cameraIds[i];
      }
      ACameraMetadata_free(meta);
    }
  }
  if (chosen.empty() && ids->numCameras > 0) chosen = ids->cameraIds[0];
  ACameraManager_deleteCameraIdList(ids);
  return chosen;
}

}  // namespace

void CameraFeed::onImage(void* ctx, AImageReader* reader) {
  auto* self = static_cast<CameraFeed*>(ctx);
  AImage* image = nullptr;
  if (AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK || !image) return;
  self->process(image);
  AImage_delete(image);
}

void CameraFeed::onDisconnected(void* ctx, ACameraDevice*) {
  LOGW("camera disconnected");
  static_cast<CameraFeed*>(ctx)->running_ = false;
}

void CameraFeed::onError(void* ctx, ACameraDevice*, int err) {
  LOGW("camera error %d", err);
  static_cast<CameraFeed*>(ctx)->running_ = false;
}

void CameraFeed::onSessionClosed(void*, ACameraCaptureSession*) {}
void CameraFeed::onSessionReady(void*, ACameraCaptureSession*) {}
void CameraFeed::onSessionActive(void*, ACameraCaptureSession*) {}

bool CameraFeed::start() {
  if (running_) return true;
  manager_ = ACameraManager_create();
  if (!manager_) return false;
  std::string id = chooseCamera(manager_);
  if (id.empty()) {
    LOGW("no camera");
    stop();
    return false;
  }

  // Pick a small YUV output and read the field of view.
  int32_t bestW = 640, bestH = 480;
  ACameraMetadata* meta = nullptr;
  if (ACameraManager_getCameraCharacteristics(manager_, id.c_str(), &meta) == ACAMERA_OK) {
    ACameraMetadata_const_entry e;
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &e) ==
        ACAMERA_OK) {
      long bestScore = -1;
      for (uint32_t i = 0; i + 3 < e.count; i += 4) {
        int32_t fmt = e.data.i32[i], w = e.data.i32[i + 1], h = e.data.i32[i + 2];
        int32_t isInput = e.data.i32[i + 3];
        if (isInput || fmt != AIMAGE_FORMAT_YUV_420_888 || w < 320 || h < 240) continue;
        long score = std::labs(static_cast<long>(w) * h - 640L * 480L);
        if (bestScore < 0 || score < bestScore) {
          bestScore = score;
          bestW = w;
          bestH = h;
        }
      }
    }
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_ORIENTATION, &e) == ACAMERA_OK &&
        e.count > 0) {
      rotation_ = (e.data.i32[0] / 90) & 3;
    }
    ACameraMetadata_const_entry focal, phys;
    if (ACameraMetadata_getConstEntry(meta, ACAMERA_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, &focal) ==
            ACAMERA_OK &&
        focal.count > 0 &&
        ACameraMetadata_getConstEntry(meta, ACAMERA_SENSOR_INFO_PHYSICAL_SIZE, &phys) ==
            ACAMERA_OK &&
        phys.count >= 2 && focal.data.f[0] > 0) {
      float f = focal.data.f[0];
      float sw = phys.data.f[0], sh = phys.data.f[1];
      // The stream may crop the sensor to its own aspect ratio.
      float aspect = static_cast<float>(bestW) / bestH;
      if (sw / sh > aspect) sw = sh * aspect; else sh = sw / aspect;
      tanX_ = 0.5f * sw / f;
      tanY_ = 0.5f * sh / f;
    }
    ACameraMetadata_free(meta);
  }
  LOGI("camera %s %dx%d tan %.2f %.2f rot %d", id.c_str(), bestW, bestH, tanX_, tanY_, rotation_);

  if (AImageReader_new(bestW, bestH, AIMAGE_FORMAT_YUV_420_888, 3, &reader_) != AMEDIA_OK) {
    stop();
    return false;
  }
  AImageReader_ImageListener listener{this, &CameraFeed::onImage};
  AImageReader_setImageListener(reader_, &listener);
  ANativeWindow* window = nullptr;
  AImageReader_getWindow(reader_, &window);

  ACameraDevice_StateCallbacks devCb{this, &CameraFeed::onDisconnected, &CameraFeed::onError};
  camera_status_t st = ACameraManager_openCamera(manager_, id.c_str(), &devCb, &device_);
  if (st != ACAMERA_OK) {
    LOGW("openCamera failed %d", st);
    stop();
    return false;
  }
  ACaptureSessionOutputContainer_create(&outputs_);
  ACaptureSessionOutput_create(window, &output_);
  ACaptureSessionOutputContainer_add(outputs_, output_);
  ACameraOutputTarget_create(window, &target_);
  ACameraDevice_createCaptureRequest(device_, TEMPLATE_PREVIEW, &request_);
  ACaptureRequest_addTarget(request_, target_);
  ACameraCaptureSession_stateCallbacks sessCb{this, &CameraFeed::onSessionClosed,
                                              &CameraFeed::onSessionReady,
                                              &CameraFeed::onSessionActive};
  st = ACameraDevice_createCaptureSession(device_, outputs_, &sessCb, &session_);
  if (st != ACAMERA_OK) {
    LOGW("createCaptureSession failed %d", st);
    stop();
    return false;
  }
  running_ = true;
  st = ACameraCaptureSession_setRepeatingRequest(session_, nullptr, 1, &request_, nullptr);
  if (st != ACAMERA_OK) {
    LOGW("setRepeatingRequest failed %d", st);
    stop();
    return false;
  }
  return true;
}

void CameraFeed::stop() {
  running_ = false;
  if (session_) {
    ACameraCaptureSession_stopRepeating(session_);
    ACameraCaptureSession_close(session_);
    session_ = nullptr;
  }
  if (request_) {
    ACaptureRequest_free(request_);
    request_ = nullptr;
  }
  if (target_) {
    ACameraOutputTarget_free(target_);
    target_ = nullptr;
  }
  if (device_) {
    ACameraDevice_close(device_);
    device_ = nullptr;
  }
  if (outputs_) {
    if (output_) ACaptureSessionOutputContainer_remove(outputs_, output_);
    ACaptureSessionOutputContainer_free(outputs_);
    outputs_ = nullptr;
  }
  if (output_) {
    ACaptureSessionOutput_free(output_);
    output_ = nullptr;
  }
  if (reader_) {
    AImageReader_delete(reader_);
    reader_ = nullptr;
  }
  if (manager_) {
    ACameraManager_delete(manager_);
    manager_ = nullptr;
  }
  havePrev_ = false;
}

bool CameraFeed::takeFrame(std::vector<uint8_t>& rgba) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!fresh_) return false;
  rgba = rgba_;
  fresh_ = false;
  return true;
}

void CameraFeed::process(AImage* image) {
  int32_t w = 0, h = 0;
  AImage_getWidth(image, &w);
  AImage_getHeight(image, &h);
  uint8_t *yp = nullptr, *up = nullptr, *vp = nullptr;
  int yl = 0, ul = 0, vl = 0;
  int32_t yStride = 0, uvStride = 0, uvPixel = 1;
  if (AImage_getPlaneData(image, 0, &yp, &yl) != AMEDIA_OK ||
      AImage_getPlaneData(image, 1, &up, &ul) != AMEDIA_OK ||
      AImage_getPlaneData(image, 2, &vp, &vl) != AMEDIA_OK) {
    return;
  }
  AImage_getPlaneRowStride(image, 0, &yStride);
  AImage_getPlaneRowStride(image, 1, &uvStride);
  AImage_getPlanePixelStride(image, 1, &uvPixel);
  if (w <= 0 || h <= 0) return;

  std::vector<uint8_t> out(kOutW * kOutH * 4);
  for (int oy = 0; oy < kOutH; ++oy) {
    int y0 = oy * h / kOutH, y1 = std::max(y0 + 1, (oy + 1) * h / kOutH);
    for (int ox = 0; ox < kOutW; ++ox) {
      int x0 = ox * w / kOutW, x1 = std::max(x0 + 1, (ox + 1) * w / kOutW);
      // Average luma on a sparse 2x2-step grid inside the block.
      int sum = 0, n = 0;
      for (int y = y0; y < y1; y += 2) {
        const uint8_t* row = yp + static_cast<size_t>(y) * yStride;
        for (int x = x0; x < x1; x += 2) {
          sum += row[x];
          n++;
        }
      }
      float Y = static_cast<float>(sum) / n;
      int cx = ((x0 + x1) / 2) / 2, cy = ((y0 + y1) / 2) / 2;
      size_t ci = static_cast<size_t>(cy) * uvStride + static_cast<size_t>(cx) * uvPixel;
      float U = (ci < static_cast<size_t>(ul) ? up[ci] : 128) - 128.0f;
      float V = (ci < static_cast<size_t>(vl) ? vp[ci] : 128) - 128.0f;
      float r = Y + 1.402f * V, g = Y - 0.344f * U - 0.714f * V, b = Y + 1.772f * U;
      uint8_t* o = &out[(static_cast<size_t>(oy) * kOutW + ox) * 4];
      o[0] = static_cast<uint8_t>(std::clamp(r, 0.0f, 255.0f));
      o[1] = static_cast<uint8_t>(std::clamp(g, 0.0f, 255.0f));
      o[2] = static_cast<uint8_t>(std::clamp(b, 0.0f, 255.0f));
      o[3] = 255;
      if ((ox & 1) == 0 && (oy & 1) == 0) {
        lum_[(oy / 2) * kMw + ox / 2] = static_cast<uint8_t>(std::clamp(Y, 0.0f, 255.0f));
      }
    }
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    rgba_.swap(out);
    fresh_ = true;
  }
  updateMotion(nowSec());
}

void CameraFeed::updateMotion(double t) {
  double dt = lastT_ < 0 ? 0 : std::min(0.5, t - lastT_);
  lastT_ = t;
  float raw = 0;
  bool turning = headSpeed_.load() > 0.35f;
  if (havePrev_ && !turning) {
    // Small global shift search (residual head motion), then count changed pixels outside an
    // ellipse around the lower middle of the view (the desk and the wearer's hands).
    const int R = 3;
    int bx = 0, by = 0;
    long best = -1;
    for (int dy = -R; dy <= R; ++dy) {
      for (int dx = -R; dx <= R; ++dx) {
        long sad = 0;
        for (int y = R; y < kMh - R; y += 2) {
          for (int x = R; x < kMw - R; x += 2) {
            sad += std::abs(lum_[y * kMw + x] - prev_[(y - dy) * kMw + x - dx]);
          }
        }
        sad += (std::abs(dx) + std::abs(dy)) * 20;
        if (best < 0 || sad < best) {
          best = sad;
          bx = dx;
          by = dy;
        }
      }
    }
    int moving = 0, total = 0;
    for (int y = R; y < kMh - R; ++y) {
      for (int x = R; x < kMw - R; ++x) {
        float ex = (x + 0.5f - kMw * 0.5f) / (kMw * 0.34f);
        float ey = (y + 0.5f - kMh * 0.62f) / (kMh * 0.42f);
        if (ex * ex + ey * ey <= 1.0f) continue;
        total++;
        int d = std::abs(lum_[y * kMw + x] - prev_[(y - by) * kMw + x - bx]);
        if (d > 22) moving++;
      }
    }
    raw = total > 0 ? static_cast<float>(moving) / total : 0;
  }
  float m = motion_.load();
  if (dt > 0) {
    float tau = raw > m ? 0.3f : 1.5f;
    m += (raw - m) * static_cast<float>(1.0 - std::exp(-dt / tau));
  }
  motion_.store(m);
  prev_.swap(lum_);
  havePrev_ = true;
}
