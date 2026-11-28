#include "renderer.h"

#include <android/log.h>

#include <cmath>
#include <cstring>

#define LOG_TAG "FocusXR"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

// ------------------------------------------------------------------ shaders

const char* kEnvVs = R"(#version 300 es
out vec2 vNdc;
void main() {
  vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
  vNdc = p;
  gl_Position = vec4(p, 0.0, 1.0);
}
)";

// The replaced world. Study spaces wrap a defocused room plate around the wearer: four mirrored
// copies of 90 degrees each, between -9 and +22 degrees of elevation, with ceiling and floor
// colours taken from heavily mip-mapped rows of the same plate. Frost shows the world camera
// blurred, or a plain haze without camera access.
const char* kEnvFs = R"(#version 300 es
precision highp float;
in vec2 vNdc;
out vec4 oColor;
uniform mat4 uInvViewProj;
uniform mat3 uViewRot;
uniform int uMode;
uniform sampler2D uSpace;
uniform sampler2D uCam;
uniform float uAlpha;
uniform float uSweep;
uniform vec3 uFwd;
uniform float uYaw;
uniform float uTime;
uniform int uCamValid;
uniform vec2 uCamTan;
uniform int uCamRot;
uniform int uEncode;

const float PI = 3.14159265;
const float EL_TOP = 0.384;
const float EL_BOT = -0.157;

vec3 srgbEncode(vec3 c) {
  vec3 lo = c * 12.92;
  vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
  return mix(lo, hi, step(vec3(0.0031308), c));
}

float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }

vec3 spaceColor(vec3 d) {
  float az = atan(d.x, -d.z) + uYaw;
  float el = asin(clamp(d.y, -1.0, 1.0));
  float u = az / (0.5 * PI) + 0.5;
  float k = floor(u);
  float f = u - k;
  if (mod(k, 2.0) > 0.5) f = 1.0 - f;
  float v = (EL_TOP - el) / (EL_TOP - EL_BOT);
  vec3 band = textureLod(uSpace, vec2(f, clamp(v, 0.003, 0.997)), 0.0).rgb;
  vec3 top = textureLod(uSpace, vec2(f, 0.03), 5.0).rgb;
  vec3 bot = textureLod(uSpace, vec2(f, 0.97), 5.0).rgb;
  vec3 ceilc = top * mix(0.85, 0.32, smoothstep(EL_TOP, 1.45, el));
  vec3 floorc = bot * mix(0.9, 0.4, smoothstep(EL_BOT, -1.35, el));
  vec3 c = band;
  c = mix(c, ceilc, smoothstep(EL_TOP - 0.06, EL_TOP + 0.03, el));
  c = mix(c, floorc, smoothstep(EL_BOT + 0.06, EL_BOT - 0.03, el));
  return c;
}

vec3 frostColor(vec3 d) {
  vec3 haze = mix(vec3(0.50, 0.54, 0.60), vec3(0.72, 0.75, 0.80), smoothstep(-0.6, 0.6, d.y));
  if (uCamValid == 0) return haze;
  vec3 v = uViewRot * d;
  if (v.z > -0.1) return haze * 0.8;
  vec2 t = v.xy / -v.z;
  vec2 uv = 0.5 + 0.5 * t / uCamTan;
  uv.y = 1.0 - uv.y;
  if (uCamRot == 1) uv = vec2(uv.y, 1.0 - uv.x);
  else if (uCamRot == 2) uv = vec2(1.0) - uv;
  else if (uCamRot == 3) uv = vec2(1.0 - uv.y, uv.x);
  vec2 px = 1.0 / vec2(textureSize(uCam, 0));
  vec3 s = vec3(0.0);
  float wsum = 0.0;
  for (int i = -2; i <= 2; i++) {
    for (int j = -2; j <= 2; j++) {
      float w = exp(-float(i * i + j * j) / 4.0);
      s += textureLod(uCam, clamp(uv + vec2(float(i), float(j)) * px * 1.5, 0.0, 1.0), 0.0).rgb * w;
      wsum += w;
    }
  }
  vec3 cam = s / wsum;
  float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
  cam = mix(haze * 0.8, cam, smoothstep(-0.02, 0.08, edge));
  return mix(cam, haze, 0.2);
}

void main() {
  vec4 w = uInvViewProj * vec4(vNdc, 1.0, 1.0);
  vec3 d = normalize(w.xyz / w.w);
  vec3 c = (uMode == 3) ? frostColor(d) : spaceColor(d);
  // Put-on sweep: the replaced world closes in from behind toward the desk.
  float th = acos(clamp(dot(d, uFwd), -1.0, 1.0));
  float edgeAngle = mix(PI + 0.4, 0.0, uSweep);
  float m = smoothstep(edgeAngle - 0.35, edgeAngle + 0.05, th);
  float a = uAlpha * m * ((uMode == 3 && uCamValid == 0) ? 0.94 : 1.0);
  c += (hash(gl_FragCoord.xy + vec2(uTime)) - 0.5) / 255.0;
  c = max(c, vec3(0.0));
  if (uEncode == 1) c = srgbEncode(c);
  oColor = vec4(c * a, a);
}
)";

