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

inline void rfShaderGenEmitPixelFmt(std::ostringstream& fs, RFShaderDialect dialect, u8 pixelFmt) {
    if (pixelFmt != GX_PF_RGB565_Z16 && pixelFmt != GX_PF_RGBA6_Z24)
        return;

    const bool hlsl = dialect == RFShaderDialect::HLSL;
    const char* i3 = hlsl ? "int3" : "ivec3";
    const char* i4 = hlsl ? "int4" : "ivec4";
    const char* f3 = hlsl ? "float3" : "vec3";
    const char* f4 = hlsl ? "float4" : "vec4";
    const char* satRgb = hlsl ? "saturate(prev.rgb)" : "clamp(prev.rgb, 0.0, 1.0)";
    const char* satAll = hlsl ? "saturate(prev)" : "clamp(prev, 0.0, 1.0)";
    const char* cast3 = hlsl ? "(int3)" : "ivec3";
    const char* cast4 = hlsl ? "(int4)" : "ivec4";

    fs << "    {\n";
    if (pixelFmt == GX_PF_RGB565_Z16) {
        fs << "        " << i3 << " c = " << cast3 << "(floor(" << satRgb << " * 255.0 + 0.5));\n";
        fs << "        int r = c.r >> 3, g = c.g >> 2, b = c.b >> 3;\n";
        fs << "        prev.rgb = " << f3 << "((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))"
              " * (1.0 / 255.0);\n";
        fs << "        prev.a = 1.0;\n";
    } else {
        fs << "        " << i4 << " c = " << cast4 << "(floor(" << satAll << " * 255.0 + 0.5)) >> 2;\n";
        fs << "        prev = " << f4 << "((c << 2) | (c >> 4)) * (1.0 / 255.0);\n";
    }
    fs << "    }\n";
}
