#pragma once

namespace rainfall::render {

void setMirrored(bool val);
bool isMirrored();

void setItem3DDrawMode(bool val);
bool isItem3DDrawMode();

#if EFB_FIXED
void setEfbCopyFallback(const void* dest, const void* fallbackDest);
bool supportsEfbBackgroundLayer();
void saveEfbColor();
void restoreEfbColor();
void setForceNoDepthWrite(bool val);
#endif

} // namespace rainfall::render
