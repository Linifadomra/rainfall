#include "shader_gen_dialect.h"
#include "rainfall/render/gpu/gpu.h"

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

void emitHlslTokens(std::string& out) {
    out +=
        "#define RF_MAT4 row_major float4x4\n"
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
        "#define RF_FS_SCREEN_X RF_FS_IN(position).x\n"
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
        "#define RF_SAMPLERS_BEGIN\n"
        "#define RF_SAMPLERS_END\n"
        "#define RF_SAMPLE(tex, samp, uv) tex.Sample(samp, uv)\n"
        "#define RF_SAMPLE_BIAS(tex, samp, uv, b) tex.SampleBias(samp, uv, b)\n"
        "#define RF_SAMPLE_LOD(tex, samp, uv, lod) tex.SampleLevel(samp, uv, lod)\n"
        "float2 rfTexSize(Texture2D t) { uint w, h; t.GetDimensions(w, h); return float2(w, h); }\n"
        "#define RF_TEXSIZE(tex) rfTexSize(tex)\n"
        "float2 rfTexSizeMip(Texture2D t, int mip) { uint w, h, l; t.GetDimensions((uint)mip, w, h, l); return float2(w, h); }\n"
        "#define RF_TEXSIZE_MIP(tex, mip) rfTexSizeMip(tex, mip)\n"
        "#define RF_SAMPLER(name, bind, reg) SamplerState name : register(reg, space2);\n"
        "#define RF_PALETTE_BILINEAR_SIG float4 rfPaletteBilinear(Texture2D t, SamplerState s, float2 uv)\n"
        "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(tex, samp, uv)\n"
        "#define RF_PALETTE_BILINEAR0_SIG float4 rfPaletteBilinear0(Texture2D t, SamplerState s, float2 uv)\n"
        "#define RF_PALETTE_BILINEAR0_CALL(tex, samp, uv) rfPaletteBilinear0(tex, samp, uv)\n"
        "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) t.SampleLevel(s, uv, mip)\n";
}

} // namespace

std::string preamble(int maxDrawInstances) {
    std::string out;
    emitCommonTokens(out);
    out += "#define RF_MAX_DRAW_INSTANCES " + std::to_string(maxDrawInstances) + "\n";
    emitHlslTokens(out);

    out +=
        "#define RF_FRAG_Z (1.0 - input.position.z)\n"
        "#define RF_FS_DEPTH_EXPR(z) (1.0 - (z))\n"
        "#define RF_Z_DEPTH_DECL static float rfZTexDepth;\n"
        "#define RF_Z_DEPTH_LOCAL_INIT(fragZ) rfZTexDepth = fragZ;\n"
        "#define RF_APPLY_ZTEX_SIG float4 rfApplyZTexture(float4 texSample, float fragZ, uint zOp, uint zFmt, float zBias)\n"
        "#define RF_APPLY_ZTEX(s, fragZ, op, fmt, bias) rfApplyZTexture(s, fragZ, op, fmt, bias)\n"
        "#define RF_DUMMY_BONE_UNIFORMS\n"
        "#define RF_DUMMY_PALETTE_UNIFORMS\n"
        "#define RF_TEXTURE2D(name, bind, reg) Texture2D name : register(reg, space2);\n"
        "#define RF_UNIFORM(name, reg, space, bind) cbuffer name : register(reg, space) {\n";
#if HAS_STRATUS_RENDERER
    for (int i = 0; i < 8; i++) {
        const std::string slot = std::to_string(i);
        out += "#define RF_SLOT_t" + slot + " " + slot + "\n";
        out += "#define RF_SLOT_s" + slot + " " + slot + "\n";
    }
    out += "#define RF_SLOT_space1_b0 0\n"
           "#define RF_SLOT_space1_b1 1\n"
           "#define RF_SLOT_space1_b2 2\n"
           "#define RF_SLOT_space3_b0 3\n"
           "#define RF_SLOT_space3_b1 4\n"
           "#undef RF_TEXTURE2D\n"
           "#undef RF_SAMPLER\n"
           "#undef RF_UNIFORM\n"
           "#define RF_TEXTURE2D(name, bind, reg) [[vk::binding(RF_SLOT_##reg, 0)]] Texture2D "
           "name;\n"
           "#define RF_SAMPLER(name, bind, reg) [[vk::binding(RF_SLOT_##reg, 1)]] SamplerState "
           "name;\n"
           "#define RF_UNIFORM(name, reg, space, bind) [[vk::binding(RF_SLOT_##space##_##reg, "
           "3)]] cbuffer name {\n";
#endif
    out += "#define RF_UNIFORM_END };\n";
    return out;
}

} // namespace rainfall::shader
