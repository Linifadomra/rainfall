#include "shader_gen_dialect.h"
#include "rainfall/render/gpu/gpu.h"

// Per-backend unified preamble for a unified shader gen
#include <regex>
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

struct Token {
    const char* glsl;
    const char* hlsl;
    const char* msl;
};

const Token kShaderLangTokens[] = {
    { "#define RF_MAT4 mat4\n",
      "#define RF_MAT4 row_major float4x4\n",
      "#define RF_MAT4 float4x4\n" },
    { "#define float2 vec2\n",   "", "" },
    { "#define float3 vec3\n",   "", "" },
    { "#define float4 vec4\n",   "", "" },
    { "#define float4x4 mat4\n", "", "" },
    { "#define int2 ivec2\n",    "", "" },
    { "#define int3 ivec3\n",    "", "" },
    { "#define int4 ivec4\n",    "", "" },
    { "#define uint2 uvec2\n",   "", "" },
    { "#define uint3 uvec3\n",   "", "" },
    { "#define uint4 uvec4\n",   "", "" },
    { "#define mul(a, b) ((a) * (b))\n", "", "#define mul(a, b) (transpose(a) * (b))\n" },
    { "#define lerp(a, b, t) mix(a, b, t)\n", "", "#define lerp(a, b, t) mix(a, b, t)\n" },
    { "#define frac(x) fract(x)\n", "", "#define frac(x) fract(x)\n" },
    { "#define fmod(x, y) mod(x, y)\n", "", "#define fmod(x, y) fmod(x, y)\n" },
    { "#define ddx(x) dFdx(x)\n", "", "#define ddx(x) dfdx(x)\n" },
    { "#define ddy(x) dFdy(x)\n", "", "#define ddy(x) dfdy(x)\n" },
    { "#define saturate(x) clamp(x, 0.0, 1.0)\n", "", "#define saturate(x) clamp(x, 0.0, 1.0)\n" },

    { "#define RF_VS_INPUT_BEGIN\n",
      "#define RF_VS_INPUT_BEGIN struct VSInput {\n",
      "#define RF_VS_INPUT_BEGIN struct VSInput {\n" },
    { "#define RF_VS_INPUT_END\n",
      "#define RF_VS_INPUT_END };\n",
      "#define RF_VS_INPUT_END };\n" },
    { "",
      "#define RF_ATTR(loc, type, name) type name : TEXCOORD##loc;\n",
      "#define RF_ATTR(loc, type, name) type name [[attribute(loc)]];\n" },
    { "#define RF_INSTANCE_DECL\n",
      "#define RF_INSTANCE_DECL uint instanceID : SV_InstanceID;\n",
      "#define RF_INSTANCE_DECL\n" },
    { "",
      "#define RF_IN(name) input.name\n",
      "#define RF_IN(name) input.name\n" },
    { "#define RF_INSTANCE_ID gl_InstanceID\n",
      "#define RF_INSTANCE_ID input.instanceID\n",
      "#define RF_INSTANCE_ID instanceID\n" },
    { "#define RF_VS_OUTPUT_BEGIN\n",
      "#define RF_VS_OUTPUT_BEGIN struct VSOutput {\n",
      "#define RF_VS_OUTPUT_BEGIN struct VSOutput {\n" },
    { "#define RF_VS_OUTPUT_END\n",
      "#define RF_VS_OUTPUT_END };\n",
      "#define RF_VS_OUTPUT_END };\n" },
    { "",
      "#define RF_OUT_DECL(type, name, sem) type name : sem;\n",
      "#define RF_OUT_DECL(type, name, sem) type name [[user(sem)]];\n" },
    { "#define RF_OUT_POSITION_DECL\n",
      "#define RF_OUT_POSITION_DECL float4 position : SV_Position;\n",
      "#define RF_OUT_POSITION_DECL float4 position [[position]];\n" },
    { "",
      "#define RF_OUT(name) output.name\n",
      "#define RF_OUT(name) output.name\n" },
    { "#define RF_OUT_POSITION gl_Position\n",
      "#define RF_OUT_POSITION output.position\n",
      "#define RF_OUT_POSITION output.position\n" },
    { "#define RF_VS_MAIN_BEGIN void main() {\n",
      "#define RF_VS_MAIN_BEGIN \\\n"
      "VSOutput main(VSInput input) { \\\n"
      "    VSOutput output;\n",
      "#define RF_VS_MAIN_BEGIN \\\n"
      "vertex VSOutput main0(VSInput input [[stage_in]], \\\n"
      "                      uint instanceID [[instance_id]], \\\n"
      "                      constant DrawUniforms& uniforms_draw [[buffer(0)]], \\\n"
      "                      constant StateUniforms& uniforms_state [[buffer(1)]], \\\n"
      "                      constant BoneUniforms& uniforms_bone [[buffer(2)]]) { \\\n"
      "    constant auto& u_draw = uniforms_draw.u_draw; \\\n"
      "    constant auto& u_projection = uniforms_state.u_projection; \\\n"
      "    constant auto& u_texMtx = uniforms_state.u_texMtx; \\\n"
      "    constant auto& u_ptTexMtx = uniforms_state.u_ptTexMtx; \\\n"
      "    constant auto& u_lights = uniforms_state.u_lights; \\\n"
      "    constant auto& u_matColor = uniforms_state.u_matColor; \\\n"
      "    constant auto& u_ambColor = uniforms_state.u_ambColor; \\\n"
      "    constant auto& u_lightMask = uniforms_state.u_lightMask; \\\n"
      "    constant auto& u_timeVec = uniforms_state.u_timeVec; \\\n"
      "    constant auto& u_boneMtx = uniforms_bone.u_boneMtx; \\\n"
      "    constant auto& u_hasBones = uniforms_bone.u_hasBones; \\\n"
      "    constant auto& u_boneNrmMtx = uniforms_bone.u_boneNrmMtx; \\\n"
      "    VSOutput output;\n" },
    { "#define RF_VS_MAIN_END }\n",
      "#define RF_VS_MAIN_END \\\n"
      "    return output; \\\n"
      "}\n",
      "#define RF_VS_MAIN_END \\\n"
      "    return output; \\\n"
      "}\n" },
    { "#define RF_FS_INPUT_BEGIN\n",
      "#define RF_FS_INPUT_BEGIN struct PSInput {\n",
      "#define RF_FS_INPUT_BEGIN struct PSInput {\n" },
    { "#define RF_FS_INPUT_END\n",
      "#define RF_FS_INPUT_END };\n",
      "#define RF_FS_INPUT_END };\n" },
    { "#define RF_FS_POSITION_DECL\n",
      "#define RF_FS_POSITION_DECL float4 position : SV_Position;\n",
      "#define RF_FS_POSITION_DECL float4 position [[position]];\n" },
    { "",
      "#define RF_FS_IN_DECL(type, name, sem) type name : sem;\n",
      "#define RF_FS_IN_DECL(type, name, sem) type name [[user(sem)]];\n" },
    { "",
      "#define RF_FS_IN(name) input.name\n",
      "#define RF_FS_IN(name) input.name\n" },
    { "#define RF_FS_SCREEN_X gl_FragCoord.x\n",
      "#define RF_FS_SCREEN_X RF_FS_IN(position).x\n",
      "#define RF_FS_SCREEN_X RF_FS_IN(position).x\n" },
    { "#define RF_FS_OUTPUT_STRUCT_BEGIN\n",
      "#define RF_FS_OUTPUT_STRUCT_BEGIN struct PSOutput {\n",
      "#define RF_FS_OUTPUT_STRUCT_BEGIN struct PSOutput {\n" },
    { "#define RF_FS_OUTPUT_STRUCT_END\n",
      "#define RF_FS_OUTPUT_STRUCT_END };\n",
      "#define RF_FS_OUTPUT_STRUCT_END };\n" },
    { "#define RF_OUTPUT_ATTR_COLOR\n",
      "#define RF_OUTPUT_ATTR_COLOR float4 color : SV_Target0;\n",
      "#define RF_OUTPUT_ATTR_COLOR float4 color [[color(0)]];\n" },
    { "#define RF_OUTPUT_ATTR_VELOCITY\n",
      "#define RF_OUTPUT_ATTR_VELOCITY float4 velocity : SV_Target1;\n",
      "#define RF_OUTPUT_ATTR_VELOCITY float4 velocity [[color(1)]];\n" },
    { "#define RF_OUTPUT_ATTR_DEPTH\n",
      "#define RF_OUTPUT_ATTR_DEPTH float depth : SV_Depth;\n",
      "#define RF_OUTPUT_ATTR_DEPTH float depth [[depth(any)]];\n" },
    { "#define RF_FS_OUT_DECL out vec4 fragColor;\n",
      "#define RF_FS_OUT_DECL\n",
      "#define RF_FS_OUT_DECL\n" },
    { "#define RF_FS_MAIN_BEGIN_PLAIN void main() {\n",
      "#define RF_FS_MAIN_BEGIN_PLAIN float4 main(PSInput input) : SV_Target0 {\n",
      "#define RF_FS_MAIN_BEGIN_PLAIN \\\n"
      "fragment float4 main0(PSInput input [[stage_in]], \\\n"
      "                      constant FSUniforms& uniforms [[buffer(0)]], \\\n"
      "                      constant FSPaletteUniforms& palette [[buffer(1)]], \\\n"
      "                      FSSamplers samplers) { \\\n"
      "    constant auto& u_tevReg = uniforms.u_tevReg; \\\n"
      "    constant auto& u_kColor = uniforms.u_kColor; \\\n"
      "    constant auto& u_fsMatColor = uniforms.u_fsMatColor; \\\n"
      "    constant auto& u_fsAmbColor = uniforms.u_fsAmbColor; \\\n"
      "    constant auto& u_fogColor = uniforms.u_fogColor; \\\n"
      "    constant auto& u_fogParams = uniforms.u_fogParams; \\\n"
      "    constant auto& u_indTexMtx = uniforms.u_indTexMtx; \\\n"
      "    constant auto& u_indTexMtxScale = uniforms.u_indTexMtxScale; \\\n"
      "    constant auto& u_texCoordManual = uniforms.u_texCoordManual; \\\n"
      "    constant auto& u_texSize = uniforms.u_texSize; \\\n"
      "    constant auto& u_timeVec = uniforms.u_timeVec; \\\n"
      "    constant auto& u_texCoordScale = uniforms.u_texCoordScale; \\\n"
      "    constant auto& u_fogRangeK = uniforms.u_fogRangeK; \\\n"
      "    constant auto& u_palette = palette.u_palette;\n" },
    { "#define RF_FS_MAIN_BEGIN_MRT void main() {\n",
      "#define RF_FS_MAIN_BEGIN_MRT PSOutput main(PSInput input) {\n",
      "#define RF_FS_MAIN_BEGIN_MRT \\\n"
      "fragment PSOutput main0(PSInput input [[stage_in]], \\\n"
      "                       constant FSUniforms& uniforms [[buffer(0)]], \\\n"
      "                       constant FSPaletteUniforms& palette [[buffer(1)]], \\\n"
      "                       FSSamplers samplers) { \\\n"
      "    constant auto& u_tevReg = uniforms.u_tevReg; \\\n"
      "    constant auto& u_kColor = uniforms.u_kColor; \\\n"
      "    constant auto& u_fsMatColor = uniforms.u_fsMatColor; \\\n"
      "    constant auto& u_fsAmbColor = uniforms.u_fsAmbColor; \\\n"
      "    constant auto& u_fogColor = uniforms.u_fogColor; \\\n"
      "    constant auto& u_fogParams = uniforms.u_fogParams; \\\n"
      "    constant auto& u_indTexMtx = uniforms.u_indTexMtx; \\\n"
      "    constant auto& u_indTexMtxScale = uniforms.u_indTexMtxScale; \\\n"
      "    constant auto& u_texCoordManual = uniforms.u_texCoordManual; \\\n"
      "    constant auto& u_texSize = uniforms.u_texSize; \\\n"
      "    constant auto& u_timeVec = uniforms.u_timeVec; \\\n"
      "    constant auto& u_texCoordScale = uniforms.u_texCoordScale; \\\n"
      "    constant auto& u_fogRangeK = uniforms.u_fogRangeK; \\\n"
      "    constant auto& u_palette = palette.u_palette;\n" },
    { "#define RF_FS_OUTPUT_OBJ_DECL\n",
      "#define RF_FS_OUTPUT_OBJ_DECL PSOutput o;\n",
      "#define RF_FS_OUTPUT_OBJ_DECL PSOutput o;\n" },
    { "#define RF_FS_WRITE_COLOR_PLAIN(v) fragColor = v;\n",
      "#define RF_FS_WRITE_COLOR_PLAIN(v) return v;\n",
      "#define RF_FS_WRITE_COLOR_PLAIN(v) return v;\n" },
    { "#define RF_FS_WRITE_COLOR_MRT(v) fragColor = v;\n",
      "#define RF_FS_WRITE_COLOR_MRT(v) o.color = v;\n",
      "#define RF_FS_WRITE_COLOR_MRT(v) o.color = v;\n" },
    { "#define RF_FS_WRITE_VELOCITY_MRT(v)\n",
      "#define RF_FS_WRITE_VELOCITY_MRT(v) o.velocity = v;\n",
      "#define RF_FS_WRITE_VELOCITY_MRT(v) o.velocity = v;\n" },
    { "#define RF_FS_WRITE_DEPTH_MRT(expr) gl_FragDepth = expr;\n",
      "#define RF_FS_WRITE_DEPTH_MRT(expr) o.depth = expr;\n",
      "#define RF_FS_WRITE_DEPTH_MRT(expr) o.depth = expr;\n" },
    { "#define RF_FS_MAIN_END_PLAIN }\n",
      "#define RF_FS_MAIN_END_PLAIN }\n",
      "#define RF_FS_MAIN_END_PLAIN }\n" },
    { "#define RF_FS_MAIN_END_MRT }\n",
      "#define RF_FS_MAIN_END_MRT \\\n"
      "    return o; \\\n"
      "}\n",
      "#define RF_FS_MAIN_END_MRT \\\n"
      "    return o; \\\n"
      "}\n" },
    { "#define RF_SAMPLERS_BEGIN\n",
      "#define RF_SAMPLERS_BEGIN\n",
      "#define RF_SAMPLERS_BEGIN struct FSSamplers {\n" },
    { "#define RF_SAMPLERS_END\n",
      "#define RF_SAMPLERS_END\n",
      "#define RF_SAMPLERS_END };\n" },
    { "#define RF_SAMPLE(tex, samp, uv) texture(tex, uv)\n",
      "#define RF_SAMPLE(tex, samp, uv) tex.Sample(samp, uv)\n",
      "#define RF_SAMPLE(tex, samp, uv) samplers.tex.sample(samplers.samp, uv)\n" },
    { "#define RF_SAMPLE_BIAS(tex, samp, uv, b) texture(tex, uv, b)\n",
      "#define RF_SAMPLE_BIAS(tex, samp, uv, b) tex.SampleBias(samp, uv, b)\n",
      "#define RF_SAMPLE_BIAS(tex, samp, uv, b) samplers.tex.sample(samplers.samp, uv, ::bias(b))\n" },
    { "#define RF_SAMPLE_LOD(tex, samp, uv, lod) textureLod(tex, uv, lod)\n",
      "#define RF_SAMPLE_LOD(tex, samp, uv, lod) tex.SampleLevel(samp, uv, lod)\n",
      "#define RF_SAMPLE_LOD(tex, samp, uv, lod) samplers.tex.sample(samplers.samp, uv, level(lod))\n" },
    { "#define rfTexSize(tex) vec2(textureSize(tex, 0))\n"
      "#define RF_TEXSIZE(tex) vec2(textureSize(tex, 0))\n",
      "float2 rfTexSize(Texture2D t) { uint w, h; t.GetDimensions(w, h); return float2(w, h); }\n"
      "#define RF_TEXSIZE(tex) rfTexSize(tex)\n",
      "inline float2 rfTexSize(texture2d<float> t) { return float2(t.get_width(), t.get_height()); }\n"
      "#define RF_TEXSIZE(tex) float2(samplers.tex.get_width(), samplers.tex.get_height())\n" },
    { "#define rfTexSizeMip(tex, mip) vec2(textureSize(tex, mip))\n"
      "#define RF_TEXSIZE_MIP(tex, mip) vec2(textureSize(tex, mip))\n",
      "float2 rfTexSizeMip(Texture2D t, int mip) { uint w, h, l; t.GetDimensions((uint)mip, w, h, l); return float2(w, h); }\n"
      "#define RF_TEXSIZE_MIP(tex, mip) rfTexSizeMip(tex, mip)\n",
      "inline float2 rfTexSizeMip(texture2d<float> t, int mip) { return float2(t.get_width(mip), t.get_height(mip)); }\n"
      "#define RF_TEXSIZE_MIP(tex, mip) float2(samplers.tex.get_width(mip), samplers.tex.get_height(mip))\n" },
    { "#define RF_SAMPLER(name, bind, reg)\n",
      "#define RF_SAMPLER(name, bind, reg) SamplerState name : register(reg, space2);\n",
      "#define RF_SAMPLER(name, bind, reg) sampler name [[sampler(bind - 2)]];\n" },
    { "#define RF_PALETTE_BILINEAR_SIG vec4 rfPaletteBilinear(sampler2D t, vec2 uv)\n",
      "#define RF_PALETTE_BILINEAR_SIG float4 rfPaletteBilinear(Texture2D t, SamplerState s, float2 uv)\n",
      "#define RF_PALETTE_BILINEAR_SIG inline float4 rfPaletteBilinear(texture2d<float> t, sampler s, constant float4* u_palette, float2 uv)\n" },
    { "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(tex, uv)\n",
      "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(tex, samp, uv)\n",
      "#define RF_PALETTE_BILINEAR_CALL(tex, samp, uv) rfPaletteBilinear(samplers.tex, samplers.samp, u_palette, uv)\n" },
    { "#define RF_PALETTE_BILINEAR0_SIG vec4 rfPaletteBilinear0(sampler2D t, vec2 uv)\n",
      "#define RF_PALETTE_BILINEAR0_SIG float4 rfPaletteBilinear0(Texture2D t, SamplerState s, float2 uv)\n",
      "#define RF_PALETTE_BILINEAR0_SIG inline float4 rfPaletteBilinear0(texture2d<float> t, sampler s, constant float4* u_palette, float2 uv)\n" },
    { "#define RF_PALETTE_BILINEAR0_CALL(tex, samp, uv) rfPaletteBilinear0(tex, uv)\n",
      "#define RF_PALETTE_BILINEAR0_CALL(tex, samp, uv) rfPaletteBilinear0(tex, samp, uv)\n",
      "#define RF_PALETTE_BILINEAR0_CALL(tex, samp, uv) rfPaletteBilinear0(samplers.tex, samplers.samp, u_palette, uv)\n" },
    { "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) textureLod(t, uv, mip)\n",
      "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) t.SampleLevel(s, uv, mip)\n",
      "#define RF_PALETTE_BILINEAR_TEXLOD(uv, mip) t.sample(s, uv, level(mip))\n" },
};

