#pragma once

#include "rainfall/render/gx_internal/shader.h"

#include <string>

namespace rainfall::shader {

const char* swapCh(u8 chan);

bool colorArgIsUnitRange(u8 arg);
bool alphaArgIsUnitRange(u8 arg);
const char* konstColor(u8 kcSel);
const char* konstAlpha(u8 kaSel);
const char* tevColorArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage);
const char* tevAlphaArg(u8 arg, int stageIdx, const RFShaderConfig& config,
                        const RFShaderTevStageConfig& stage);
const char* tevBias(u8 bias);
const char* tevScale(u8 scale);

std::string stTo3x4Src(std::string src, u8 tgSrc);

const char* tevArgFmt(const char* fmt, ...);

} // namespace rainfall::shader
