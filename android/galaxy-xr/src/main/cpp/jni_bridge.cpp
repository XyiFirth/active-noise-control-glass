#include "jni_bridge.h"

#include <android/bitmap.h>
#include <android/log.h>

#include <cstring>

#define LOG_TAG "FocusXR"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {
bool clearException(JNIEnv* env) {
  if (env->ExceptionCheck()) {
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
  }
  return false;
}
}  // namespace

bool JniBridge::init(JNIEnv* env, jobject activity) {
  env_ = env;
  activity_ = activity;
  jclass cls = env->GetObjectClass(activity);
  hasPermission_ = env->GetMethodID(cls, "hasPermission", "(Ljava/lang/String;)Z");
  loadAsset_ = env->GetMethodID(cls, "loadAsset", "(Ljava/lang/String;)Landroid/graphics/Bitmap;");
  renderHud_ = env->GetMethodID(cls, "renderHud", "(Ljava/lang/String;)Landroid/graphics/Bitmap;");
  env->DeleteLocalRef(cls);
  if (clearException(env) || !hasPermission_ || !loadAsset_ || !renderHud_) {
    LOGE("FocusXrActivity methods not found");
    return false;
  }
  return true;
}

bool JniBridge::hasPermission(const char* permission) {
  if (!env_ || !hasPermission_) return false;
  jstring s = env_->NewStringUTF(permission);
  jboolean r = env_->CallBooleanMethod(activity_, hasPermission_, s);
  env_->DeleteLocalRef(s);
  if (clearException(env_)) return false;
  return r == JNI_TRUE;
}

bool JniBridge::copyBitmap(jobject bitmap, std::vector<uint8_t>& rgba, int& w, int& h) {
  if (!bitmap) return false;
  AndroidBitmapInfo info;
  if (AndroidBitmap_getInfo(env_, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888) {
    env_->DeleteLocalRef(bitmap);
    return false;
  }
  void* pixels = nullptr;
  if (AndroidBitmap_lockPixels(env_, bitmap, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS) {
    env_->DeleteLocalRef(bitmap);
    return false;
  }
  w = static_cast<int>(info.width);
  h = static_cast<int>(info.height);
  rgba.resize(static_cast<size_t>(w) * h * 4);
  const uint8_t* src = static_cast<const uint8_t*>(pixels);
  for (int y = 0; y < h; ++y) {
    std::memcpy(rgba.data() + static_cast<size_t>(y) * w * 4, src + static_cast<size_t>(y) * info.stride,
                static_cast<size_t>(w) * 4);
  }
  AndroidBitmap_unlockPixels(env_, bitmap);
  env_->DeleteLocalRef(bitmap);
  return true;
}

bool JniBridge::loadAsset(const char* path, std::vector<uint8_t>& rgba, int& w, int& h) {
  if (!env_ || !loadAsset_) return false;
  jstring s = env_->NewStringUTF(path);
  jobject bmp = env_->CallObjectMethod(activity_, loadAsset_, s);
  env_->DeleteLocalRef(s);
  if (clearException(env_)) return false;
  return copyBitmap(bmp, rgba, w, h);
}

bool JniBridge::renderHud(const std::string& spec, std::vector<uint8_t>& rgba, int& w, int& h) {
  if (!env_ || !renderHud_) return false;
  jstring s = env_->NewStringUTF(spec.c_str());
  jobject bmp = env_->CallObjectMethod(activity_, renderHud_, s);
  env_->DeleteLocalRef(s);
  if (clearException(env_)) return false;
  return copyBitmap(bmp, rgba, w, h);
}
