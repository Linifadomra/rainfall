#include "dolphin/dvd.h"
#include "rainfall/platform/pc.h"
#include <string.h>
#include <math.h>
#include <dolphin/mtx.h>

// TODO: this is hacky
static inline void byteswap_matrix_if_needed(Mtx m) {
    u32* data = (u32*)m;

    BOOL looks_big_endian = FALSE;
    for (int i = 0; i < 12; i++) {
        u32 val = data[i];
        if (val != 0) {
            u32 swapped = BSWAP32(val);
            u32 exp_orig = (val >> 23) & 0xFF;
            u32 exp_swapped = (swapped >> 23) & 0xFF;

            if ((exp_orig == 0 || exp_orig == 255) && (exp_swapped > 0 && exp_swapped < 255)) {
                looks_big_endian = TRUE;
                break;
            }
            f32 as_float = *(f32*)&val;
            if (as_float > 1e10f || (as_float > 0 && as_float < 1e-10f)) {
                f32 swapped_float = *(f32*)&swapped;
                if (swapped_float >= -10.0f && swapped_float <= 10.0f) {
                    looks_big_endian = TRUE;
                    break;
                }
            }
            break;
        }
    }

    if (looks_big_endian) {
        for (int i = 0; i < 12; i++) {
            data[i] = BSWAP32(data[i]);
        }
    }
}

void PSMTXIdentity(Mtx m) {
    memset(m, 0, sizeof(Mtx));
    m[0][0] = 1.0f;
    m[1][1] = 1.0f;
    m[2][2] = 1.0f;
}

void PSMTXCopy(const Mtx src, Mtx dst) {
    memcpy(dst, src, sizeof(Mtx));
}

void PSMTXConcat(const Mtx a, const Mtx b, Mtx ab) {
    Mtx temp;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            temp[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
            if (j == 3) temp[i][j] += a[i][3];
        }
    }
    memcpy(ab, temp, sizeof(Mtx));
}

void PSMTXTranspose(const Mtx src, Mtx xPose) {
    Mtx src_copy;
    memcpy(src_copy, src, sizeof(Mtx));
    byteswap_matrix_if_needed(src_copy);

    Mtx temp;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            temp[i][j] = src_copy[j][i];
        }
        temp[i][3] = 0;
    }
    memcpy(xPose, temp, sizeof(Mtx));
}

u32 PSMTXInverse(const Mtx src, Mtx inv) {
    Mtx temp;

    f32 det = ((((src[2][1] * (src[0][2] * src[1][0]))
              + ((src[2][2] * (src[0][0] * src[1][1]))
               + (src[2][0] * (src[0][1] * src[1][2]))))
               - (src[0][2] * (src[2][0] * src[1][1])))
               - (src[2][2] * (src[1][0] * src[0][1])))
               - (src[1][2] * (src[0][0] * src[2][1]));
    if (det == 0.0f) {
        PSMTXIdentity(inv);
        return 0;
    }
    det = 1.0f / det;

    temp[0][0] = det * +((src[1][1] * src[2][2]) - (src[2][1] * src[1][2]));
    temp[0][1] = det * -((src[0][1] * src[2][2]) - (src[2][1] * src[0][2]));
    temp[0][2] = det * +((src[0][1] * src[1][2]) - (src[1][1] * src[0][2]));

    temp[1][0] = det * -((src[1][0] * src[2][2]) - (src[2][0] * src[1][2]));
    temp[1][1] = det * +((src[0][0] * src[2][2]) - (src[2][0] * src[0][2]));
    temp[1][2] = det * -((src[0][0] * src[1][2]) - (src[1][0] * src[0][2]));

    temp[2][0] = det * +((src[1][0] * src[2][1]) - (src[2][0] * src[1][1]));
    temp[2][1] = det * -((src[0][0] * src[2][1]) - (src[2][0] * src[0][1]));
    temp[2][2] = det * +((src[0][0] * src[1][1]) - (src[1][0] * src[0][1]));

    temp[0][3] = ((-temp[0][0] * src[0][3]) - (temp[0][1] * src[1][3])) - (temp[0][2] * src[2][3]);
    temp[1][3] = ((-temp[1][0] * src[0][3]) - (temp[1][1] * src[1][3])) - (temp[1][2] * src[2][3]);
    temp[2][3] = ((-temp[2][0] * src[0][3]) - (temp[2][1] * src[1][3])) - (temp[2][2] * src[2][3]);

    memcpy(inv, temp, sizeof(Mtx));
    return 1;
}

