// Calls into FocusXrActivity (Kotlin) for things that are easier on the Java side:
// runtime permissions, image decoding and text rendering for the HUD.
#pragma once

#include <jni.h>

#include <cstdint>
#include <string>
#include <vector>

class JniBridge {
 public:
  bool init(JNIEnv* env, jobject activity);

  bool hasPermission(const char* permission);

  /** Decodes an asset (JPEG/PNG) to RGBA8. */
  bool loadAsset(const char* path, std::vector<uint8_t>& rgba, int& w, int& h);

  /** Draws the HUD from a key=value spec into RGBA8 (premultiplied). */
  bool renderHud(const std::string& spec, std::vector<uint8_t>& rgba, int& w, int& h);

 private:
  bool copyBitmap(jobject bitmap, std::vector<uint8_t>& rgba, int& w, int& h);

  JNIEnv* env_ = nullptr;
  jobject activity_ = nullptr;
  jmethodID hasPermission_ = nullptr;
  jmethodID loadAsset_ = nullptr;
  jmethodID renderHud_ = nullptr;
};
