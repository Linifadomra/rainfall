#pragma once

#include "dolphin/types.h"
#include "rainfall/render/common/efb_copy_policy.h"

namespace rainfall::efb {
void bloomBlurGL(unsigned int texture, u16 width, u16 height, int radius);
void depthAwareBlurGL(unsigned int texture, u16 width, u16 height, int radius, unsigned int depth,
                      const ScaledSrcRect& depthRect, bool reversedDepth);
void bloomBlurGLShutdown();
} // namespace rainfall::efb