void PSMTXScale(Mtx m, f32 xS, f32 yS, f32 zS) {
    PSMTXIdentity(m);
    m[0][0] = xS;
    m[1][1] = yS;
    m[2][2] = zS;
}

void PSMTXTrans(Mtx m, f32 xT, f32 yT, f32 zT) {
    PSMTXIdentity(m);
    m[0][3] = xT;
    m[1][3] = yT;
    m[2][3] = zT;
}

void PSMTXScaleApply(const Mtx src, Mtx dst, f32 xS, f32 yS, f32 zS) {
    for (int i = 0; i < 4; i++) {
        dst[0][i] = src[0][i] * xS;
        dst[1][i] = src[1][i] * yS;
        dst[2][i] = src[2][i] * zS;
    }
}

void PSMTXTransApply(const Mtx src, Mtx dst, f32 xT, f32 yT, f32 zT) {
    PSMTXCopy(src, dst);
    dst[0][3] += xT;
    dst[1][3] += yT;
    dst[2][3] += zT;
}

void PSMTXRotRad(Mtx m, char axis, f32 rad) {
    float s = sinf(rad);
    float c = cosf(rad);
    PSMTXIdentity(m);

    switch (axis) {
        case 'x': case 'X':
            m[1][1] = c; m[1][2] = -s;
            m[2][1] = s; m[2][2] = c;
            break;
        case 'y': case 'Y':
            m[0][0] = c; m[0][2] = s;
            m[2][0] = -s; m[2][2] = c;
            break;
        case 'z': case 'Z':
            m[0][0] = c; m[0][1] = -s;
            m[1][0] = s; m[1][1] = c;
            break;
    }
}

void PSMTXMultVec(const Mtx m, const Vec* src, Vec* dst) {
    Vec temp;
    temp.x = m[0][0] * src->x + m[0][1] * src->y + m[0][2] * src->z + m[0][3];
    temp.y = m[1][0] * src->x + m[1][1] * src->y + m[1][2] * src->z + m[1][3];
    temp.z = m[2][0] * src->x + m[2][1] * src->y + m[2][2] * src->z + m[2][3];
    *dst = temp;
}

void C_MTXLookAt(Mtx m, const Vec* camPos, const Vec* camUp, const Vec* target) {
    Vec look, right, up;

    look.x = target->x - camPos->x;
    look.y = target->y - camPos->y;
    look.z = target->z - camPos->z;

    {
        f32 sq = look.x * look.x + look.y * look.y + look.z * look.z;
        if (sq > 0.0f) {
            double rsqrt = ppc_frsqrte((double)sq);
            rsqrt = 0.5 * rsqrt * (3.0 - sq * rsqrt * rsqrt);
            f32 scale = (f32)rsqrt;
            look.x *= scale; look.y *= scale; look.z *= scale;
        }
    }

    right.x = look.y * camUp->z - look.z * camUp->y;
    right.y = look.z * camUp->x - look.x * camUp->z;
    right.z = look.x * camUp->y - look.y * camUp->x;

    {
        f32 sq = right.x * right.x + right.y * right.y + right.z * right.z;
        if (sq > 0.0f) {
            double rsqrt = ppc_frsqrte((double)sq);
            rsqrt = 0.5 * rsqrt * (3.0 - sq * rsqrt * rsqrt);
            f32 scale = (f32)rsqrt;
            right.x *= scale; right.y *= scale; right.z *= scale;
        }
    }

    up.x = right.y * look.z - right.z * look.y;
    up.y = right.z * look.x - right.x * look.z;
    up.z = right.x * look.y - right.y * look.x;

    m[0][0] = right.x; m[0][1] = right.y; m[0][2] = right.z;
    m[0][3] = -(right.x * camPos->x + right.y * camPos->y + right.z * camPos->z);

    m[1][0] = up.x; m[1][1] = up.y; m[1][2] = up.z;
    m[1][3] = -(up.x * camPos->x + up.y * camPos->y + up.z * camPos->z);

    m[2][0] = -look.x; m[2][1] = -look.y; m[2][2] = -look.z;
    m[2][3] = look.x * camPos->x + look.y * camPos->y + look.z * camPos->z;
}

