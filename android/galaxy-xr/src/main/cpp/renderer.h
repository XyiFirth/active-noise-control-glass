// OpenGL ES 3 renderer for one eye: the replaced world, then soft holes that let passthrough
// show through (the work area and the wearer's hands).
#pragma once

#include <GLES3/gl3.h>

#include <vector>

#include "focus_logic.h"
#include "xr_math.h"

struct EyeView {
  xm::M4 view;      // world -> eye
  xm::M4 proj;      // eye -> clip
  xm::Pose pose;    // eye pose in world
};

struct SceneParams {
  focus::Mode mode = focus::Mode::Library;
  float envAlpha = 0;
  float sweep = 0;
  xm::V3 sweepForward{0, 0, -1};  // direction the put-on sweep closes toward
  float spaceYaw = 0;             // rotates the study space so its center faces the desk
  focus::WorkArea area;
  bool cameraValid = false;
  float camTanX = 1.0f, camTanY = 0.75f;
  int camRotation = 0;  // quarter turns
  float time = 0;
  bool encodeSrgb = false;  // render target is linear RGBA8: encode in the shader
  std::vector<float> handSpheres;  // xyzr per sphere, world space
};

class Renderer {
 public:
  bool init();
  void destroy();

  /** RGBA8 pixels in sRGB. Index: 0 library, 1 window, 2 night. */
  void setSpaceTexture(int index, const uint8_t* rgba, int w, int h);
  void updateCamera(const uint8_t* rgba, int w, int h);

  void renderEye(GLuint fbo, int width, int height, const EyeView& eye, const SceneParams& s);

 private:
  GLuint envProg_ = 0, boxProg_ = 0, handProg_ = 0;
  GLuint emptyVao_ = 0;
  GLuint boxVao_ = 0, boxVbo_ = 0, boxIbo_ = 0;
  GLuint handVao_ = 0, handQuadVbo_ = 0, handInstVbo_ = 0;
  GLuint spaceTex_[3] = {0, 0, 0};
  GLuint camTex_ = 0;
  int camW_ = 0, camH_ = 0;
  GLuint whiteTex_ = 0;

  // Uniform locations.
  struct {
    GLint invViewProj, viewRot, mode, space, cam, alpha, sweep, fwd, yaw, time, camValid, camTan,
        camRot, encode;
  } envU_{};
  struct {
    GLint viewProj, boxToWorld, outer, worldToBox, eye, half, feather, strength;
  } boxU_{};
  struct {
    GLint view, proj, feather, strength;
  } handU_{};
};
