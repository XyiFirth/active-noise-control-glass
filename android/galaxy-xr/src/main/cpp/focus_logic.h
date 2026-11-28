// Platform-free behaviour of the Galaxy XR app: work area placement, hand gestures, modes,
// fades and safety. Header-only so it can be unit tested on the host (see src/test/cpp).
#pragma once

#include <cmath>
#include <cstdio>
#include <string>

#include "xr_math.h"

namespace focus {

using xm::Pose;
using xm::Quat;
using xm::V3;

enum class Mode { Library = 0, Window = 1, Night = 2, Frost = 3, Off = 4 };
constexpr int kModeCount = 5;

inline const char* modeName(Mode m) {
  switch (m) {
    case Mode::Library: return "Library";
    case Mode::Window: return "Window seat";
    case Mode::Night: return "Night study";
    case Mode::Frost: return "Frost";
    case Mode::Off: return "Off";
  }
  return "";
}

inline bool isSpace(Mode m) { return m == Mode::Library || m == Mode::Window || m == Mode::Night; }

/** The real-world region that stays visible: an upright box, rotated about Y only. */
struct WorkArea {
  V3 center;
  float yaw = 0;  // forward of the box is (-sin(yaw), 0, -cos(yaw))
  V3 half{0.6f, 0.4f, 0.45f};
  bool valid = false;

  V3 toLocal(V3 w) const {
    V3 d = w - center;
    float c = std::cos(yaw), s = std::sin(yaw);
    return {c * d.x - s * d.z, d.y, s * d.x + c * d.z};
  }

  /** Signed distance from a world point to the box surface (negative inside). */
  float sdf(V3 w) const {
    V3 p = toLocal(w);
    float qx = std::fabs(p.x) - half.x, qy = std::fabs(p.y) - half.y, qz = std::fabs(p.z) - half.z;
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, oz = qz > 0 ? qz : 0;
    float outside = std::sqrt(ox * ox + oy * oy + oz * oz);
    float inside = std::fmin(std::fmax(qx, std::fmax(qy, qz)), 0.0f);
    return outside + inside;
  }
};

/**
 * Seated desk defaults: the desk surface 50 cm below the eyes from 25 cm to 105 cm ahead, the back of
 * the work area rising to 4 cm above eye level (about the top of a monitor), 1.3 m wide.
 * The renderer opens two windows on this box: its bottom face (the desk) and its far face (the
 * screen and whatever stands on the desk). Rays that only pass through the box's sides or top do not
 * open it, so people beside or above the desk stay hidden.
 */
struct WorkAreaParams {
  float forward = 0.65f;  // box center, m in front of the eyes
  float down = 0.23f;     // box center, m below the eyes
  V3 size{1.3f, 0.54f, 0.8f};
};

/** Places the work area in front of where the head is looking (horizontal direction only). */
inline WorkArea placeWorkArea(const Pose& head, const WorkAreaParams& prm = WorkAreaParams()) {
  V3 f = xm::forward(head);
  f.y = 0;
  f = xm::normalize(f);
  if (xm::length(f) < 0.5f) f = V3{0, 0, -1};  // looking straight up or down
  WorkArea a;
  a.center = head.p + f * prm.forward + V3{0, -prm.down, 0};
  a.yaw = xm::yawOf(f);
  a.half = prm.size * 0.5f;
  a.valid = true;
  return a;
}

struct Hand {
  bool tracked = false;
  float pinch = 1.0f;  // thumb tip to index tip distance, m
};

/** Pinch with hysteresis; reports press, hold time and release. */
struct Pinch {
  bool down = false;
  float held = 0;
  bool pressed = false;   // this update
  bool released = false;  // this update
  float releasedAfter = 0;

  void update(const Hand& h, float dt) {
    pressed = released = false;
    bool was = down;
    if (!h.tracked) {
      down = false;
    } else if (!down && h.pinch < 0.018f) {
      down = true;
    } else if (down && h.pinch > 0.032f) {
      down = false;
    }
    if (down && !was) {
      pressed = true;
      held = 0;
    }
    if (down) held += dt;
    if (!down && was) {
      released = true;
      releasedAfter = held;
      held = 0;
    }
  }
};

struct Inputs {
  float dt = 0;
  bool headValid = false;
  Pose head;
  Hand left, right;
  /** Smoothed motion around the wearer from the camera, 0..1; negative when unavailable. */
  float roomMotion = -1;
};

struct Hud {
  std::string mode;
  std::string toast;
  float toastAlpha = 0;
  std::string hint;
  int held = 0;
  int peeks = 0;
  long focusSec = 0;
  int clearedPercent = 0;
};

class Controller {
 public:
  Mode mode = Mode::Library;
  WorkArea area;
  WorkAreaParams params;

  // Rendering outputs.
  float envAlpha = 0;  // opacity of the replaced world, 0 = full passthrough
  float sweep = 0;     // 0..1 put-on sweep from the edges inward
  bool peeking = false;
  bool safety = false;
  double focusSec = 0;
  int held = 0;
  int peeks = 0;
  double time = 0;

