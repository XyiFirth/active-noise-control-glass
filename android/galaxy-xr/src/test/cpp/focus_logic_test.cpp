// Host unit tests for focus_logic.h:  g++ -std=c++17 -I../../main/cpp focus_logic_test.cpp
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "focus_logic.h"

using namespace focus;

static int failures = 0;
#define CHECK(c)                                                    \
  do {                                                              \
    if (!(c)) {                                                     \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);      \
      failures++;                                                   \
    }                                                               \
  } while (0)

static Quat yawQuat(float yaw) { return Quat{0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}; }

static Inputs still(float dt = 1.0f / 72) {
  Inputs in;
  in.dt = dt;
  in.headValid = true;
  in.head.p = V3{0, 1.2f, 0};
  in.head.q = Quat{};
  return in;
}

static void run(Controller& c, Inputs in, float seconds) {
  int n = static_cast<int>(seconds / in.dt);
  for (int i = 0; i < n; ++i) c.update(in);
}

static void testPlacement() {
  // Looking along -Z: box ahead and below.
  WorkArea a = placeWorkArea(Pose{Quat{}, V3{0, 1.2f, 0}});
  CHECK(a.valid);
  CHECK(std::fabs(a.center.x) < 1e-4f);
  CHECK(std::fabs(a.center.z + 0.65f) < 1e-4f);
  CHECK(std::fabs(a.center.y - 0.97f) < 1e-4f);
  CHECK(std::fabs(a.yaw) < 1e-4f);
  // Turned 90 degrees left (+yaw): forward is -X.
  WorkArea b = placeWorkArea(Pose{yawQuat(1.5707963f), V3{0, 1.2f, 0}});
  CHECK(std::fabs(b.center.x + 0.65f) < 1e-3f);
  CHECK(std::fabs(b.center.z) < 1e-3f);
  // A point 0.3 m further ahead of the box center is inside; 1 m to the side is outside.
  CHECK(b.sdf(V3{-0.65f - 0.3f, 0.97f, 0}) < 0);
  CHECK(b.sdf(V3{-0.65f, 0.97f, 1.0f}) > 0.3f);
}

static void testStartupSweep() {
  Controller c;
  run(c, still(), 1.0f);
  CHECK(!c.area.valid);
  CHECK(c.envAlpha == 0);
  run(c, still(), 1.0f);
  CHECK(c.area.valid);
  run(c, still(), 2.0f);
  CHECK(c.sweep >= 1.0f);
  CHECK(c.envAlpha > 0.99f);
  CHECK(c.focusSec > 0);
}

static void pinch(Inputs& in, bool left, bool right) {
  in.left.tracked = in.right.tracked = true;
  in.left.pinch = left ? 0.01f : 0.06f;
  in.right.pinch = right ? 0.01f : 0.06f;
}

static void testModeCycleAndPeek() {
  Controller c;
  run(c, still(), 4.0f);
  CHECK(c.mode == Mode::Library);
  Inputs in = still();
  pinch(in, false, true);
  run(c, in, 0.7f);
  pinch(in, false, false);
  run(c, in, 0.1f);
  CHECK(c.mode == Mode::Window);
  // A quick tap does nothing.
  pinch(in, false, true);
  run(c, in, 0.2f);
  pinch(in, false, false);
  run(c, in, 0.1f);
  CHECK(c.mode == Mode::Window);
  // Peek with the left hand.
  pinch(in, true, false);
  run(c, in, 0.6f);
  CHECK(c.peeking);
  CHECK(c.envAlpha < 0.05f);
  CHECK(c.peeks == 1);
  pinch(in, false, false);
  run(c, in, 1.2f);
  CHECK(!c.peeking);
  CHECK(c.envAlpha > 0.99f);
}

static void testRecenterDoesNotChangeMode() {
  Controller c;
  run(c, still(), 4.0f);
  Inputs in = still();
  in.head.q = yawQuat(0.8f);
  pinch(in, true, true);
  run(c, in, 1.3f);
  pinch(in, false, false);
  run(c, in, 0.2f);
  CHECK(c.mode == Mode::Library);
  CHECK(std::fabs(c.area.yaw - 0.8f) < 1e-3f);
}

static void testSafetyLift() {
  Controller c;
  run(c, still(), 4.0f);
  Inputs in = still();
  in.roomMotion = 0.08f;
  run(c, in, 1.0f);
  CHECK(c.held == 1);
  CHECK(!c.safety);
  in.roomMotion = 0.4f;
  run(c, in, 1.5f);
  CHECK(c.safety);
  CHECK(c.envAlpha <= 0.31f);
  in.roomMotion = 0.0f;
  run(c, in, 5.0f);
  CHECK(!c.safety);
  CHECK(c.envAlpha > 0.99f);
}

static void testOffMode() {
  Controller c;
  run(c, still(), 4.0f);
  c.setMode(Mode::Off);
  run(c, still(), 1.0f);
  CHECK(c.envAlpha == 0);
}

static bool nearIdentity(const xm::M4& m) {
  for (int i = 0; i < 16; ++i) {
    float want = (i % 5 == 0) ? 1.0f : 0.0f;
    if (std::fabs(m.m[i] - want) > 1e-4f) return false;
  }
  return true;
}

static void testMath() {
  xm::Pose p{yawQuat(0.7f), V3{0.3f, 1.4f, -0.2f}};
  xm::M4 m = xm::fromPose(p);
  CHECK(nearIdentity(xm::mul(xm::inverseRigid(m), m)));
  xm::M4 proj = xm::projection(-0.9f, 0.8f, 0.85f, -0.95f, 0.05f, 100.0f);
  CHECK(nearIdentity(xm::mul(xm::inverse(proj), proj)));
  // A point straight ahead of the pose lands in the middle of clip space (symmetric FOV).
  xm::M4 sym = xm::projection(-0.8f, 0.8f, 0.8f, -0.8f, 0.05f, 100.0f);
  xm::M4 vp = xm::mul(sym, xm::inverseRigid(m));
  V3 ahead = p.p + xm::forward(p) * 2.0f;
  float x = vp.m[0] * ahead.x + vp.m[4] * ahead.y + vp.m[8] * ahead.z + vp.m[12];
  float w = vp.m[3] * ahead.x + vp.m[7] * ahead.y + vp.m[11] * ahead.z + vp.m[15];
  CHECK(w > 1.9f && w < 2.1f);
  CHECK(std::fabs(x / w) < 1e-4f);
  // rotate() agrees with the matrix.
  V3 r = xm::rotate(p.q, V3{1, 0, 0});
  CHECK(std::fabs(r.x - m.m[0]) < 1e-5f && std::fabs(r.z - m.m[2]) < 1e-5f);
}

int main() {
  testMath();
  testPlacement();
  testStartupSweep();
  testModeCycleAndPeek();
  testRecenterDoesNotChangeMode();
  testSafetyLift();
  testOffMode();
  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("focus_logic: all tests passed\n");
  return 0;
}