const char* kBoxVs = R"(#version 300 es
layout(location = 0) in vec2 aUv;
uniform mat4 uViewProj;
uniform mat4 uQuadToWorld;
uniform vec2 uExtent;
out vec2 vLocal;
void main() {
  vLocal = aUv * uExtent;
  gl_Position = uViewProj * (uQuadToWorld * vec4(vLocal, 0.0, 1.0));
}
)";

// Soft window on one face of the work area (the desk surface or the back of the desk). Fully open
// inside the face rectangle, fading out over uFeather metres around it.
const char* kBoxFs = R"(#version 300 es
precision highp float;
in vec2 vLocal;
out vec4 oColor;
uniform vec2 uHalf;
uniform float uFeather;
uniform float uStrength;
void main() {
  vec2 q = abs(vLocal) - uHalf;
  float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
  float hole = 1.0 - smoothstep(0.0, uFeather, d);
  if (hole <= 0.0) discard;
  oColor = vec4(0.0, 0.0, 0.0, hole * uStrength);
}
)";

const char* kHandVs = R"(#version 300 es
layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 aSphere;
uniform mat4 uView;
uniform mat4 uProj;
uniform float uFeather;
out vec3 vCenter;
out vec3 vPos;
out float vRadius;
void main() {
  vec3 c = (uView * vec4(aSphere.xyz, 1.0)).xyz;
  float r = (aSphere.w + uFeather) * 1.6;
  vec3 p = c + vec3(aCorner * r, 0.0);
  vCenter = c;
  vPos = p;
  vRadius = aSphere.w;
  gl_Position = uProj * vec4(p, 1.0);
}
)";

// Soft round hole per hand joint: distance from the sphere to the eye ray.
const char* kHandFs = R"(#version 300 es
precision highp float;
in vec3 vCenter;
in vec3 vPos;
in float vRadius;
out vec4 oColor;
uniform float uFeather;
uniform float uStrength;
void main() {
  vec3 rd = normalize(vPos);
  float t = max(dot(vCenter, rd), 0.0);
  float d = length(vCenter - rd * t) - vRadius;
  float hole = 1.0 - smoothstep(0.0, uFeather, d);
  if (hole <= 0.0) discard;
  oColor = vec4(0.0, 0.0, 0.0, hole * uStrength);
}
)";

GLuint compile(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    LOGE("shader compile failed: %s", log);
    glDeleteShader(s);
    return 0;
  }
  return s;
}

GLuint link(const char* vs, const char* fs) {
  GLuint v = compile(GL_VERTEX_SHADER, vs);
  GLuint f = compile(GL_FRAGMENT_SHADER, fs);
  if (!v || !f) return 0;
  GLuint p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetProgramInfoLog(p, sizeof(log), nullptr, log);
    LOGE("program link failed: %s", log);
    glDeleteProgram(p);
    return 0;
  }
  return p;
}

void mat3FromView(const xm::M4& v, float out[9]) {
  // Upper-left 3x3, column-major.
  out[0] = v.m[0];
  out[1] = v.m[1];
  out[2] = v.m[2];
  out[3] = v.m[4];
  out[4] = v.m[5];
  out[5] = v.m[6];
  out[6] = v.m[8];
  out[7] = v.m[9];
  out[8] = v.m[10];
}

xm::M4 rotationOnly(const xm::M4& v) {
  xm::M4 r = v;
  r.m[12] = r.m[13] = r.m[14] = 0;
  return r;
}

xm::M4 boxToWorld(const focus::WorkArea& a) {
  // Rotation about Y by yaw, then translation to the center.
  float c = std::cos(a.yaw), s = std::sin(a.yaw);
  xm::M4 m = xm::identity();
  m.m[0] = c;
  m.m[2] = -s;
  m.m[8] = s;
  m.m[10] = c;
  m.m[12] = a.center.x;
  m.m[13] = a.center.y;
  m.m[14] = a.center.z;
  return m;
}

}  // namespace