  void setMode(Mode m) {
    mode = m;
    toast(std::string(modeName(m)));
  }

  void nextMode() { setMode(static_cast<Mode>((static_cast<int>(mode) + 1) % kModeCount)); }

  void recenter(const Pose& head) {
    area = placeWorkArea(head, params);
    toast("Work area set");
  }

  void update(const Inputs& in) {
    float dt = in.dt > 0.1f ? 0.1f : (in.dt < 0 ? 0 : in.dt);
    time += dt;

    // Head steadiness, for initial placement.
    if (in.headValid) {
      float ang = haveLastHead_ ? xm::angleBetween(lastHead_.q, in.head.q) : 0;
      headSpeed_ = dt > 0 ? ang / dt : 0;
      lastHead_ = in.head;
      haveLastHead_ = true;
      if (!area.valid) {
        steady_ = headSpeed_ < 0.35f ? steady_ + dt : 0;
        if (steady_ > 1.5f) {
          area = placeWorkArea(in.head, params);
          toast("Focus on. Work area set");
        }
      }
    }

    // Gestures.
    left_.update(in.left, dt);
    right_.update(in.right, dt);
    bool both = left_.down && right_.down;
    if (both) {
      bothHeld_ += dt;
      comboUsed_ = true;
      if (bothHeld_ > 1.0f && !recentered_ && in.headValid) {
        recenter(in.head);
        recentered_ = true;
      }
    } else {
      bothHeld_ = 0;
      recentered_ = false;
    }
    if (!left_.down && !right_.down) {
      if (right_.released && !comboUsed_ && right_.releasedAfter > 0.4f &&
          right_.releasedAfter < 1.6f) {
        nextMode();
      }
      comboUsed_ = false;
    }
    bool wantPeek = left_.down && !right_.down && left_.held > 0.15f && !comboUsed_;
    if (wantPeek && !peeking) peeks++;
    peeking = wantPeek;

    // Room safety from camera motion.
    if (in.roomMotion >= 0) {
      motionHigh_ = in.roomMotion > 0.22f ? motionHigh_ + dt : 0;
      motionMid_ = in.roomMotion > 0.05f ? motionMid_ + dt : 0;
      if (motionHigh_ > 1.2f && !safety) {
        safety = true;
        safetyUntil_ = time + 4.0;
        toast("Someone nearby. Showing the room");
      }
      if (safety && motionHigh_ > 0) safetyUntil_ = time + 4.0;
      if (motionMid_ > 0.8f && !inMidEvent_ && !safety) {
        inMidEvent_ = true;
        held++;
        toast("Movement nearby, held back");
      }
      if (in.roomMotion < 0.025f) inMidEvent_ = false;
    }
    if (safety && time > safetyUntil_) safety = false;

    // Fades.
    bool active = area.valid && mode != Mode::Off;
    if (active && sweep < 1) sweep = std::fmin(1.0f, sweep + dt / 1.4f);
    if (!active) sweep = std::fmax(0.0f, sweep - dt / 0.6f);
    float target = active ? 1.0f : 0.0f;
    if (peeking) target = 0.0f;
    if (safety) target = std::fmin(target, 0.3f);
    float rate = target < envAlpha ? (peeking || safety ? 1 / 0.22f : 1 / 0.6f) : 1 / 0.8f;
    if (envAlpha < target) envAlpha = std::fmin(target, envAlpha + dt * rate);
    else envAlpha = std::fmax(target, envAlpha - dt * rate);

    if (active && !peeking && !safety && sweep >= 1) focusSec += dt;
    if (toastAlpha_ > 0) toastAlpha_ = std::fmax(0.0f, toastAlpha_ - dt / toastSec_);
  }

  Hud hud() const {
    Hud h;
    h.mode = modeName(mode);
    h.toast = toast_;
    h.toastAlpha = toastAlpha_ > 0.3f ? 1.0f : toastAlpha_ / 0.3f;
    h.held = held;
    h.peeks = peeks;
    h.focusSec = static_cast<long>(focusSec);
    h.clearedPercent = static_cast<int>(std::lround(envAlpha * sweep * 100.0f));
    if (!area.valid) h.hint = "Look at your desk and hold still";
    else if (time < 40) h.hint = "Pinch right: next space · Hold left pinch: peek · Both: re-center";
    return h;
  }

  bool leftPinching() const { return left_.down; }
  bool rightPinching() const { return right_.down; }

 private:
  void toast(const std::string& t) {
    toast_ = t;
    toastAlpha_ = 1.0f;
  }

  Pinch left_, right_;
  float bothHeld_ = 0;
  bool recentered_ = false;
  bool comboUsed_ = false;
  Pose lastHead_;
  bool haveLastHead_ = false;
  float headSpeed_ = 0;
  float steady_ = 0;
  float motionHigh_ = 0, motionMid_ = 0;
  bool inMidEvent_ = false;
  double safetyUntil_ = 0;
  std::string toast_;
  float toastAlpha_ = 0;
  float toastSec_ = 3.0f;
};

}  // namespace focus
