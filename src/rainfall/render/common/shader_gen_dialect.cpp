#include "shader_gen_dialect.h"

// Per-backend unified preamble for a unified shader gen
#include <string>

namespace rainfall::shader {

namespace {

void emitCommonTokens(std::string& out) {
    out +=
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
        "#define RF_KCONST_7 float3(0.125,0.125,0.125)\n"
        "#define u_time u_timeVec.x\n"
        "#define u_resolutionX u_timeVec.y\n"
        "#define u_resolutionY u_timeVec.z\n"
        "#define _timePad u_timeVec.yzw\n";
}

void emitGLSLLangTokens(std::string& out) {
    out +=
        "#define RF_VS_INPUT_BEGIN\n"
        "#define RF_VS_INPUT_END\n"
        "#define RF_ATTR(loc, type, name) layout(location = loc) in type a_##name;\n"
        "#define RF_INSTANCE_DECL\n"
        "#define RF_IN(name) a_##name\n"
        "#define RF_INSTANCE_ID gl_InstanceID\n"
        "#define RF_VS_OUTPUT_BEGIN\n"
        "#define RF_VS_OUTPUT_END\n"
        "#define RF_OUT_DECL(type, name, sem) out type v_##name;\n"
        "#define RF_OUT_POSITION_DECL\n"
        "#define RF_OUT(name) v_##name\n"
        "#define RF_OUT_POSITION gl_Position\n"
        "#define RF_VS_MAIN_BEGIN void main() {\n"
        "#define RF_VS_MAIN_END }\n"
        "#define RF_FS_INPUT_BEGIN\n"
        "#define RF_FS_INPUT_END\n"
        "#define RF_FS_POSITION_DECL\n"
        "#define RF_FS_IN_DECL(type, name, sem) in type v_##name;\n"
        "#define RF_FS_IN(name) v_##name\n"
        "#define RF_FS_OUTPUT_STRUCT_BEGIN\n"
        "#define RF_FS_OUTPUT_STRUCT_END\n"
        "#define RF_OUTPUT_ATTR_COLOR\n"
        "#define RF_OUTPUT_ATTR_VELOCITY\n"
        "#define RF_OUTPUT_ATTR_DEPTH\n"
        "#define RF_FS_OUT_DECL out vec4 fragColor;\n"
        "#define RF_FS_MAIN_BEGIN_PLAIN void main() {\n"
        "#define RF_FS_MAIN_BEGIN_MRT void main() {\n"
        "#define RF_FS_OUTPUT_OBJ_DECL\n"
        "#define RF_FS_WRITE_COLOR_PLAIN(v) fragColor = v;\n"
        "#define RF_FS_WRITE_COLOR_MRT(v) fragColor = v;\n"
        "#define RF_FS_WRITE_VELOCITY_MRT(v)\n"
        "#define RF_FS_WRITE_DEPTH_MRT(expr) gl_FragDepth = expr;\n"
        "#define RF_FS_MAIN_END_PLAIN }\n"
        "#define RF_FS_MAIN_END_MRT }\n"
        "#define RF_SAMPLE(tex, samp, uv) texture(tex, uv)\n"
        "#define RF_SAMPLE_LOD(tex, samp, uv, lod) textureLod(tex, uv, lod)\n"
        "#define RF_TEXSIZE(tex) vec2(textureSize(tex, 0))\n"
        "#define RF_TEXSIZE_MIP(tex, mip) vec2(textureSize(tex, mip))\n"
        "#define RF_SAMPLER(name, bind, reg)\n"
        "#define RF_PALETTE_BILINEAR_SIG vec4 rfPaletteBilinear(sampler2D t, vec2 uv)\n"
        "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(tex, uv)\n"
        "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) textureLod(t, uv, mip)\n";
}

void emitHLSLLangTokens(std::string& out, int maxDrawInstances) {
    out +=
        "#define RF_MAX_DRAW_INSTANCES " + std::to_string(maxDrawInstances) + "\n"
        "#define RF_VS_INPUT_BEGIN struct VSInput {\n"
        "#define RF_VS_INPUT_END };\n"
        "#define RF_ATTR(loc, type, name) type name : TEXCOORD##loc;\n"
        "#define RF_INSTANCE_DECL uint instanceID : SV_InstanceID;\n"
        "#define RF_IN(name) input.name\n"
        "#define RF_INSTANCE_ID input.instanceID\n"
        "#define RF_VS_OUTPUT_BEGIN struct VSOutput {\n"
        "#define RF_VS_OUTPUT_END };\n"
        "#define RF_OUT_DECL(type, name, sem) type name : sem;\n"
        "#define RF_OUT_POSITION_DECL float4 position : SV_Position;\n"
        "#define RF_OUT(name) output.name\n"
        "#define RF_OUT_POSITION output.position\n"
        "#define RF_VS_MAIN_BEGIN \\\n"
        "VSOutput main(VSInput input) { \\\n"
        "    VSOutput output;\n"
        "#define RF_VS_MAIN_END \\\n"
        "    return output; \\\n"
        "}\n"
        "#define RF_FS_INPUT_BEGIN struct PSInput {\n"
        "#define RF_FS_INPUT_END };\n"
        "#define RF_FS_POSITION_DECL float4 position : SV_Position;\n"
        "#define RF_FS_IN_DECL(type, name, sem) type name : sem;\n"
        "#define RF_FS_IN(name) input.name\n"
        "#define RF_FS_OUTPUT_STRUCT_BEGIN struct PSOutput {\n"
        "#define RF_FS_OUTPUT_STRUCT_END };\n"
        "#define RF_OUTPUT_ATTR_COLOR float4 color : SV_Target0;\n"
        "#define RF_OUTPUT_ATTR_VELOCITY float4 velocity : SV_Target1;\n"
        "#define RF_OUTPUT_ATTR_DEPTH float depth : SV_Depth;\n"
        "#define RF_FS_OUT_DECL\n"
        "#define RF_FS_MAIN_BEGIN_PLAIN float4 main(PSInput input) : SV_Target0 {\n"
        "#define RF_FS_MAIN_BEGIN_MRT PSOutput main(PSInput input) {\n"
        "#define RF_FS_OUTPUT_OBJ_DECL PSOutput o;\n"
        "#define RF_FS_WRITE_COLOR_PLAIN(v) return v;\n"
        "#define RF_FS_WRITE_COLOR_MRT(v) o.color = v;\n"
        "#define RF_FS_WRITE_VELOCITY_MRT(v) o.velocity = v;\n"
        "#define RF_FS_WRITE_DEPTH_MRT(expr) o.depth = expr;\n"
        "#define RF_FS_MAIN_END_PLAIN }\n"
        "#define RF_FS_MAIN_END_MRT \\\n"
        "    return o; \\\n"
        "}\n"
        "#define RF_SAMPLE(tex, samp, uv) tex.Sample(samp, uv)\n"
        "#define RF_SAMPLE_LOD(tex, samp, uv, lod) tex.SampleLevel(samp, uv, lod)\n"
        "float2 RF_TEXSIZE(Texture2D t) { uint w, h; t.GetDimensions(w, h); return float2(w, h); }\n"
        "float2 RF_TEXSIZE_MIP(Texture2D t, int mip) { uint w, h, l; t.GetDimensions((uint)mip, w, h, l); return float2(w, h); }\n"
        "#define RF_TEXTURE2D(name, bind, reg) Texture2D name : register(reg, space2);\n"
        "#define RF_SAMPLER(name, bind, reg) SamplerState name : register(reg, space2);\n"
        "#define RF_PALETTE_BILINEAR_SIG float4 rfPaletteBilinear(Texture2D t, SamplerState s, float2 uv)\n"
        "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(tex, samp, uv)\n"
        "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) t.SampleLevel(s, uv, mip)\n";
}

} // namespace

std::string rfShaderGenPreamble(RFShaderLang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth) {
    std::string out;
    emitCommonTokens(out);
    if (language == RF_SHADER_LANG_HLSL) {
        out += "#define RF_MAT4 row_major float4x4\n";
        emitHLSLLangTokens(out, maxDrawInstances);
        out +=
            "#define RF_FRAG_Z (1.0 - input.position.z)\n"
            "#define RF_FS_DEPTH_EXPR(z) (1.0 - (z))\n"
            "#define RF_Z_DEPTH_DECL static float rfZTexDepth;\n"
            "#define RF_UNIFORM(name, reg, space, bind) cbuffer name : register(reg, space) {\n";
    } else {
        out +=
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
            "#define RF_MAT4 mat4\n";
        out += "#define RF_MAX_DRAW_INSTANCES " + std::to_string(maxDrawInstances) + "\n";
        emitGLSLLangTokens(out);
        if (reversedDepth) {
            out +=
                "#define RF_FRAG_Z (1.0 - gl_FragCoord.z)\n"
                "#define RF_FS_DEPTH_EXPR(z) (1.0 - (z))\n";
        } else {
            out +=
                "#define RF_FRAG_Z gl_FragCoord.z\n"
                "#define RF_FS_DEPTH_EXPR(z) (z)\n";
        }
        out += "#define RF_Z_DEPTH_DECL float rfZTexDepth;\n";
        if (explicitBindings) {
            out += "#define RF_TEXTURE2D(name, bind, reg) layout(binding = bind) uniform sampler2D name;\n";
            out += "#define RF_UNIFORM(name, reg, space, bind) layout(std140, binding = bind) uniform name {\n";
        } else {
            out += "#define RF_TEXTURE2D(name, bind, reg) uniform sampler2D name;\n";
            out += "#define RF_UNIFORM(name, reg, space, bind) layout(std140) uniform name {\n";
        }
    }
    out += "#define RF_UNIFORM_END };\n";
    return out;
}

} // namespace rainfall::shader
