#include "rainfall/platform/pc.h"
#include "dolphin/mtx.h"

void PSQUATAdd(const Quaternion* p, const Quaternion* q, Quaternion* r)
{
    r->x = p->x + q->x;
    r->y = p->y + q->y;
    r->z = p->z + q->z;
    r->w = p->w + q->w;
}

void PSQUATSubtract(const Quaternion* p, const Quaternion* q, Quaternion* r)
{
    r->x = p->x - q->x;
    r->y = p->y - q->y;
    r->z = p->z - q->z;
    r->w = p->w - q->w;
}

void PSQUATMultiply(const Quaternion* p, const Quaternion* q, Quaternion* pq) {
    Quaternion result;
    result.w = p->w * q->w - p->x * q->x - p->y * q->y - p->z * q->z;
    result.x = p->w * q->x + p->x * q->w + p->y * q->z - p->z * q->y;
    result.y = p->w * q->y + p->y * q->w + p->z * q->x - p->x * q->z;
    result.z = p->w * q->z + p->z * q->w + p->x * q->y - p->y * q->x;
    *pq = result;
}

void PSQUATScale(const Quaternion* q, Quaternion* r, f32 scale)
{
    r->x = q->x * scale;
    r->y = q->y * scale;
    r->z = q->z * scale;
    r->w = q->w * scale;
}

f32 PSQUATDotProduct(const Quaternion* p, const Quaternion* q)
{
    return (p->x * q->x)
         + (p->y * q->y)
         + (p->z * q->z)
         + (p->w * q->w);
}

void PSQUATNormalize(const Quaternion* src, Quaternion* dst) {
    f32 sq = src->x*src->x + src->y*src->y + src->z*src->z + src->w*src->w;
    if (sq > 0.0f) {
        double rsqrt = ppc_frsqrte((double)sq);
        rsqrt = 0.5 * rsqrt * (3.0 - sq * rsqrt * rsqrt);
        f32 invLen = (f32)rsqrt;
        dst->x = src->x * invLen;
        dst->y = src->y * invLen;
        dst->z = src->z * invLen;
        dst->w = src->w * invLen;
    } else {
        dst->x = 0.0f;
        dst->y = 0.0f;
        dst->z = 0.0f;
        dst->w = 1.0f;
    }
}

void PSQUATInverse(const Quaternion* src, Quaternion* inv)
{
    f32 mag;
    f32 norminv;

    mag = (src->x * src->x)
        + (src->y * src->y)
        + (src->z * src->z)
        + (src->w * src->w);

    if (mag == 0.0f) {
        norminv = 1.0f;
    } else {
        norminv = 1.0f / mag;
    }

    inv->x = -src->x * norminv;
    inv->y = -src->y * norminv;
    inv->z = -src->z * norminv;
    inv->w =  src->w * norminv;
}

void PSQUATDivide(const Quaternion* p, const Quaternion* q, Quaternion* r)
{
    Quaternion qtmp;

    PSQUATInverse(q, &qtmp);
    PSQUATMultiply(&qtmp, p, r);
}

void PSQUATSlerp(const Quaternion* p, const Quaternion* q, Quaternion* r, f32 t) {
    f32 dot = p->x*q->x + p->y*q->y + p->z*q->z + p->w*q->w;

    Quaternion q2 = *q;
    if (dot < 0.0f) {
        dot = -dot;
        q2.x = -q2.x;
        q2.y = -q2.y;
        q2.z = -q2.z;
        q2.w = -q2.w;
    }

    if (dot > 0.9999f) {
        r->x = p->x + t * (q2.x - p->x);
        r->y = p->y + t * (q2.y - p->y);
        r->z = p->z + t * (q2.z - p->z);
        r->w = p->w + t * (q2.w - p->w);
        PSQUATNormalize(r, r);
    } else {
        f32 theta = acosf(dot);
        f32 sinTheta = sinf(theta);
        f32 scale0 = sinf((1.0f - t) * theta) / sinTheta;
        f32 scale1 = sinf(t * theta) / sinTheta;

        r->x = scale0 * p->x + scale1 * q2.x;
        r->y = scale0 * p->y + scale1 * q2.y;
        r->z = scale0 * p->z + scale1 * q2.z;
        r->w = scale0 * p->w + scale1 * q2.w;
    }
}

void PSQUATRotAxisRad(Quaternion* r, const Vec* axis, f32 rad) {
    f32 halfAngle = rad * 0.5f;
    f32 s = sinf(halfAngle);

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

    r->x = x * s;
    r->y = y * s;
    r->z = z * s;
    r->w = cosf(halfAngle);
}

void PSQUATMtx(Quaternion* r, const Mtx m) {
    f32 trace = m[0][0] + m[1][1] + m[2][2];

    if (trace > 0.0f) {
        f32 s = sqrtf(trace + 1.0f) * 2.0f;
        r->w = 0.25f * s;
        r->x = (m[2][1] - m[1][2]) / s;
        r->y = (m[0][2] - m[2][0]) / s;
        r->z = (m[1][0] - m[0][1]) / s;
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        f32 s = sqrtf(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
        r->w = (m[2][1] - m[1][2]) / s;
        r->x = 0.25f * s;
        r->y = (m[0][1] + m[1][0]) / s;
        r->z = (m[0][2] + m[2][0]) / s;
    } else if (m[1][1] > m[2][2]) {
        f32 s = sqrtf(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
        r->w = (m[0][2] - m[2][0]) / s;
        r->x = (m[0][1] + m[1][0]) / s;
        r->y = 0.25f * s;
        r->z = (m[1][2] + m[2][1]) / s;
    } else {
        f32 s = sqrtf(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
        r->w = (m[1][0] - m[0][1]) / s;
        r->x = (m[0][2] + m[2][0]) / s;
        r->y = (m[1][2] + m[2][1]) / s;
        r->z = 0.25f * s;
    }
}
