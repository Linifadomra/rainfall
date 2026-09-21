/**
 * GXVerify.cpp
 *
 * PC stub implementations for GX verification/debug functions.
 * These were Dolphin SDK debug features for verifying GX state.
 */

#include <dolphin/gx/GXVerify.h>

static GXWarningLevel s_verifyLevel = GX_WARN_NONE;
static GXVerifyCallback s_verifyCallback = nullptr;

extern "C" {

void GXSetVerifyLevel(GXWarningLevel level) {
    s_verifyLevel = level;
}

GXVerifyCallback GXSetVerifyCallback(GXVerifyCallback cb) {
    GXVerifyCallback old = s_verifyCallback;
    s_verifyCallback = cb;
    return old;
}

void __GXVerifyVATImm(GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac) {
    // No-op on PC
    (void)attr;
    (void)cnt;
    (void)type;
    (void)frac;
}

}
