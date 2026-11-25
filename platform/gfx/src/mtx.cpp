// MTX / VEC / QUAT: the game links the paired-single names (PSMTX*, PSVEC*, PSQUAT*) and a few C_MTX*
// symbols. aurora implements the C versions (renamed aurora_C_*), the PS names are only macros in its
// mtx.h. C_MTX44Inverse and PSMTX44Scale are declared by aurora but not implemented: done here.
#include "bridge.hpp"

#include <cmath>

// ---- 3x4
SWV_GAME(void, PSMTXIdentity, (Mtx m)) { C_MTXIdentity(m); }
SWV_GAME(void, PSMTXCopy, (const Mtx src, Mtx dst)) { C_MTXCopy(src, dst); }
SWV_GAME(void, PSMTXConcat, (const Mtx a, const Mtx b, Mtx ab)) { C_MTXConcat(a, b, ab); }
SWV_GAME(void, PSMTXConcatArray, (const Mtx a, const Mtx* src, Mtx* dst, u32 n)) { C_MTXConcatArray(a, src, dst, n); }
SWV_GAME(void, PSMTXTranspose, (const Mtx src, Mtx xp)) { C_MTXTranspose(src, xp); }
SWV_GAME(u32, PSMTXInverse, (const Mtx src, Mtx inv)) { return C_MTXInverse(src, inv); }
SWV_GAME(u32, PSMTXInvXpose, (const Mtx src, Mtx inv)) { return C_MTXInvXpose(src, inv); }
SWV_GAME(void, PSMTXRotRad, (Mtx m, char axis, f32 rad)) { C_MTXRotRad(m, axis, rad); }
SWV_GAME(void, PSMTXRotTrig, (Mtx m, char axis, f32 s, f32 c)) { C_MTXRotTrig(m, axis, s, c); }
SWV_GAME(void, PSMTXRotAxisRad, (Mtx m, const Vec* axis, f32 rad)) { C_MTXRotAxisRad(m, axis, rad); }
SWV_GAME(void, PSMTXTrans, (Mtx m, f32 x, f32 y, f32 z)) { C_MTXTrans(m, x, y, z); }
SWV_GAME(void, PSMTXTransApply, (const Mtx src, Mtx dst, f32 x, f32 y, f32 z)) { C_MTXTransApply(src, dst, x, y, z); }
SWV_GAME(void, PSMTXScale, (Mtx m, f32 x, f32 y, f32 z)) { C_MTXScale(m, x, y, z); }
SWV_GAME(void, PSMTXScaleApply, (const Mtx src, Mtx dst, f32 x, f32 y, f32 z)) { C_MTXScaleApply(src, dst, x, y, z); }
SWV_GAME(void, PSMTXQuat, (Mtx m, const Quaternion* q)) { C_MTXQuat(m, q); }
SWV_GAME(void, PSMTXReflect, (Mtx m, const Vec* p, const Vec* n)) { C_MTXReflect(m, p, n); }
SWV_GAME(void, PSMTXMultVec, (const Mtx m, const Vec* s, Vec* d)) { C_MTXMultVec(m, s, d); }
SWV_GAME(void, PSMTXMultVecSR, (const Mtx m, const Vec* s, Vec* d)) { C_MTXMultVecSR(m, s, d); }
SWV_GAME(void, PSMTXMultVecArray, (const Mtx m, const Vec* s, Vec* d, u32 n)) { C_MTXMultVecArray(m, s, d, n); }
SWV_GAME(void, PSMTXMultVecArraySR, (const Mtx m, const Vec* s, Vec* d, u32 n)) { C_MTXMultVecArraySR(m, s, d, n); }

// C_ names the game links directly
SWV_GAME(void, C_MTXOrtho, (Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f)) { C_MTXOrtho(m, t, b, l, r, n, f); }
SWV_GAME(void, C_MTXPerspective, (Mtx44 m, f32 fovy, f32 aspect, f32 n, f32 f)) { C_MTXPerspective(m, fovy, aspect, n, f); }
SWV_GAME(void, C_MTXFrustum, (Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f)) { C_MTXFrustum(m, t, b, l, r, n, f); }
SWV_GAME(void, C_MTXLightPerspective, (Mtx m, f32 fovy, f32 aspect, f32 ss, f32 st, f32 ts, f32 tt)) {
  C_MTXLightPerspective(m, fovy, aspect, ss, st, ts, tt);
}
SWV_GAME(void, C_MTXLightOrtho, (Mtx m, f32 t, f32 b, f32 l, f32 r, f32 ss, f32 st, f32 ts, f32 tt)) {
  C_MTXLightOrtho(m, t, b, l, r, ss, st, ts, tt);
}
SWV_GAME(void, C_MTXLightFrustum, (Mtx m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 ss, f32 st, f32 ts, f32 tt)) {
  C_MTXLightFrustum(m, t, b, l, r, n, ss, st, ts, tt);
}
SWV_GAME(void, C_MTXLookAt, (Mtx m, const Point3d* cam, const Vec* up, const Point3d* target)) {
  C_MTXLookAt(m, cam, up, target);
}
SWV_GAME(void, C_MTXIdentity, (Mtx m)) { C_MTXIdentity(m); }
SWV_GAME(void, C_MTXConcat, (const Mtx a, const Mtx b, Mtx ab)) { C_MTXConcat(a, b, ab); }
SWV_GAME(void, C_MTXCopy, (const Mtx src, Mtx dst)) { C_MTXCopy(src, dst); }
SWV_GAME(u32, C_MTXInverse, (const Mtx src, Mtx inv)) { return C_MTXInverse(src, inv); }