bool Renderer::init() {
  envProg_ = link(kEnvVs, kEnvFs);
  boxProg_ = link(kBoxVs, kBoxFs);
  handProg_ = link(kHandVs, kHandFs);
  if (!envProg_ || !boxProg_ || !handProg_) return false;

  envU_.invViewProj = glGetUniformLocation(envProg_, "uInvViewProj");
  envU_.viewRot = glGetUniformLocation(envProg_, "uViewRot");
  envU_.mode = glGetUniformLocation(envProg_, "uMode");
  envU_.space = glGetUniformLocation(envProg_, "uSpace");
  envU_.cam = glGetUniformLocation(envProg_, "uCam");
  envU_.alpha = glGetUniformLocation(envProg_, "uAlpha");
  envU_.sweep = glGetUniformLocation(envProg_, "uSweep");
  envU_.fwd = glGetUniformLocation(envProg_, "uFwd");
  envU_.yaw = glGetUniformLocation(envProg_, "uYaw");
  envU_.time = glGetUniformLocation(envProg_, "uTime");
  envU_.camValid = glGetUniformLocation(envProg_, "uCamValid");
  envU_.camTan = glGetUniformLocation(envProg_, "uCamTan");
  envU_.camRot = glGetUniformLocation(envProg_, "uCamRot");
  envU_.encode = glGetUniformLocation(envProg_, "uEncode");

  boxU_.viewProj = glGetUniformLocation(boxProg_, "uViewProj");
  boxU_.quadToWorld = glGetUniformLocation(boxProg_, "uQuadToWorld");
  boxU_.extent = glGetUniformLocation(boxProg_, "uExtent");
  boxU_.half = glGetUniformLocation(boxProg_, "uHalf");
  boxU_.feather = glGetUniformLocation(boxProg_, "uFeather");
  boxU_.strength = glGetUniformLocation(boxProg_, "uStrength");

  handU_.view = glGetUniformLocation(handProg_, "uView");
  handU_.proj = glGetUniformLocation(handProg_, "uProj");
  handU_.feather = glGetUniformLocation(handProg_, "uFeather");
  handU_.strength = glGetUniformLocation(handProg_, "uStrength");

  glGenVertexArrays(1, &emptyVao_);

  // Unit quad for the work-area windows (two triangles, uv in -1..1).
  const float windowQuad[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
  glGenVertexArrays(1, &boxVao_);
  glBindVertexArray(boxVao_);
  glGenBuffers(1, &boxVbo_);
  glBindBuffer(GL_ARRAY_BUFFER, boxVbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(windowQuad), windowQuad, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glBindVertexArray(0);

  const float quad[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
  glGenVertexArrays(1, &handVao_);
  glBindVertexArray(handVao_);
  glGenBuffers(1, &handQuadVbo_);
  glBindBuffer(GL_ARRAY_BUFFER, handQuadVbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glGenBuffers(1, &handInstVbo_);
  glBindBuffer(GL_ARRAY_BUFFER, handInstVbo_);
  glBufferData(GL_ARRAY_BUFFER, 256 * 4 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
  glVertexAttribDivisor(1, 1);
  glBindVertexArray(0);

  // Fallback 1x1 textures so sampling is always defined.
  const uint8_t grey[4] = {90, 90, 96, 255};
  glGenTextures(1, &whiteTex_);
  glBindTexture(GL_TEXTURE_2D, whiteTex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, grey);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glBindTexture(GL_TEXTURE_2D, 0);
  return true;
}

void Renderer::destroy() {
  glDeleteProgram(envProg_);
  glDeleteProgram(boxProg_);
  glDeleteProgram(handProg_);
  glDeleteVertexArrays(1, &emptyVao_);
  glDeleteVertexArrays(1, &boxVao_);
  glDeleteVertexArrays(1, &handVao_);
  glDeleteBuffers(1, &boxVbo_);
  glDeleteBuffers(1, &handQuadVbo_);
  glDeleteBuffers(1, &handInstVbo_);
  glDeleteTextures(3, spaceTex_);
  glDeleteTextures(1, &camTex_);
  glDeleteTextures(1, &whiteTex_);
}

void Renderer::setSpaceTexture(int index, const uint8_t* rgba, int w, int h) {
  if (index < 0 || index > 2) return;
  if (!spaceTex_[index]) glGenTextures(1, &spaceTex_[index]);
  glBindTexture(GL_TEXTURE_2D, spaceTex_[index]);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glGenerateMipmap(GL_TEXTURE_2D);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::updateCamera(const uint8_t* rgba, int w, int h) {
  if (!camTex_ || w != camW_ || h != camH_) {
    if (camTex_) glDeleteTextures(1, &camTex_);
    glGenTextures(1, &camTex_);
    glBindTexture(GL_TEXTURE_2D, camTex_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_SRGB8_ALPHA8, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    camW_ = w;
    camH_ = h;
  }
  glBindTexture(GL_TEXTURE_2D, camTex_);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::renderEye(GLuint fbo, int width, int height, const EyeView& eye,
                         const SceneParams& s) {
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, width, height);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);

  float visible = s.envAlpha * s.sweep;
  if (visible <= 0.001f && s.envAlpha <= 0.001f) return;  // full passthrough

  // 1. Replaced world.
  glDisable(GL_BLEND);
  glUseProgram(envProg_);
  xm::M4 vp = xm::mul(eye.proj, rotationOnly(eye.view));
  xm::M4 inv = xm::inverse(vp);
  glUniformMatrix4fv(envU_.invViewProj, 1, GL_FALSE, inv.m);
  float r3[9];
  mat3FromView(eye.view, r3);
  glUniformMatrix3fv(envU_.viewRot, 1, GL_FALSE, r3);
  int modeIndex = static_cast<int>(s.mode);
  glUniform1i(envU_.mode, modeIndex);
  glActiveTexture(GL_TEXTURE0);
  GLuint space = (modeIndex >= 0 && modeIndex <= 2 && spaceTex_[modeIndex]) ? spaceTex_[modeIndex]
                                                                            : whiteTex_;
  glBindTexture(GL_TEXTURE_2D, space);
  glUniform1i(envU_.space, 0);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, camTex_ ? camTex_ : whiteTex_);
  glUniform1i(envU_.cam, 1);
  glUniform1f(envU_.alpha, s.envAlpha);
  glUniform1f(envU_.sweep, s.sweep);
  glUniform3f(envU_.fwd, s.sweepForward.x, s.sweepForward.y, s.sweepForward.z);
  glUniform1f(envU_.yaw, s.spaceYaw);
  glUniform1f(envU_.time, std::fmod(s.time, 100.0f));
  glUniform1i(envU_.camValid, (s.cameraValid && camTex_) ? 1 : 0);
  glUniform2f(envU_.camTan, s.camTanX, s.camTanY);
  glUniform1i(envU_.camRot, s.camRotation & 3);
  glUniform1i(envU_.encode, s.encodeSrgb ? 1 : 0);
  glBindVertexArray(emptyVao_);
  glDrawArrays(GL_TRIANGLES, 0, 3);

  // 2. Holes: dst *= (1 - hole) on colour and alpha.
  glEnable(GL_BLEND);
  glBlendEquation(GL_FUNC_ADD);
  glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);

  xm::M4 viewProj = xm::mul(eye.proj, eye.view);
  if (s.area.valid) {
    // Two windows: the desk surface (bottom face) and the back of the desk (far face).
    const float f = 0.07f;
    const xm::V3 h = s.area.half;
    xm::M4 b2w = boxToWorld(s.area);
    // Back face: quad x -> box x, quad y -> box y, at box z = -h.z.
    xm::M4 back = xm::identity();
    back.m[14] = -h.z;
    // Desk face: quad x -> box x, quad y -> box z (toward the wearer), at box y = -h.y.
    xm::M4 desk = xm::identity();
    desk.m[5] = 0;
    desk.m[6] = 1;
    desk.m[13] = -h.y;
    glUseProgram(boxProg_);
    glUniformMatrix4fv(boxU_.viewProj, 1, GL_FALSE, viewProj.m);
    glUniform1f(boxU_.feather, f);
    glUniform1f(boxU_.strength, 1.0f);
    glBindVertexArray(boxVao_);

    xm::M4 m = xm::mul(b2w, back);
    glUniformMatrix4fv(boxU_.quadToWorld, 1, GL_FALSE, m.m);
    glUniform2f(boxU_.extent, h.x + f, h.y + f);
    glUniform2f(boxU_.half, h.x, h.y);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    m = xm::mul(b2w, desk);
    glUniformMatrix4fv(boxU_.quadToWorld, 1, GL_FALSE, m.m);
    glUniform2f(boxU_.extent, h.x + f, h.z + f);
    glUniform2f(boxU_.half, h.x, h.z);
    glDrawArrays(GL_TRIANGLES, 0, 6);
  }

  int spheres = static_cast<int>(s.handSpheres.size() / 4);
  if (spheres > 256) spheres = 256;
  if (spheres > 0) {
    glUseProgram(handProg_);
    glUniformMatrix4fv(handU_.view, 1, GL_FALSE, eye.view.m);
    glUniformMatrix4fv(handU_.proj, 1, GL_FALSE, eye.proj.m);
    glUniform1f(handU_.feather, 0.02f);
    glUniform1f(handU_.strength, 1.0f);
    glBindVertexArray(handVao_);
    glBindBuffer(GL_ARRAY_BUFFER, handInstVbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, spheres * 4 * sizeof(float), s.handSpheres.data());
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, spheres);
  }

  glBindVertexArray(0);
  glDisable(GL_BLEND);
  glUseProgram(0);
}