void C_MTXPerspective(Mtx44 m, f32 fovY, f32 aspect, f32 n, f32 f) {
    f32 cot = 1.0f / tanf(fovY * 0.5f * 3.14159265f / 180.0f);
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -f / (f - n);
    m[2][3] = -(f * n) / (f - n);
    m[3][2] = -1.0f;
}

void C_MTXOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f) {
    memset(m, 0, sizeof(Mtx44));
    m[0][0] = 2.0f / (r - l);
    m[0][3] = -(r + l) / (r - l);
    m[1][1] = 2.0f / (t - b);
    m[1][3] = -(t + b) / (t - b);
    m[2][2] = -1.0f / (f - n);
    m[2][3] = -n / (f - n);
    m[3][3] = 1.0f;
}

void C_MTXFrustum(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f) {
    f32 tmp;

    ASSERTMSGLINE(241, m, "MTXFrustum():  NULL Mtx44Ptr 'm' ");
    ASSERTMSGLINE(242, t != b, "MTXFrustum():  't' and 'b' clipping planes are equal ");
    ASSERTMSGLINE(243, l != r, "MTXFrustum():  'l' and 'r' clipping planes are equal ");
    ASSERTMSGLINE(244, n != f, "MTXFrustum():  'n' and 'f' clipping planes are equal ");

    tmp = 1.0f / (r - l);
    m[0][0] = 2.0f * n * tmp;
    m[0][1] = 0.0f;
    m[0][2] = tmp * (r + l);
    m[0][3] = 0.0f;

    tmp = 1.0f / (t - b);
    m[1][0] = 0.0f;
    m[1][1] = 2.0f * n * tmp;
    m[1][2] = tmp * (t + b);
    m[1][3] = 0.0f;

    m[2][0] = 0.0f;
    m[2][1] = 0.0f;
    tmp = 1.0f / (f - n);
    m[2][2] = -n * tmp;
    m[2][3] = tmp * -(f * n);

    m[3][0] = 0.0f;
    m[3][1] = 0.0f;
    m[3][2] = -1.0f;
    m[3][3] = 0.0f;
}

void PSVECAdd(const Vec* a, const Vec* b, Vec* ab) {
    ab->x = a->x + b->x;
    ab->y = a->y + b->y;
    ab->z = a->z + b->z;
}

void PSVECSubtract(const Vec* a, const Vec* b, Vec* a_b) {
    a_b->x = a->x - b->x;
    a_b->y = a->y - b->y;
    a_b->z = a->z - b->z;
}

void PSVECScale(const Vec* src, Vec* dst, f32 scale) {
    dst->x = src->x * scale;
    dst->y = src->y * scale;
    dst->z = src->z * scale;
}

void PSVECNormalize(const Vec* src, Vec* unit) {
    f32 sqsum = src->x * src->x + src->y * src->y + src->z * src->z;
    if (sqsum <= 0.0f) return;
    double rsqrt = ppc_frsqrte((double)sqsum);
    rsqrt = 0.5 * rsqrt * (3.0 - sqsum * rsqrt * rsqrt);
    f32 scale = (f32)rsqrt;
    unit->x = src->x * scale;
    unit->y = src->y * scale;
    unit->z = src->z * scale;
}

f32 PSVECMag(const Vec* v) {
    f32 sqsum = v->x * v->x + v->y * v->y + v->z * v->z;
    if (sqsum <= 0.0f) return 0.0f;
    double rsqrt = ppc_frsqrte((double)sqsum);
    rsqrt = 0.5 * rsqrt * (3.0 - sqsum * rsqrt * rsqrt);
    return (f32)(sqsum * rsqrt);
}

f32 PSVECDotProduct(const Vec* a, const Vec* b) {
    return a->x * b->x + a->y * b->y + a->z * b->z;
}

void PSVECCrossProduct(const Vec* a, const Vec* b, Vec* axb) {
    Vec temp;
    temp.x = a->y * b->z - a->z * b->y;
    temp.y = a->z * b->x - a->x * b->z;
    temp.z = a->x * b->y - a->y * b->x;
    *axb = temp;
}

