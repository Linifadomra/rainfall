#include "shader_gen_dialect.h"

// Per-backend unified preamble for a unified shader gen
namespace rainfall::shader {

std::string rfShaderGenPreamble(RFShaderLang language) {
    const bool hlsl = (language == RF_SHADER_LANG_HLSL);

    if (hlsl) {
        return
            "#define RF_WHITE3 float3(1,1,1)\n"
            "#define RF_BLACK3 float3(0,0,0)\n"
            "#define RF_HALF3 float3(0.5,0.5,0.5)\n"
            "#define RF_WHITE4 float4(1,1,1,1)\n"
            "#define RF_KCONST_0 float3(1,1,1)\n"
            "#define RF_KCONST_1 float3(0.875,0.875,0.875)\n"
            "#define RF_KCONST_2 float3(0.75,0.75,0.75)\n"
            "#define RF_KCONST_3 float3(0.625,0.625,0.625)\n"
            "#define RF_KCONST_4 float3(0.5,0.5,0.5)\n"
            "#define RF_KCONST_5 float3(0.375,0.375,0.375)\n"
            "#define RF_KCONST_6 float3(0.25,0.25,0.25)\n"
            "#define RF_KCONST_7 float3(0.125,0.125,0.125)\n";
    }
    // else glsl
    return
        "#define float2 vec2\n"
        "#define float3 vec3\n"
        "#define float4 vec4\n"
        "#define float4x4 mat4\n"
        "#define uint4 uvec4\n"
        "#define mul(a, b) ((a) * (b))\n"
        "#define lerp(a, b, t) mix(a, b, t)\n"
        "#define frac(x) fract(x)\n"
        "#define fmod(x, y) mod(x, y)\n"
        "#define ddx(x) dFdx(x)\n"
        "#define ddy(x) dFdy(x)\n"
        "#define saturate(x) clamp(x, 0.0, 1.0)\n"
        "#define RF_WHITE3 vec3(1.0,1.0,1.0)\n"
        "#define RF_BLACK3 vec3(0.0,0.0,0.0)\n"
        "#define RF_HALF3 vec3(0.5,0.5,0.5)\n"
        "#define RF_WHITE4 vec4(1.0,1.0,1.0,1.0)\n"
        "#define RF_KCONST_0 vec3(1.0,1.0,1.0)\n"
        "#define RF_KCONST_1 vec3(0.875,0.875,0.875)\n"
        "#define RF_KCONST_2 vec3(0.75,0.75,0.75)\n"
        "#define RF_KCONST_3 vec3(0.625,0.625,0.625)\n"
        "#define RF_KCONST_4 vec3(0.5,0.5,0.5)\n"
        "#define RF_KCONST_5 vec3(0.375,0.375,0.375)\n"
        "#define RF_KCONST_6 vec3(0.25,0.25,0.25)\n"
        "#define RF_KCONST_7 vec3(0.125,0.125,0.125)\n";
}

} // namespace rainfall::shader
