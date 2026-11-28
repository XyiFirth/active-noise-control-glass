// World-facing camera of the headset (Camera2 NDK, camera id "0" on Android XR).
// Gives a small blurred colour image for Frost mode and a motion level for safety.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct ACameraManager;
struct ACameraDevice;
struct ACameraCaptureSession;
struct ACaptureRequest;
struct ACameraOutputTarget;
struct ACaptureSessionOutput;
struct ACaptureSessionOutputContainer;
struct AImageReader;
struct AImage;

class CameraFeed {
 public:
  static constexpr int kOutW = 160;
  static constexpr int kOutH = 120;

  bool start();
  void stop();
  bool running() const { return running_; }

  /** Copies the newest RGBA frame if one arrived since the last call. */
  bool takeFrame(std::vector<uint8_t>& rgba);

  /** Smoothed share of the view that moved (outside the desk region), 0..1; -1 if not running. */
  float motion() const { return running_ ? motion_.load() : -1.0f; }

  /** Head angular speed in rad/s; frames are ignored for motion while the head turns. */
  void setHeadSpeed(float radPerSec) { headSpeed_.store(radPerSec); }

  float tanHalfX() const { return tanX_; }
  float tanHalfY() const { return tanY_; }
  int rotationQuarterTurns() const { return rotation_; }

  // Camera2 callbacks (static trampolines).
  static void onImage(void* ctx, AImageReader* reader);
  static void onDisconnected(void* ctx, ACameraDevice* dev);
  static void onError(void* ctx, ACameraDevice* dev, int err);
  static void onSessionClosed(void* ctx, ACameraCaptureSession* s);
  static void onSessionReady(void* ctx, ACameraCaptureSession* s);
  static void onSessionActive(void* ctx, ACameraCaptureSession* s);

 private:
  void process(AImage* image);
  void updateMotion(double t);

  ACameraManager* manager_ = nullptr;
  ACameraDevice* device_ = nullptr;
  ACameraCaptureSession* session_ = nullptr;
  ACaptureRequest* request_ = nullptr;
  ACameraOutputTarget* target_ = nullptr;
  ACaptureSessionOutput* output_ = nullptr;
  ACaptureSessionOutputContainer* outputs_ = nullptr;
  AImageReader* reader_ = nullptr;
  std::atomic<bool> running_{false};

  float tanX_ = 1.0f, tanY_ = 0.75f;
  int rotation_ = 0;

  std::mutex mutex_;
  std::vector<uint8_t> rgba_ = std::vector<uint8_t>(kOutW * kOutH * 4);
  bool fresh_ = false;

  // Motion (camera thread only).
  static constexpr int kMw = 80, kMh = 60;
  std::vector<uint8_t> lum_ = std::vector<uint8_t>(kMw * kMh);
  std::vector<uint8_t> prev_ = std::vector<uint8_t>(kMw * kMh);
  bool havePrev_ = false;
  double lastT_ = -1;
  std::atomic<float> motion_{0.0f};
  std::atomic<float> headSpeed_{0.0f};
};
