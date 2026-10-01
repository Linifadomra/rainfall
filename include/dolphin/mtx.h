#ifndef DOLPHIN_MTX_H
#define DOLPHIN_MTX_H

#ifndef _DOLPHIN_MTX_H_
#define _DOLPHIN_MTX_H_
#endif

#define MTXRowCol(m, r, c) ((m)[(r)][(c)])

#include "dolphin/types.h"

#include <math.h>
#include <float.h>

#define MTXDegToRad(d) ((d) * 0.01745329252f)
#define MTXRadToDeg(r) ((r) * 57.29577951f)

#ifdef __cplusplus
extern "C" {
#endif

// Vec3

typedef struct Vec {
    f32 x, y, z;
} Vec, Vec3, *VecPtr, Point3d, *Point3dPtr;

typedef struct {
    s16 x, y, z;
} S16Vec, *S16VecPtr;

typedef struct {
    s32 x, y, z;
} S32Vec, S32Vec3, *S32VecPtr, *S32Vec3Ptr;

typedef struct {
    int x, y, z;
} IntVec3, *IntVec3Ptr;

typedef struct {
    s8 x, y, z;
} S8Vec3, S8Vec, *S8Vec3Ptr, *S8VecPtr;

// Vec2

typedef struct Vec2 {
    f32 x, y;
} Vec2;

typedef struct {
    int x, y;
} IntVec2, *IntVec2Ptr;

typedef struct {
    s32 x, y;
} S32Vec2, *S32Vec2Ptr;

typedef f32 Mtx[3][4];
typedef f32 Mtx44[4][4];
typedef f32 (*MtxPtr)[4];
typedef f32 (*Mtx44Ptr)[4];

typedef f32 ROMtx[4][3];
typedef f32 (*ROMtxPtr)[3];

typedef f32 Mtx33[3][3];
typedef f32 Mtx23[2][3];
typedef f32 (*Mtx3P)[3];
typedef f32 (*MtxP)[4];
typedef const f32 (*CMtxP)[4];
typedef f32 QuaternionP[4];

typedef struct Quaternion {
    f32 x, y, z, w;
} Quaternion, Vec4, *QuaternionPtr, Qtrn, *QtrnPtr;

typedef struct {
    u8 x, y, z, w;
} U8Vec4, *U8Vec4Ptr;

void PSMTXIdentity(Mtx m);
void PSMTXCopy(const Mtx src, Mtx dst);
void PSMTXConcat(const Mtx a, const Mtx b, Mtx ab);
void PSMTXTranspose(const Mtx src, Mtx xPose);
u32 PSMTXInverse(const Mtx src, Mtx inv);
void PSMTXScale(Mtx m, f32 xS, f32 yS, f32 zS);
void PSMTXTrans(Mtx m, f32 xT, f32 yT, f32 zT);
void PSMTXScaleApply(const Mtx src, Mtx dst, f32 xPSMTXIdentityS, f32 yS, f32 zS);
void PSMTXTransApply(const Mtx src, Mtx dst, f32 xT, f32 yT, f32 zT);
void PSMTXRotRad(Mtx m, char axis, f32 rad);
void PSMTXRotAxisRad(Mtx m, const Vec* axis, f32 rad);
void PSMTXMultVec(const Mtx m, const Vec* src, Vec* dst);
void PSMTXMultVecSR(const Mtx m, const Vec* src, Vec* dst);
void PSMTXMultVecArray(const Mtx m, const Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXMultVecArraySR(const Mtx m, const Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXQuat(Mtx m, const Quaternion* q);
u32 PSMTXInvXpose(const Mtx src, Mtx invX);
void PSMTXReorder(const Mtx src, ROMtx dest);
void PSMTXROMultVecArray(const ROMtx m, const Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXROSkin2VecArray(const ROMtx m0, const ROMtx m1, const f32* wtBase, const Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXROMultS16VecArray(const Mtx m, const S16Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXMultS16VecArray(const ROMtx* m, const S16Vec* srcBase, Vec* dstBase, u32 count);

// MTX prefix variants
#define MTXCopy           PSMTXCopy
#define MTXIdentity       PSMTXIdentity
#define MTXConcat         PSMTXConcat
#define MTXTranspose      PSMTXTranspose
#define MTXInverse        PSMTXInverse
#define MTXMultVec        PSMTXMultVec
#define MTXMultVecSR      PSMTXMultVecSR
#define MTXMultVecArray   PSMTXMultVecArray
#define MTXMultVecArraySR PSMTXMultVecArraySR
#define MTXInvXpose       PSMTXInvXpose

#define C_MTXIdentity    PSMTXIdentity
#define C_MTXCopy        PSMTXCopy
#define C_MTXConcat      PSMTXConcat
#define C_MTXTranspose   PSMTXTranspose
#define C_MTXInverse     PSMTXInverse
#define C_MTXScale       PSMTXScale
#define C_MTXTrans       PSMTXTrans
#define C_MTXScaleApply  PSMTXScaleApply
#define C_MTXTransApply  PSMTXTransApply
#define C_MTXRotRad      PSMTXRotRad
#define C_MTXRotAxisRad  PSMTXRotAxisRad
#define C_MTXMultVec     PSMTXMultVec
#define C_MTXMultVecSR   PSMTXMultVecSR
#define C_MTXMultVecArray PSMTXMultVecArray
#define C_MTXMultVecArraySR PSMTXMultVecArraySR
#define C_MTXQuat        PSMTXQuat

void C_MTXLookAt(Mtx m, const Vec* camPos, const Vec* camUp, const Vec* target);
void C_MTXPerspective(Mtx44 m, f32 fovY, f32 aspect, f32 n, f32 f);
void C_MTXOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);
void C_MTXFrustum(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);

#define MTXLookAt C_MTXLookAt
#define MTXPerspective C_MTXPerspective
#define MTXOrtho C_MTXOrtho
#define MTXFrustum C_MTXFrustum

#if !defined(MTX_USE_PS) && !defined(MTX_USE_C)
#define MTX_USE_PS 1
#endif

#ifdef MTX_USE_PS
#define MTXQuat PSMTXQuat
#define MTXReflect PSMTXReflect
#define MTXTrans PSMTXTrans
#define MTXTransApply PSMTXTransApply
#define MTXScale PSMTXScale
#define MTXScaleApply PSMTXScaleApply
#define MTXRotRad PSMTXRotRad
#define MTXRotTrig PSMTXRotTrig
#define MTXRotAxisRad PSMTXRotAxisRad

#define MTXRotDeg(m, axis, deg) PSMTXRotRad(m, axis, MTXDegToRad(deg))
#define MTXRotAxisDeg(m, axis, deg) PSMTXRotAxisRad(m, axis, MTXDegToRad(deg))

#else // MTX_USE_C
#define MTXQuat C_MTXQuat
#define MTXReflect C_MTXReflect
#define MTXTrans C_MTXTrans
#define MTXTransApply C_MTXTransApply
#define MTXScale C_MTXScale
#define MTXScaleApply C_MTXScaleApply
#define MTXRotRad C_MTXRotRad
#define MTXRotTrig C_MTXRotTrig
#define MTXRotAxisRad C_MTXRotAxisRad

#define MTXRotDeg(m, axis, deg) C_MTXRotRad(m, axis, MTXDegToRad(deg))
#define MTXRotAxisDeg(m, axis, deg) C_MTXRotAxisRad(m, axis, MTXDegToRad(deg))

#endif

// Vector functions
void PSVECAdd(const Vec* a, const Vec* b, Vec* ab);
void PSVECSubtract(const Vec* a, const Vec* b, Vec* a_b);
void PSVECScale(const Vec* src, Vec* dst, f32 scale);
void PSVECNormalize(const Vec* src, Vec* unit);
f32 PSVECMag(const Vec* v);
f32 PSVECSquareMag(const Vec* v);
f32 PSVECDotProduct(const Vec* a, const Vec* b);
void PSVECCrossProduct(const Vec* a, const Vec* b, Vec* axb);
f32 PSVECDistance(const Vec* a, const Vec* b);
f32 PSVECSquareDistance(const Vec* a, const Vec* b);

#define C_VECAdd         PSVECAdd
#define C_VECSubtract    PSVECSubtract
#define C_VECScale       PSVECScale
#define C_VECNormalize   PSVECNormalize
#define C_VECMag         PSVECMag
#define C_VECDotProduct  PSVECDotProduct
#define C_VECCrossProduct PSVECCrossProduct

void C_VECHalfAngle(const Vec* a, const Vec* b, Vec* half);
void C_VECReflect(const Vec* src, const Vec* normal, Vec* dst);
#define VECHalfAngle C_VECHalfAngle
#define VECReflect C_VECReflect

#define VECAdd           PSVECAdd
#define VECSubtract      PSVECSubtract
#define VECScale         PSVECScale
#define VECNormalize     PSVECNormalize
#define VECMag           PSVECMag
#define VECSquareMag     PSVECSquareMag
#define VECDotProduct    PSVECDotProduct
#define VECCrossProduct  PSVECCrossProduct
#define VECDistance      PSVECDistance
#define VECSquareDistance PSVECSquareDistance

// Quaternion functions
void PSQUATAdd(const Quaternion* p, const Quaternion* q, Quaternion* r);
void PSQUATSubtract(const Quaternion* p, const Quaternion* q, Quaternion* r);
void PSQUATMultiply(const Quaternion* p, const Quaternion* q, Quaternion* pq);
void PSQUATScale(const Quaternion* q, Quaternion* r, f32 scale);
f32 PSQUATDotProduct(const Quaternion* p, const Quaternion* q);
void PSQUATNormalize(const Quaternion* src, Quaternion* unit);
void PSQUATInverse(const Quaternion* src, Quaternion* inv);
void PSQUATDivide(const Quaternion* p, const Quaternion* q, Quaternion* r);
void PSQUATRotAxisRad(Quaternion* r, const Vec* axis, f32 rad);
void PSQUATSlerp(const Quaternion* p, const Quaternion* q, Quaternion* r, f32 t);

#define QUATAdd        PSQUATAdd
#define QUATSubtract   PSQUATSubtract
#define QUATMultiply   PSQUATMultiply
#define QUATScale      PSQUATScale
#define QUATDotProduct PSQUATDotProduct
#define QUATNormalize  PSQUATNormalize
#define QUATInverse    PSQUATInverse
#define QUATDivide     PSQUATDivide

// QUAT prefix variants
#define QUATMultiply      PSQUATMultiply
#define QUATNormalize     PSQUATNormalize
#define QUATSlerp         PSQUATSlerp
#define QUATRotAxisRad    PSQUATRotAxisRad
#define QUATMtx           PSQUATMtx

#define C_QUATMultiply    PSQUATMultiply
#define C_QUATNormalize   PSQUATNormalize
#define C_QUATSlerp       PSQUATSlerp
#define C_QUATRotAxisRad  PSQUATRotAxisRad
#define C_QUATMtx         PSQUATMtx

void C_MTXLightPerspective(Mtx m, f32 fovY, f32 aspect, f32 scaleS, f32 scaleT, f32 transS, f32 transT);
void C_MTXLightOrtho(Mtx m, f32 t, f32 b, f32 l, f32 r, f32 scaleS, f32 scaleT, f32 transS, f32 transT);
void C_MTXLightFrustum(Mtx m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 scaleS, f32 scaleT, f32 transS, f32 transT);

#define MTXLightPerspective C_MTXLightPerspective
#define MTXLightOrtho       C_MTXLightOrtho
#define MTXLightFrustum     C_MTXLightFrustum

#ifdef __cplusplus
}
#endif

#endif