f32 PSVECSquareMag(const Vec* v) {
    return v->x * v->x + v->y * v->y + v->z * v->z;
}

f32 PSVECDistance(const Vec* a, const Vec* b) {
    f32 dx = a->x - b->x;
    f32 dy = a->y - b->y;
    f32 dz = a->z - b->z;
    f32 sqsum = dx * dx + dy * dy + dz * dz;
    if (sqsum <= 0.0f) return 0.0f;
    double rsqrt = ppc_frsqrte((double)sqsum);
    rsqrt = 0.5 * rsqrt * (3.0 - sqsum * rsqrt * rsqrt);
    return (f32)(sqsum * rsqrt);
}

f32 PSVECSquareDistance(const Vec* a, const Vec* b) {
    f32 dx = a->x - b->x;
    f32 dy = a->y - b->y;
    f32 dz = a->z - b->z;
    return dx * dx + dy * dy + dz * dz;
}

void C_VECHalfAngle(const Vec* a, const Vec* b, Vec* half) {
    Vec sum;
    sum.x = a->x + b->x;
    sum.y = a->y + b->y;
    sum.z = a->z + b->z;
    PSVECNormalize(&sum, half);
}

void C_VECReflect(const Vec* src, const Vec* normal, Vec* dst) {
    Vec uI, uN;
    uI.x = -src->x;
    uI.y = -src->y;
    uI.z = -src->z;
    PSVECNormalize(&uI, &uI);
    PSVECNormalize(normal, &uN);
    f32 cosA = PSVECDotProduct(&uI, &uN);
    dst->x = 2.0f * uN.x * cosA - uI.x;
    dst->y = 2.0f * uN.y * cosA - uI.y;
    dst->z = 2.0f * uN.z * cosA - uI.z;
    PSVECNormalize(dst, dst);
}

void PSMTXMultVecSR(const Mtx m, const Vec* src, Vec* dst) {
    Vec temp;
    temp.x = m[0][0] * src->x + m[0][1] * src->y + m[0][2] * src->z;
    temp.y = m[1][0] * src->x + m[1][1] * src->y + m[1][2] * src->z;
    temp.z = m[2][0] * src->x + m[2][1] * src->y + m[2][2] * src->z;
    *dst = temp;
}

void PSMTXMultVecArray(const Mtx m, const Vec* srcBase, Vec* dstBase, u32 count) {
    for (u32 i = 0; i < count; i++) {
        PSMTXMultVec(m, &srcBase[i], &dstBase[i]);
    }
}

void PSMTXMultVecArraySR(const Mtx m, const Vec* srcBase, Vec* dstBase, u32 count) {
    for (u32 i = 0; i < count; i++) {
        PSMTXMultVecSR(m, &srcBase[i], &dstBase[i]);
    }
}

void PSMTXRotAxisRad(Mtx m, const Vec* axis, f32 rad) {
    f32 c = cosf(rad);
    f32 s = sinf(rad);
    f32 t = 1.0f - c;

    f32 x = axis->x;
    f32 y = axis->y;
    f32 z = axis->z;

    {
        f32 sq = x*x + y*y + z*z;
        if (sq > 0.0f) {
            double rsqrt = ppc_frsqrte((double)sq);
            rsqrt = 0.5 * rsqrt * (3.0 - sq * rsqrt * rsqrt);
            f32 scale = (f32)rsqrt;
            x *= scale; y *= scale; z *= scale;
        }
    }

    m[0][0] = t*x*x + c;     m[0][1] = t*x*y - s*z;   m[0][2] = t*x*z + s*y;   m[0][3] = 0.0f;
    m[1][0] = t*x*y + s*z;   m[1][1] = t*y*y + c;     m[1][2] = t*y*z - s*x;   m[1][3] = 0.0f;
    m[2][0] = t*x*z - s*y;   m[2][1] = t*y*z + s*x;   m[2][2] = t*z*z + c;     m[2][3] = 0.0f;
}

