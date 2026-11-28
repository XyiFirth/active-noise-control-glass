// Small vector / quaternion / matrix helpers. Matrices are column-major (OpenGL layout).
#pragma once

#include <cmath>

namespace xm {

struct V3 {
  float x = 0, y = 0, z = 0;
};

inline V3 v3(float x, float y, float z) { return V3{x, y, z}; }
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) {
  float l = length(a);
  return l > 1e-6f ? a * (1.0f / l) : V3{0, 0, 0};
}

struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
};

inline V3 rotate(Quat q, V3 v) {
  // v' = v + 2w(q x v) + 2 q x (q x v)
  V3 u{q.x, q.y, q.z};
  V3 t = cross(u, v) * 2.0f;
  return v + t * q.w + cross(u, t);
}

inline Quat conj(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

inline Quat mul(Quat a, Quat b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
          a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
          a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

/** Angle in radians between two orientations. */
inline float angleBetween(Quat a, Quat b) {
  Quat d = mul(conj(a), b);
  float w = std::fabs(d.w);
  if (w > 1.0f) w = 1.0f;
  return 2.0f * std::acos(w);
}

struct Pose {
  Quat q;
  V3 p;
};

/** Forward direction (-Z) of a pose. */
inline V3 forward(const Pose& pose) { return rotate(pose.q, V3{0, 0, -1}); }

/** Yaw so that forward == (-sin(yaw), 0, -cos(yaw)). */
inline float yawOf(V3 f) { return std::atan2(-f.x, -f.z); }

struct M4 {
  float m[16];
};

inline M4 identity() {
  M4 r{};
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
  return r;
}

inline M4 mul(const M4& a, const M4& b) {
  M4 r{};
  for (int c = 0; c < 4; ++c)
    for (int rr = 0; rr < 4; ++rr) {
      float s = 0;
      for (int k = 0; k < 4; ++k) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
      r.m[c * 4 + rr] = s;
    }
  return r;
}

/** Rotation + translation matrix of a pose (local -> world). */
inline M4 fromPose(const Pose& p) {
  const Quat& q = p.q;
  float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
  float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
  float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
  M4 r = identity();
  r.m[0] = 1 - 2 * (yy + zz);
  r.m[1] = 2 * (xy + wz);
  r.m[2] = 2 * (xz - wy);
  r.m[4] = 2 * (xy - wz);
  r.m[5] = 1 - 2 * (xx + zz);
  r.m[6] = 2 * (yz + wx);
  r.m[8] = 2 * (xz + wy);
  r.m[9] = 2 * (yz - wx);
  r.m[10] = 1 - 2 * (xx + yy);
  r.m[12] = p.p.x;
  r.m[13] = p.p.y;
  r.m[14] = p.p.z;
  return r;
}

/** Inverse of a rigid transform built by fromPose (world -> local, i.e. a view matrix). */
inline M4 inverseRigid(const M4& a) {
  M4 r = identity();
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r.m[j * 4 + i] = a.m[i * 4 + j];
  for (int i = 0; i < 3; ++i) {
    r.m[12 + i] = -(r.m[0 * 4 + i] * a.m[12] + r.m[1 * 4 + i] * a.m[13] + r.m[2 * 4 + i] * a.m[14]);
  }
  return r;
}

/** General 4x4 inverse (cofactor expansion). Returns identity if singular. */
inline M4 inverse(const M4& in) {
  const float* m = in.m;
  float inv[16];
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
           m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
           m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
           m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
            m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
           m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
           m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
           m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
            m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
           m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
           m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
            m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
            m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
           m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
           m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
            m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
            m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (std::fabs(det) < 1e-12f) return identity();
  M4 r;
  for (int i = 0; i < 16; ++i) r.m[i] = inv[i] / det;
  return r;
}

/** Asymmetric perspective projection from field-of-view half angles (radians), GL clip space. */
inline M4 projection(float angleLeft, float angleRight, float angleUp, float angleDown,
                     float nearZ, float farZ) {
  float l = std::tan(angleLeft), r = std::tan(angleRight);
  float u = std::tan(angleUp), d = std::tan(angleDown);
  float w = r - l, h = u - d;
  M4 m{};
  m.m[0] = 2.0f / w;
  m.m[5] = 2.0f / h;
  m.m[8] = (r + l) / w;
  m.m[9] = (u + d) / h;
  m.m[10] = -(farZ + nearZ) / (farZ - nearZ);
  m.m[11] = -1.0f;
  m.m[14] = -(2.0f * farZ * nearZ) / (farZ - nearZ);
  return m;
}

}  // namespace xm