void emitLangTokens(std::string& out, Lang language) {
    for (const Token& token : kShaderLangTokens) {
        if (language == Lang::Hlsl) out += token.hlsl;
        else if (language == Lang::Msl) out += token.msl;
        else out += token.glsl;
    }
}

} // namespace

std::string preamble(Lang language, bool explicitBindings,
                                int maxDrawInstances, bool reversedDepth) {
    std::string out;
    if (language == Lang::Msl) {
        out += "#include <metal_stdlib>\nusing namespace metal;\n";
    }
    emitCommonTokens(out);
    out += "#define RF_MAX_DRAW_INSTANCES " + std::to_string(maxDrawInstances) + "\n";
    emitLangTokens(out, language);

    if (language == Lang::Hlsl) {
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
    } else if (language == Lang::Msl) {
        out +=
            "#define discard discard_fragment()\n"
            "#define RF_FRAG_Z (1.0 - input.position.z)\n"
            "#define RF_FS_DEPTH_EXPR(z) (1.0 - (z))\n"
            "#define RF_Z_DEPTH_DECL\n"
            "#define RF_Z_DEPTH_LOCAL_INIT(fragZ) float rfZTexDepth = fragZ;\n"
            "#define RF_APPLY_ZTEX_SIG float4 rfApplyZTexture(float4 texSample, float fragZ, uint zOp, uint zFmt, float zBias, thread float& rfZTexDepth)\n"
            "#define RF_APPLY_ZTEX(s, fragZ, op, fmt, bias) rfApplyZTexture(s, fragZ, op, fmt, bias, rfZTexDepth)\n"
            "#define RF_DUMMY_BONE_UNIFORMS struct BoneUniforms { float4x4 u_boneMtx[1]; uint u_hasBones; float4 u_boneNrmMtx[1]; };\n"
            "#define RF_DUMMY_PALETTE_UNIFORMS struct FSPaletteUniforms { float4 u_palette[1]; };\n"
            "#define RF_TEXTURE2D(name, bind, reg) texture2d<float> name [[texture(bind - 2)]];\n"
            "#define RF_UNIFORM(name, reg, space, bind) struct name {\n";
    } else {
        out += reversedDepth
            ? "#define RF_FRAG_Z (1.0 - gl_FragCoord.z)\n"
              "#define RF_FS_DEPTH_EXPR(z) (1.0 - (z))\n"
            : "#define RF_FRAG_Z gl_FragCoord.z\n"
              "#define RF_FS_DEPTH_EXPR(z) (z)\n";
        out +=
            "#define RF_Z_DEPTH_DECL float rfZTexDepth;\n"
            "#define RF_Z_DEPTH_LOCAL_INIT(fragZ) rfZTexDepth = fragZ;\n"
            "#define RF_APPLY_ZTEX_SIG float4 rfApplyZTexture(float4 texSample, float fragZ, uint zOp, uint zFmt, float zBias)\n"
            "#define RF_APPLY_ZTEX(s, fragZ, op, fmt, bias) rfApplyZTexture(s, fragZ, op, fmt, bias)\n"
            "#define RF_DUMMY_BONE_UNIFORMS\n"
            "#define RF_DUMMY_PALETTE_UNIFORMS\n";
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

std::string depthToIA8Preamble(Lang language, bool explicitBindings,
                                          bool flipDepth) {
    std::string out;
    if (language == Lang::Hlsl) {
        out +=
            "Texture2D<float> depthTex : register(t0, space2);\n"
            "SamplerState depthSamp : register(s0, space2);\n"
            "cbuffer DepthParams : register(b0, space3) {\n"
            "    float4 srcRect;\n"
            "};\n"
            "#define RF_IA8_VS_PREAMBLE struct VSOutput {\\\n"
            "    float4 position : SV_Position;\\\n"
            "    float2 texcoord : TEXCOORD0;\\\n"
            "};\n"
            "#define RF_IA8_VS_SIGNATURE VSOutput VSMain(uint vertexID : SV_VertexID) {\\\n"
            "    VSOutput o;\n"
            "#define RF_IA8_VS_END \\\n"
            "    return o;\\\n"
            "}\n"
            "#define RF_IA8_VERTEX_ID vertexID\n"
            "#define RF_IA8_VS_POSITION o.position\n"
            "#define RF_IA8_VS_TEXCOORD o.texcoord = float2(uv.x, 1.0 - uv.y);\n"
            "#define RF_IA8_FS_SIGNATURE float4 PSMain(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {\n"
            "#define RF_IA8_SRC_UV float2 srcUV = srcRect.xy + uv * srcRect.zw;\n";
        out += flipDepth
            ? "#define RF_IA8_DEPTH (1.0 - depthTex.Sample(depthSamp, srcUV))\n"
            : "#define RF_IA8_DEPTH depthTex.Sample(depthSamp, srcUV)\n";
        out +=
            "#define RF_IA8_WRITE(x) return x;\n"
            "#define RF_IA8_END }\n";
        return out;
    }

    if (language == Lang::Msl) {
        out +=
            "#include <metal_stdlib>\n"
            "using namespace metal;\n"
            "struct DepthParams {\n"
            "    float4 srcRect;\n"
            "};\n"
            "#define RF_IA8_VS_PREAMBLE struct VSOutput {\\\n"
            "    float4 position [[position]];\\\n"
            "    float2 texcoord [[user(TEXCOORD0)]];\\\n"
            "};\n"
            "#define RF_IA8_VS_SIGNATURE vertex VSOutput VSMain(uint vertexID [[vertex_id]]) {\\\n"
            "    VSOutput o;\n"
            "#define RF_IA8_VS_END \\\n"
            "    return o;\\\n"
            "}\n"
            "#define RF_IA8_VERTEX_ID vertexID\n"
            "#define RF_IA8_VS_POSITION o.position\n"
            "#define RF_IA8_VS_TEXCOORD o.texcoord = float2(uv.x, 1.0 - uv.y);\n"
            "#define RF_IA8_FS_SIGNATURE fragment float4 PSMain(float4 pos [[position]], \\\n"
            "                                                    float2 uv [[user(TEXCOORD0)]], \\\n"
            "                                                    constant DepthParams& params [[buffer(0)]], \\\n"
            "                                                    texture2d<float> depthTex [[texture(0)]], \\\n"
            "                                                    sampler depthSamp [[sampler(0)]]) {\n"
            "#define RF_IA8_SRC_UV float2 srcUV = params.srcRect.xy + uv * params.srcRect.zw;\n";
        out += flipDepth
            ? "#define RF_IA8_DEPTH (1.0 - depthTex.sample(depthSamp, srcUV).r)\n"
            : "#define RF_IA8_DEPTH depthTex.sample(depthSamp, srcUV).r\n";
        out +=
            "#define RF_IA8_WRITE(x) return x;\n"
            "#define RF_IA8_END }\n";
        return out;
    }

    out +=
        "#define float2 vec2\n"
        "#define float4 vec4\n"
        "#define fmod(x, y) mod(x, y)\n"
        "#define RF_IA8_VS_PREAMBLE\n"
        "#define RF_IA8_VS_SIGNATURE void main() {\n"
        "#define RF_IA8_VS_END }\n"
        "#define RF_IA8_VERTEX_ID gl_VertexID\n"
        "#define RF_IA8_VS_POSITION gl_Position\n"
        "#define RF_IA8_VS_TEXCOORD\n"
        "#define RF_IA8_FS_SIGNATURE void main() {\n"
        "#define RF_IA8_SRC_UV vec2 dstUV = gl_FragCoord.xy / uDstSize; "
        "vec2 srcUV = uSrcRect.xy + dstUV * uSrcRect.zw;\n"
        "#define RF_IA8_END }\n";

    if (explicitBindings) {
        out +=
            "layout(binding = 0) uniform sampler2D uDepthTex;\n"
            "layout(binding = 1, std140) uniform DepthCopyParams {\n"
            "    vec4 uSrcRect;\n"
            "    vec2 uDstSize;\n"
            "};\n"
            "layout(location = 0) out vec4 fragColor;\n";
    } else {
        out +=
            "uniform sampler2D uDepthTex;\n"
            "uniform vec4 uSrcRect;\n"
            "uniform vec2 uDstSize;\n"
            "out vec4 fragColor;\n";
    }
    out += flipDepth ? "#define RF_IA8_DEPTH (1.0 - texture(uDepthTex, srcUV).r)\n"
                     : "#define RF_IA8_DEPTH texture(uDepthTex, srcUV).r\n";
    out += "#define RF_IA8_WRITE(x) fragColor = x;\n";
    return out;
}

std::string bootstrapPreamble(Lang language, bool fragment,
                                         int maxDrawInstances, bool explicitBindings,
                                         bool boneWithPrev, bool drawArray) {
    std::string out;
    if (language == Lang::Hlsl) {
        if (!fragment) {
            if (drawArray) {
                out += "struct DrawXform {\n";
                out += "    row_major float4x4 modelView;\n";
#if RF_GPU_MOTION_VECTORS
                out += "    row_major float4x4 prevModelView;\n";
#endif
                out += "    float4 normalMtx[3];\n";
                out += "};\n";
                out += "cbuffer DrawUniforms : register(b0, space1) {\n";
                out += "    DrawXform u_draw[" + std::to_string(maxDrawInstances) + "];\n";
                out += "};\n";
            } else {
                out += "cbuffer DrawUniforms : register(b0, space1) {\n";
                out += "    row_major float4x4 u_modelView[1];\n";
                out += "};\n";
            }
            out += "cbuffer BoneUniforms : register(b2, space1) {\n";
            out += "    row_major float4x4 u_boneMtx[20];\n";
            out += "    uint u_hasBones;\n";
            out += "    uint _bonePad0, _bonePad1, _bonePad2;\n";
            out += "};\n";
            out += "cbuffer StateUniforms : register(b1, space1) {\n";
            out += "    row_major float4x4 u_projection;\n";
            out += "};\n\n";
            out += "struct VSInput {\n";
            out += "    float3 position : TEXCOORD0;\n";
            out += "    float3 normal   : TEXCOORD1;\n";
            out += "    float4 color0   : TEXCOORD2;\n";
            out += "    float4 color1   : TEXCOORD3;\n";
            out += "    float2 tex0     : TEXCOORD4;\n";
            out += "    float2 tex1     : TEXCOORD5;\n";
            out += "    uint boneIdx    : TEXCOORD6;\n";
            out += "    uint instanceID : SV_InstanceID;\n";
            out += "};\n\n";
            out += "struct VSOutput {\n";
            out += "    float4 position : SV_Position;\n";
            out += "    float4 color0   : COLOR0;\n";
            out += "};\n\n";
            out += "#define RF_BOOT_INPUT(name) input.name\n";
            out += "#define RF_BOOT_MUL(a, b) mul(a, b)\n";
            out += drawArray ? "#define RF_BOOT_MODELVIEW u_draw[input.instanceID].modelView\n"
                             : "#define RF_BOOT_MODELVIEW u_modelView[0]\n";
            out += "#define RF_BOOT_VS_POSITION output.position\n";
            out += "#define RF_BOOT_VS_COLOR_OUT output.color0\n";
            out += "#define RF_BOOT_VS_MAIN VSOutput main(VSInput input) {\\\n    VSOutput output;\n";
            out += "#define RF_BOOT_VS_END \\\n    return output;\\\n}\n";
        } else {
            out += "struct PSInput {\n";
            out += "    float4 position : SV_Position;\n";
            out += "    float4 color0   : COLOR0;\n";
            out += "};\n\n";
            out += "#define RF_BOOT_FS_COLOR input.color0\n";
            out += "#define RF_BOOT_FS_WRITE(x) return x;\n";
            out += "#define RF_BOOT_FS_MAIN float4 main(PSInput input) : SV_Target0 {\n";
            out += "#define RF_BOOT_FS_END }\n";
        }
        return out;
    }

    if (language == Lang::Msl) {
        out += "#include <metal_stdlib>\nusing namespace metal;\n";
        if (!fragment) {
            if (drawArray) {
                out += "struct DrawXform {\n";
                out += "    float4x4 modelView;\n";
#if RF_GPU_MOTION_VECTORS
                out += "    float4x4 prevModelView;\n";
#endif
                out += "    float4 normalMtx[3];\n";
                out += "};\n";
                out += "struct DrawUniforms {\n";
                out += "    DrawXform u_draw[" + std::to_string(maxDrawInstances) + "];\n";
                out += "};\n";
            } else {
                out += "struct DrawUniforms {\n";
                out += "    float4x4 u_modelView[1];\n";
                out += "};\n";
            }
            out += "struct BoneUniforms {\n";
            out += "    float4x4 u_boneMtx[20];\n";
            out += "    uint u_hasBones;\n";
            out += "    uint _bonePad0, _bonePad1, _bonePad2;\n";
            out += "};\n";
            out += "struct StateUniforms {\n";
            out += "    float4x4 u_projection;\n";
            out += "};\n\n";
            out += "struct VSInput {\n";
            out += "    float3 position [[attribute(0)]];\n";
            out += "    float3 normal   [[attribute(1)]];\n";
            out += "    float4 color0   [[attribute(2)]];\n";
            out += "    float4 color1   [[attribute(3)]];\n";
            out += "    float2 tex0     [[attribute(4)]];\n";
            out += "    float2 tex1     [[attribute(5)]];\n";
            out += "    uint boneIdx    [[attribute(6)]];\n";
            out += "};\n\n";
            out += "struct VSOutput {\n";
            out += "    float4 position [[position]];\n";
            out += "    float4 color0   [[user(COLOR0)]];\n";
            out += "};\n\n";
            out += "#define RF_BOOT_INPUT(name) input.name\n";
            out += "#define RF_BOOT_MUL(a, b) (transpose(a) * (b))\n";
            out += drawArray ? "#define RF_BOOT_MODELVIEW u_draw[instanceID].modelView\n"
                             : "#define RF_BOOT_MODELVIEW u_modelView[0]\n";
            out += "#define RF_BOOT_VS_POSITION output.position\n";
            out += "#define RF_BOOT_VS_COLOR_OUT output.color0\n";
            out += "#define RF_BOOT_VS_MAIN \\\n"
                   "vertex VSOutput main0(VSInput input [[stage_in]], \\\n"
                   "                      uint instanceID [[instance_id]], \\\n"
                   "                      constant DrawUniforms& uniforms_draw [[buffer(0)]], \\\n"
                   "                      constant StateUniforms& uniforms_state [[buffer(1)]], \\\n"
                   "                      constant BoneUniforms& uniforms_bone [[buffer(2)]]) { \\\n"
                   "    constant auto& u_draw = uniforms_draw.u_draw; \\\n"
                   "    constant auto& u_projection = uniforms_state.u_projection; \\\n"
                   "    constant auto& u_boneMtx = uniforms_bone.u_boneMtx; \\\n"
                   "    constant auto& u_hasBones = uniforms_bone.u_hasBones; \\\n"
                   "    VSOutput output;\n";
            out += "#define RF_BOOT_VS_END \\\n    return output;\\\n}\n";
        } else {
            out += "struct PSInput {\n";
            out += "    float4 position [[position]];\n";
            out += "    float4 color0   [[user(COLOR0)]];\n";
            out += "};\n\n";
            out += "#define RF_BOOT_FS_COLOR input.color0\n";
            out += "#define RF_BOOT_FS_WRITE(x) return x;\n";
            out += "#define RF_BOOT_FS_MAIN fragment float4 main0(PSInput input [[stage_in]]) {\n";
            out += "#define RF_BOOT_FS_END }\n";
        }
        return out;
    }

    out += "#define float4 vec4\n";
    if (!fragment) {
        out += "layout(location = 0)  in vec3 a_position;\n";
        out += "layout(location = 1)  in vec3 a_normal;\n";
        out += "layout(location = 2)  in vec4 a_color0;\n";
        out += "layout(location = 3)  in vec4 a_color1;\n";
        out += "layout(location = 4)  in vec2 a_tex0;\n";
        out += "layout(location = 5)  in vec2 a_tex1;\n\n";
        if (drawArray) {
            out += "struct DrawXform {\n";
            out += "    mat4 modelView;\n";
#if RF_GPU_MOTION_VECTORS
            out += "    mat4 prevModelView;\n";
#endif
            out += "    vec4 normalMtx[3];\n";
            out += "};\n\n";
        }
        const std::string b0 = explicitBindings ? ", binding = 0" : "";
        const std::string b1 = explicitBindings ? ", binding = 1" : "";
        const std::string b2 = explicitBindings ? ", binding = 2" : "";
        out += "layout(std140" + b0 + ") uniform DrawUniforms {\n";
        out += drawArray ? ("    DrawXform u_draw[" + std::to_string(maxDrawInstances) + "];\n")
                         : std::string("    mat4 u_modelView[1];\n");
        out += "};\n";
        out += "layout(std140" + b2 + ") uniform BoneUniforms {\n";
        out += "    mat4 u_boneMtx[20];\n";
#if RF_GPU_MOTION_VECTORS
        if (boneWithPrev) {
            out += "    mat4 u_prevBoneMtx[20];\n";
            out += "    mat4 u_prevProjection;\n";
        }
#endif
        out += "    uint u_hasBones;\n";
        out += "    uint _bonePad0, _bonePad1, _bonePad2;\n";
        out += "};\n";
        out += "layout(std140" + b1 + ") uniform StateUniforms {\n";
        out += "    mat4 u_projection;\n";
        out += "};\n\n";
        out += "layout(location = 6) in uint a_boneIdx;\n\n";
        out += "out vec4 v_color0;\n\n";
        out += "#define RF_BOOT_MUL(a, b) ((a) * (b))\n";
        out += drawArray ? "#define RF_BOOT_MODELVIEW u_draw[gl_InstanceID].modelView\n"
                         : "#define RF_BOOT_MODELVIEW u_modelView[0]\n";
        out += "#define RF_BOOT_VS_POSITION gl_Position\n";
        out += "#define RF_BOOT_VS_COLOR_OUT v_color0\n";
        out += "#define RF_BOOT_VS_MAIN void main() {\n";
        out += "#define RF_BOOT_VS_END }\n";
    } else {
        out += "in  vec4 v_color0;\n";
        out += "out vec4 fragColor;\n\n";
        out += "#define RF_BOOT_FS_COLOR v_color0\n";
        out += "#define RF_BOOT_FS_WRITE(x) fragColor = x;\n";
        out += "#define RF_BOOT_FS_MAIN void main() {\n";
        out += "#define RF_BOOT_FS_END }\n";
    }
    return out;
}

std::string expandGlslNames(std::string source) {
    static const std::pair<std::regex, const char*> rules[] = {
        { std::regex(R"(\bRF_ATTR\(\s*(\d+)\s*,\s*(\w+)\s*,\s*(\w+)\s*\))"), "layout(location = $1) in $2 a_$3;" },
        { std::regex(R"(\bRF_OUT_DECL\(\s*(\w+)\s*,\s*(\w+)\s*,\s*\w+\s*\))"), "out $1 v_$2;" },
        { std::regex(R"(\bRF_FS_IN_DECL\(\s*(\w+)\s*,\s*(\w+)\s*,\s*\w+\s*\))"), "in $1 v_$2;" },
        { std::regex(R"(\bRF_(?:IN|BOOT_INPUT)\(\s*(\w+)\s*\))"), "a_$1" },
        { std::regex(R"(\bRF_(?:OUT|FS_IN)\(\s*(\w+)\s*\))"), "v_$1" },
    };
    for (const auto& [pattern, replacement] : rules) {
        source = std::regex_replace(source, pattern, replacement);
    }
    return source;
}

std::string bloomBlurPreamble(Lang language, bool fragment, bool depthAware) {
    std::string out;
    if (language == Lang::Hlsl) {
        if (!fragment) {
            out += "struct VSOut { float4 pos : SV_Position; };\n"
                   "#define RF_BLUR_VS_MAIN VSOut VSMain(uint id : SV_VertexID) {\\\n"
                   "    VSOut o;\\\n"
                   "    float2 uv = float2((id << 1) & 2, id & 2);\\\n"
                   "    o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);\\\n"
                   "    return o;\\\n"
                   "}\n";
        } else {
            out += "cbuffer Params : register(b0, space3) { float4 u_params; float4 u_depthMap; };\n"
                   "Texture2D<float4> u_src : register(t0, space2);\n"
                   "SamplerState u_srcSamp : register(s0, space2);\n"
                   "#define RF_BLUR_FS_MAIN float4 PSMain(float4 pos : SV_Position) : SV_Target0 {\n"
                   "#define RF_BLUR_FS_END }\n"
                   "#define RF_BLUR_POS int2(pos.xy)\n"
                   "#define RF_BLUR_TEX_DIMS(w, h) u_src.GetDimensions(w, h)\n"
                   "#define RF_BLUR_RADIUS ((int)u_params.x)\n"
                   "#define RF_BLUR_AXIS (u_params.y > 0.5 ? int2(1, 0) : int2(0, 1))\n"
                   "#define RF_BLUR_LOAD(p) u_src.Load(int3(p, 0))\n"
                   "#define RF_BLUR_FS_WRITE(x) return x;\n";
            if (depthAware) {
                out += "Texture2D<float> u_depth : register(t1, space2);\n"
                       "SamplerState u_depthSamp : register(s1, space2);\n"
                       "#define RF_BLUR_DEPTH(p) u_depth.Load(int3(int2(u_depthMap.xy + (float2(p) + 0.5) * u_depthMap.zw), 0))\n";
            }
        }
        return out;
    }

    if (language == Lang::Msl) {
        out += "#include <metal_stdlib>\nusing namespace metal;\n";
        if (!fragment) {
            out += "struct VSOut { float4 pos [[position]]; };\n"
                   "#define RF_BLUR_VS_MAIN vertex VSOut VSMain(uint id [[vertex_id]]) {\\\n"
                   "    VSOut o;\\\n"
                   "    float2 uv = float2((id << 1) & 2, id & 2);\\\n"
                   "    o.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);\\\n"
                   "    return o;\\\n"
                   "}\n";
        } else {
            out += "struct Params { float4 u_params; float4 u_depthMap; };\n"
                   "#define RF_BLUR_FS_MAIN fragment float4 PSMain(float4 pos [[position]], \\\n"
                   "                                               constant Params& params [[buffer(0)]], \\\n";
            if (depthAware) {
                out += "                                               depth2d<float> u_depth [[texture(1)]], \\\n";
            }
            out += "                                               texture2d<float> u_src [[texture(0)]]) {\n"
                   "#define RF_BLUR_DEPTH(p) u_depth.read(uint2(params.u_depthMap.xy + (float2(p) + 0.5) * params.u_depthMap.zw))\n"
                   "#define RF_BLUR_FS_END }\n"
                   "#define RF_BLUR_POS int2(pos.xy)\n"
                   "#define RF_BLUR_TEX_DIMS(w, h) { w = u_src.get_width(); h = u_src.get_height(); }\n"
                   "#define RF_BLUR_RADIUS ((int)params.u_params.x)\n"
                   "#define RF_BLUR_AXIS (params.u_params.y > 0.5 ? int2(1, 0) : int2(0, 1))\n"
                   "#define RF_BLUR_LOAD(p) u_src.read(uint2(p))\n"
                   "#define RF_BLUR_FS_WRITE(x) return x;\n";
        }
        return out;
    }

    // GLSL
#if RAINFALL_USE_GLES3
    out += "#version 310 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
#else
    out += "#version 330 core\n";
#endif
    if (!fragment) {
        out += "#define RF_BLUR_VS_MAIN void main() {\\\n"
               "    vec2 uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\\\n"
               "    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\\\n"
               "}\n";
    } else {
        out += "#define float2 vec2\n"
               "#define float4 vec4\n"
               "#define int2 ivec2\n"
               "#define uint uint\n"
               "uniform sampler2D uSrc;\n"
               "uniform int uRadius;\n"
               "uniform ivec2 uAxis;\n"
               "out vec4 oColor;\n"
               "#define RF_BLUR_FS_MAIN void main() {\n"
               "#define RF_BLUR_FS_END }\n"
               "#define RF_BLUR_POS ivec2(gl_FragCoord.xy)\n"
               "#define RF_BLUR_TEX_DIMS(w, h) { ivec2 _sz = textureSize(uSrc, 0); w = uint(_sz.x); h = uint(_sz.y); }\n"
               "#define RF_BLUR_RADIUS uRadius\n"
               "#define RF_BLUR_AXIS uAxis\n"
               "#define RF_BLUR_LOAD(p) texelFetch(uSrc, p, 0)\n"
               "#define RF_BLUR_FS_WRITE(x) oColor = x;\n";
        if (depthAware) {
            out += "uniform sampler2D uDepth;\n"
                   "uniform vec4 uDepthMap;\n"
                   "uniform vec2 uDepthRange;\n"
                   "#define RF_BLUR_DEPTH(p) (uDepthRange.x + uDepthRange.y * texelFetch(uDepth, ivec2(uDepthMap.xy + (vec2(p) + 0.5) * uDepthMap.zw), 0).r)\n";
        }
    }
    return out;
}

} // namespace rainfall::shader