void PSMTXQuat(Mtx m, const Quaternion* q) {
    f32 s = 2.0f / (q->w * q->w + q->x * q->x + q->y * q->y + q->z * q->z);
    f32 xs = q->x * s;
    f32 ys = q->y * s;
    f32 zs = q->z * s;
    f32 wx = q->w * xs;
    f32 wy = q->w * ys;
    f32 wz = q->w * zs;
    f32 xx = q->x * xs;
    f32 xy = q->x * ys;
    f32 xz = q->x * zs;
    f32 yy = q->y * ys;
    f32 yz = q->y * zs;
    f32 zz = q->z * zs;

    m[0][0] = 1.0f - (yy + zz);
    m[0][1] = xy - wz;
    m[0][2] = xz + wy;
    m[0][3] = 0.0f;

    m[1][0] = xy + wz;
    m[1][1] = 1.0f - (xx + zz);
    m[1][2] = yz - wx;
    m[1][3] = 0.0f;

    m[2][0] = xz - wy;
    m[2][1] = yz + wx;
    m[2][2] = 1.0f - (xx + yy);
    m[2][3] = 0.0f;
}

u32 PSMTXInvXpose(const Mtx src, Mtx invX) {
    Mtx mTmp;
    MtxPtr m;
    f32 det;
 
    ASSERTMSGLINE(1185, src, "MTXInvXpose(): NULL MtxPtr 'src' ");
    ASSERTMSGLINE(1186, invX, "MTXInvXpose(): NULL MtxPtr 'invX' ");
 
    if (src == invX) {
        m = mTmp;
    } else {
        m = invX;
    }
 
    det = ((((src[2][1] * (src[0][2] * src[1][0]))
          + ((src[2][2] * (src[0][0] * src[1][1]))
          +  (src[2][0] * (src[0][1] * src[1][2]))))
          -  (src[0][2] * (src[2][0] * src[1][1])))
          -  (src[2][2] * (src[1][0] * src[0][1])))
          -  (src[1][2] * (src[0][0] * src[2][1]));
    if (0.0f == det) {
        return 0;
    }
    det = 1.0f / det;
 
    m[0][0] = (det * +((src[1][1] * src[2][2]) - (src[2][1] * src[1][2])));
    m[0][1] = (det * -((src[1][0] * src[2][2]) - (src[2][0] * src[1][2])));
    m[0][2] = (det * +((src[1][0] * src[2][1]) - (src[2][0] * src[1][1])));
 
    m[1][0] = (det * -((src[0][1] * src[2][2]) - (src[2][1] * src[0][2])));
    m[1][1] = (det * +((src[0][0] * src[2][2]) - (src[2][0] * src[0][2])));
    m[1][2] = (det * -((src[0][0] * src[2][1]) - (src[2][0] * src[0][1])));
 
    m[2][0] = (det * +((src[0][1] * src[1][2]) - (src[1][1] * src[0][2])));
    m[2][1] = (det * -((src[0][0] * src[1][2]) - (src[1][0] * src[0][2])));
    m[2][2] = (det * +((src[0][0] * src[1][1]) - (src[1][0] * src[0][1])));
 
    m[0][3] = 0.0f;
    m[1][3] = 0.0f;
    m[2][3] = 0.0f;
 
    if (m == mTmp) {
        PSMTXCopy(mTmp, invX);
    }
    return 1;
}

void PSMTXReorder(const Mtx src, ROMtx dest)
{
    dest[0][0] = src[0][0];
    dest[0][1] = src[1][0];
    dest[0][2] = src[2][0];

    dest[1][0] = src[0][1];
    dest[1][1] = src[1][1];
    dest[1][2] = src[2][1];

    dest[2][0] = src[0][2];
    dest[2][1] = src[1][2];
    dest[2][2] = src[2][2];

    dest[3][0] = src[0][3];
    dest[3][1] = src[1][3];
    dest[3][2] = src[2][3];
}

void PSMTXROMultVecArray(const ROMtx m, const Vec *srcBase,
                         Vec *dstBase, u32 count)
{
    for (u32 i = 0; i < count; ++i) {
        f32 x = srcBase[i].x;
        f32 y = srcBase[i].y;
        f32 z = srcBase[i].z;

        dstBase[i].x = m[0][0] * x
                     + m[1][0] * y
                     + m[2][0] * z
                     + m[3][0];

        dstBase[i].y = m[0][1] * x
                     + m[1][1] * y
                     + m[2][1] * z
                     + m[3][1];

        dstBase[i].z = m[0][2] * x
                     + m[1][2] * y
                     + m[2][2] * z
                     + m[3][2];
    }
}
