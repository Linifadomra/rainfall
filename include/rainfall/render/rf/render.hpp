#pragma once

namespace rainfall::render {

void setMirrored(bool val);
bool isMirrored();

void setItem3DDrawMode(bool val);
bool isItem3DDrawMode();

void setEfbCopyFallback(const void* dest, const void* fallbackDest);
void setSoftEfbCopy(const void* dest);
void setDepthAwareRefraction(bool enabled);
bool isDepthAwareRefractionEnabled();
bool supportsDepthAwareRefraction();
void saveEfbColor();
void restoreEfbColor();
void setForceNoDepthWrite(bool val);

} // namespace rainfall::render
