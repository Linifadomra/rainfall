#include "dolphin/mtx.h"
#include <cmath>

void PSQUATMtx(Quaternion* r, const Mtx m) {
    static const f32 one = 1.0f;

    f32 tr = m[0][0] + m[1][1] + m[2][2];

    if (tr > 0.0f) {
        tr = static_cast< f32 >(std::sqrt(one + tr));
        r->w = tr * 0.5f;
        f32 s = 0.5f / tr;
        r->x = (m[2][1] - m[1][2]) * s;
        r->y = (m[0][2] - m[2][0]) * s;
        r->z = (m[1][0] - m[0][1]) * s;
    } else {
        s32 nxt[3] = {1, 2, 0};
        f32 q[3];

        s32 i = 0;
        if (m[1][1] > m[0][0]) {
            i = 1;
        }
        if (m[2][2] > m[i][i]) {
            i = 2;
        }

        s32 j = nxt[i];
        s32 k = nxt[j];

        f32 s = static_cast< f32 >(std::sqrt((m[i][i] - (m[j][j] + m[k][k])) + one));
        q[i] = s * 0.5f;

        if (s != 0.0f) {
            s = 0.5f / s;
        }

        r->w = (m[k][j] - m[j][k]) * s;
        q[j] = (m[i][j] + m[j][i]) * s;
        q[k] = (m[i][k] + m[k][i]) * s;

        r->x = q[0];
        r->y = q[1];
        r->z = q[2];
    }
}