// ---- 4x4 (missing in aurora)
SWV_GAME(void, PSMTX44Identity, (Mtx44 m)) {
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      m[r][c] = r == c ? 1.0f : 0.0f;
    }
  }
}
SWV_GAME(void, PSMTX44Copy, (const Mtx44 s, Mtx44 d)) { std::memcpy(d, s, sizeof(Mtx44)); }
SWV_GAME(void, PSMTX44Concat, (const Mtx44 a, const Mtx44 b, Mtx44 ab)) {
  Mtx44 t;
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      t[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + a[r][3] * b[3][c];
    }
  }
  std::memcpy(ab, t, sizeof(Mtx44));
}
SWV_GAME(void, PSMTX44Scale, (Mtx44 m, f32 x, f32 y, f32 z)) {
  swvg_PSMTX44Identity(m);
  m[0][0] = x;
  m[1][1] = y;
  m[2][2] = z;
}
// Gauss-Jordan with partial pivoting, like the SDK's C_MTX44Inverse. Returns 0 if singular.
SWV_GAME(u32, C_MTX44Inverse, (const Mtx44 src, Mtx44 inv)) {
  f32 a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      a[r][c] = src[r][c];
      a[r][c + 4] = r == c ? 1.0f : 0.0f;
    }
  }
  for (int col = 0; col < 4; ++col) {
    int piv = col;
    for (int r = col + 1; r < 4; ++r) {
      if (std::fabs(a[r][col]) > std::fabs(a[piv][col])) {
        piv = r;
      }
    }
    if (a[piv][col] == 0.0f) {
      return 0;
    }
    if (piv != col) {
      for (int c = 0; c < 8; ++c) {
        std::swap(a[piv][c], a[col][c]);
      }
    }
    const f32 rcp = 1.0f / a[col][col];
    for (int c = 0; c < 8; ++c) {
      a[col][c] *= rcp;
    }
    for (int r = 0; r < 4; ++r) {
      if (r != col && a[r][col] != 0.0f) {
        const f32 f = a[r][col];
        for (int c = 0; c < 8; ++c) {
          a[r][c] -= f * a[col][c];
        }
      }
    }
  }
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      inv[r][c] = a[r][c + 4];
    }
  }
  return 1;
}
SWV_GAME(u32, PSMTX44Inverse, (const Mtx44 src, Mtx44 inv)) { return swvg_C_MTX44Inverse(src, inv); }

// ---- VEC
SWV_GAME(void, PSVECAdd, (const Vec* a, const Vec* b, Vec* d)) { C_VECAdd(a, b, d); }
SWV_GAME(void, PSVECSubtract, (const Vec* a, const Vec* b, Vec* d)) { C_VECSubtract(a, b, d); }
SWV_GAME(void, PSVECScale, (const Vec* s, Vec* d, f32 k)) { C_VECScale(s, d, k); }
SWV_GAME(void, PSVECNormalize, (const Vec* s, Vec* d)) { C_VECNormalize(s, d); }
SWV_GAME(f32, PSVECMag, (const Vec* v)) { return C_VECMag(v); }
SWV_GAME(f32, PSVECSquareMag, (const Vec* v)) { return C_VECSquareMag(v); }
SWV_GAME(f32, PSVECDotProduct, (const Vec* a, const Vec* b)) { return C_VECDotProduct(a, b); }
SWV_GAME(void, PSVECCrossProduct, (const Vec* a, const Vec* b, Vec* d)) { C_VECCrossProduct(a, b, d); }
SWV_GAME(f32, PSVECDistance, (const Vec* a, const Vec* b)) { return C_VECDistance(a, b); }
SWV_GAME(f32, PSVECSquareDistance, (const Vec* a, const Vec* b)) { return C_VECSquareDistance(a, b); }

// ---- QUAT
SWV_GAME(void, PSQUATAdd, (const Quaternion* p, const Quaternion* q, Quaternion* r)) { C_QUATAdd(p, q, r); }
SWV_GAME(void, PSQUATSubtract, (const Quaternion* p, const Quaternion* q, Quaternion* r)) { C_QUATSubtract(p, q, r); }
SWV_GAME(void, PSQUATMultiply, (const Quaternion* p, const Quaternion* q, Quaternion* r)) { C_QUATMultiply(p, q, r); }
SWV_GAME(void, PSQUATScale, (const Quaternion* q, Quaternion* r, f32 s)) { C_QUATScale(q, r, s); }
SWV_GAME(f32, PSQUATDotProduct, (const Quaternion* p, const Quaternion* q)) { return C_QUATDotProduct(p, q); }
SWV_GAME(void, PSQUATNormalize, (const Quaternion* s, Quaternion* d)) { C_QUATNormalize(s, d); }
SWV_GAME(void, PSQUATInverse, (const Quaternion* s, Quaternion* d)) { C_QUATInverse(s, d); }
