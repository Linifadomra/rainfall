#pragma once

#include "dolphin/types.h"

namespace rainfall::efb {
void bloomBlurGL(unsigned int texture, u16 width, u16 height, int radius);
void bloomBlurGLShutdown(void);
} // namespace rainfall::efb

