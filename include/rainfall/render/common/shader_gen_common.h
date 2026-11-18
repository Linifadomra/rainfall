#pragma once

#include "rainfall/render/gx_internal/shader.h"

#include <sstream>

enum class RFShaderDialect { HLSL, GLSL };

inline void rfShaderGenEmitFogRangeAdj(std::ostringstream& fs, RFShaderDialect dialect,
                                       const char* screenXExpr) {
    const bool hlsl = dialect == RFShaderDialect::HLSL;
    const char* lerp = hlsl ? "lerp" : "mix";
    const char* frac = hlsl ? "frac" : "fract";

    fs << "    {\n";
    fs << "        float offset = (2.0 * (" << screenXExpr << " * _timePad.x)) - 1.0 - u_fogParams.w;\n";
    fs << "        float floatindex = clamp(9.0 - abs(offset) * 9.0, 0.0, 9.0);\n";
    if (hlsl)
        fs << "        uint indexlower = (uint)floatindex;\n";
    else
        fs << "        uint indexlower = uint(floatindex);\n";
    fs << "        uint indexupper = min(indexlower + 1u, 9u);\n";
    fs << "        float klower = u_fogRangeK[indexlower >> 2u][indexlower & 3u];\n";
    fs << "        float kupper = u_fogRangeK[indexupper >> 2u][indexupper & 3u];\n";
    fs << "        float k = " << lerp << "(klower, kupper, " << frac << "(floatindex));\n";
    fs << "        fogZe *= sqrt(offset * offset + k * k) / k;\n";
    fs << "    }\n";
}
