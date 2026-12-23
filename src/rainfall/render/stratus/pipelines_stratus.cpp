#include "pipelines_stratus.h"
#include <cstring>
#include <memory>
#include <stratus/shader_compiler.h>
#include <string>
#include <unordered_map>
#include "../common/shader_gen_common.h"
#include "rainfall/log.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/common/gx_render_maps.h"

namespace rainfall::stratusgpu {
namespace {

constexpr u8 kBlendBlend = 1;
constexpr u8 kBlendLogic = 2;
constexpr u8 kBlendSubtract = 3;
constexpr uint32_t kNoConfig = 0xFFFFFFFFu;

constexpr const char* kClearVertexSource = R"(
float4 main(uint vertex : SV_VertexID) : SV_Position {
    float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr const char* kClearFragmentSource = R"(
struct Clear {
    float4 color;
};
[[vk::binding(0, 3)]] ConstantBuffer<Clear> clear;

float4 main() : SV_Target0 {
    return clear.color;
}
)";

constexpr const char* kBlurFragmentSource = R"(
struct Blur {
    float2 axis;
    float radius;
};
[[vk::binding(0, 0)]] Texture2D<float4> source;
[[vk::binding(0, 1)]] SamplerState nearest;
[[vk::binding(0, 3)]] ConstantBuffer<Blur> blur;

float4 main(float4 position : SV_Position) : SV_Target0 {
    uint width, height;
    source.GetDimensions(width, height);
    const float2 size = float2(width, height);
    const int radius = int(blur.radius);
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    float count = 0.0;
    for (int offset = -radius; offset <= radius; offset++) {
        const float2 at = position.xy + blur.axis * float(offset);
        if (any(at < float2(0.0, 0.0)) || any(at >= size)) continue;
        sum += source.SampleLevel(nearest, at / size, 0.0);
        count += 1.0;
    }
    return sum / max(count, 1.0);
}
)";

constexpr const char* kDepthCopyFragmentSource = R"(
struct DepthCopy {
    float4 area;
    float2 targetSize;
};
[[vk::binding(0, 0)]] Texture2D<float> source;
[[vk::binding(0, 1)]] SamplerState nearest;
[[vk::binding(0, 3)]] ConstantBuffer<DepthCopy> copy;

float4 main(float4 position : SV_Position) : SV_Target0 {
    const float2 at = copy.area.xy + position.xy / copy.targetSize * copy.area.zw;
    const float z16 = (1.0 - source.SampleLevel(nearest, at, 0.0)) * 65535.0;
    const float high = floor(z16 / 256.0) / 255.0;
    const float low = fmod(z16, 256.0) / 255.0;
    return float4(high, high, high, low);
}
)";

struct ShaderPair {
    stratus::ShaderHandle vertex;
    stratus::ShaderHandle fragment;
};

stratus::Device* s_device = nullptr;
std::unique_ptr<stratus::ShaderCompiler> s_compiler;
std::string s_cacheDirectory;
std::unordered_map<uint64_t, ShaderPair> s_shaders;
std::unordered_map<uint64_t, stratus::PipelineHandle> s_pipelines;
stratus::PipelineHandle s_clearPipeline;
stratus::PipelineHandle s_blurPipeline;
stratus::PipelineHandle s_depthCopyPipeline;

stratus::ShaderHandle compile(stratus::ShaderStage stage, const std::string& source) {
    const std::vector<std::byte> code = s_compiler->compile({stage, source, "main"});
    if (code.empty())
        return {};
    return s_device->createShader({stage, code, "main"});
}

const ShaderPair& shadersFor(uint64_t hash, const rainfall::shader::Config* config) {
    auto found = s_shaders.find(hash);
    if (found != s_shaders.end())
        return found->second;
    ShaderPair pair;
    if (config) {
        rainfall::shader::Target target = {};
        target.language = rainfall::shader::Lang::Hlsl;
        target.reversedDepth = true;
        target.maxDrawInstances = 1;
        int samplers = 0;
        pair.vertex =
            compile(stratus::ShaderStage::Vertex, rainfall::shader::vertexShader(*config, target));
        pair.fragment = compile(stratus::ShaderStage::Fragment,
                                rainfall::shader::fragmentShader(*config, target, &samplers));
    }
    return s_shaders.emplace(hash, pair).first->second;
}

stratus::BlendFactor blendFactor(u8 factor, bool source) {
    switch (rainfall::gx::resolveBlendFactor(factor, source ? 1 : 0)) {
    case rainfall::gpu::BlendFactor::Zero:
        return stratus::BlendFactor::Zero;
    case rainfall::gpu::BlendFactor::One:
        return stratus::BlendFactor::One;
    case rainfall::gpu::BlendFactor::SrcColor:
        return stratus::BlendFactor::SrcColor;
    case rainfall::gpu::BlendFactor::InvSrcColor:
        return stratus::BlendFactor::InvSrcColor;
    case rainfall::gpu::BlendFactor::DstColor:
        return stratus::BlendFactor::DstColor;
    case rainfall::gpu::BlendFactor::InvDstColor:
        return stratus::BlendFactor::InvDstColor;
    case rainfall::gpu::BlendFactor::SrcAlpha:
        return stratus::BlendFactor::SrcAlpha;
    case rainfall::gpu::BlendFactor::InvSrcAlpha:
        return stratus::BlendFactor::InvSrcAlpha;
    case rainfall::gpu::BlendFactor::DstAlpha:
        return stratus::BlendFactor::DstAlpha;
    case rainfall::gpu::BlendFactor::InvDstAlpha:
        return stratus::BlendFactor::InvDstAlpha;
    }
    return stratus::BlendFactor::One;
}

stratus::CompareOp compareOp(u8 function) {
    switch (rainfall::gx::resolveCompareOp(function)) {
    case rainfall::gpu::CompareOp::Never:
        return stratus::CompareOp::Never;
    case rainfall::gpu::CompareOp::Less:
        return stratus::CompareOp::Greater;
    case rainfall::gpu::CompareOp::Equal:
        return stratus::CompareOp::Equal;
    case rainfall::gpu::CompareOp::Lequal:
        return stratus::CompareOp::GreaterEqual;
    case rainfall::gpu::CompareOp::Greater:
        return stratus::CompareOp::Less;
    case rainfall::gpu::CompareOp::Nequal:
        return stratus::CompareOp::NotEqual;
    case rainfall::gpu::CompareOp::Gequal:
        return stratus::CompareOp::LessEqual;
    case rainfall::gpu::CompareOp::Always:
        return stratus::CompareOp::Always;
    }
    return stratus::CompareOp::GreaterEqual;
}

void logicFactors(u8 op, stratus::BlendFactor& source, stratus::BlendFactor& destination) {
    using Factor = stratus::BlendFactor;
    source = Factor::One;
    destination = Factor::Zero;
    switch (op) {
    case 0:
        source = Factor::Zero;
        break;
    case 1:
        source = Factor::DstColor;
        break;
    case 4:
        source = Factor::Zero;
        destination = Factor::One;
        break;
    case 5:
        source = Factor::InvDstColor;
        break;
    case 7:
        destination = Factor::One;
        break;
    default:
        break;
    }
}

stratus::BlendState blendState(const rainfall::gpu::RenderState& state) {
    stratus::BlendState blend;
    blend.enabled = true;
    if (state.blendMode == kBlendBlend) {
        blend.srcColor = blend.srcAlpha = blendFactor(state.srcFactor, true);
        blend.dstColor = blend.dstAlpha = blendFactor(state.dstFactor, false);
    } else if (state.blendMode == kBlendLogic) {
        logicFactors(state.logicOp, blend.srcColor, blend.dstColor);
        blend.srcAlpha = blend.srcColor;
        blend.dstAlpha = blend.dstColor;
    } else if (state.blendMode == kBlendSubtract) {
        blend.srcColor = blend.srcAlpha = stratus::BlendFactor::One;
        blend.dstColor = blend.dstAlpha = stratus::BlendFactor::One;
        blend.colorOp = blend.alphaOp = stratus::BlendOp::ReverseSubtract;
    } else {
        blend.enabled = false;
    }
    if (state.dstAlphaEnabled && blend.enabled) {
        blend.srcAlpha = stratus::BlendFactor::One;
        blend.dstAlpha = stratus::BlendFactor::Zero;
        blend.alphaOp = stratus::BlendOp::Add;
    }
    return blend;
}

stratus::PrimitiveTopology topology(u8 primitive) {
    switch (primitive) {
    case rainfall::backend::kTrianglestrip:
        return stratus::PrimitiveTopology::TriangleStrip;
    case rainfall::backend::kLinelist:
        return stratus::PrimitiveTopology::Lines;
    case rainfall::backend::kLinestrip:
        return stratus::PrimitiveTopology::LineStrip;
    case rainfall::backend::kPointlist:
        return stratus::PrimitiveTopology::Points;
    default:
        return stratus::PrimitiveTopology::Triangles;
    }
}

stratus::PipelineHandle build(const ShaderPair& shaders, u8 primitive,
                              const rainfall::gpu::RenderState& state) {
    static constexpr stratus::VertexBufferLayout kLayouts[] = {{rainfall::gpu::kFixedVertexStride}};
    static constexpr stratus::VertexAttribute kAttributes[] = {
        {0, 0, stratus::VertexFormat::Float3, 0},
        {1, 0, stratus::VertexFormat::Float3, 12},
        {2, 0, stratus::VertexFormat::UByte4Norm, 24},
        {3, 0, stratus::VertexFormat::UByte4Norm, 28},
        {4, 0, stratus::VertexFormat::Float2, 32},
        {5, 0, stratus::VertexFormat::Float2, 40},
        {6, 0, stratus::VertexFormat::UInt, 48},
        {7, 0, stratus::VertexFormat::Float2, 52},
    };

    stratus::PipelineDesc desc;
    desc.vertex = shaders.vertex;
    desc.fragment = shaders.fragment;
    desc.colorFormat = stratus::TextureFormat::RGBA8;
    desc.vertexBuffers = kLayouts;
    desc.attributes = kAttributes;
    desc.depthStencil = true;
    desc.blend = blendState(state);
    if (state.depthTest)
        desc.depth = {true, state.depthWrite != 0, compareOp(state.depthFunc)};
    const rainfall::gx::CullState cull = rainfall::gx::resolveCull(state.cullMode);
    if (cull.enabled)
        desc.cull = cull.cullFront ? stratus::CullMode::Back : stratus::CullMode::Front;
    desc.colorWriteMask =
        (state.colorWrite ? stratus::kColorRed | stratus::kColorGreen | stratus::kColorBlue : 0) |
        (state.alphaWrite ? stratus::kColorAlpha : 0);
    desc.topology = topology(primitive);
    desc.depthClip = state.depthClip != 0;
    return s_device->createPipeline(desc);
}

stratus::PipelineHandle buildClear() {
    stratus::PipelineDesc desc;
    desc.vertex = compile(stratus::ShaderStage::Vertex, kClearVertexSource);
    desc.fragment = compile(stratus::ShaderStage::Fragment, kClearFragmentSource);
    if (!desc.vertex || !desc.fragment)
        return {};
    desc.colorFormat = stratus::TextureFormat::RGBA8;
    desc.depthStencil = true;
    desc.depth = {true, true, stratus::CompareOp::Always};
    return s_device->createPipeline(desc);
}

stratus::PipelineHandle buildBlur() {
    stratus::PipelineDesc desc;
    desc.vertex = compile(stratus::ShaderStage::Vertex, kClearVertexSource);
    desc.fragment = compile(stratus::ShaderStage::Fragment, kBlurFragmentSource);
    if (!desc.vertex || !desc.fragment)
        return {};
    desc.colorFormat = stratus::TextureFormat::RGBA8;
    return s_device->createPipeline(desc);
}

stratus::PipelineHandle buildDepthCopy() {
    stratus::PipelineDesc desc;
    desc.vertex = compile(stratus::ShaderStage::Vertex, kClearVertexSource);
    desc.fragment = compile(stratus::ShaderStage::Fragment, kDepthCopyFragmentSource);
    if (!desc.vertex || !desc.fragment)
        return {};
    desc.colorFormat = stratus::TextureFormat::RGBA8;
    return s_device->createPipeline(desc);
}

}  // namespace

void pipelinesInit(stratus::Device& device, const char* cacheDirectory) {
    s_device = &device;
    s_cacheDirectory = cacheDirectory && cacheDirectory[0] ?
                           std::string(cacheDirectory) + "/stratus" :
                           std::string();
    s_compiler = stratus::createShaderCompiler(
        {.cacheDirectory = s_cacheDirectory.empty() ? nullptr : s_cacheDirectory.c_str()});
    s_clearPipeline = buildClear();
    s_blurPipeline = buildBlur();
    s_depthCopyPipeline = buildDepthCopy();
}

void pipelinesShutdown() {
    s_pipelines.clear();
    s_shaders.clear();
    s_clearPipeline = {};
    s_blurPipeline = {};
    s_depthCopyPipeline = {};
    s_compiler.reset();
    s_device = nullptr;
}

stratus::PipelineHandle clearPipeline() {
    return s_clearPipeline;
}

stratus::PipelineHandle blurPipeline() {
    return s_blurPipeline;
}

stratus::PipelineHandle depthCopyPipeline() {
    return s_depthCopyPipeline;
}

stratus::PipelineHandle pipelineFor(const rainfall::gpu::FrameData& frame,
                                    const rainfall::gpu::DrawCommand& command) {
    if (command.shaderHash == 0)
        return {};
    struct Key {
        uint64_t shader;
        rainfall::gpu::RenderState state;
        u8 primitive;
    } key;
    std::memset(&key, 0, sizeof(key));
    key.shader = command.shaderHash;
    key.state = command.renderState;
    key.primitive = command.primitiveType;
    const uint64_t hash = rainfall::gpu::hashBytes64(&key, sizeof(key), 0);

    const auto found = s_pipelines.find(hash);
    if (found != s_pipelines.end())
        return found->second;

    const rainfall::shader::Config* config = nullptr;
    if (command.shaderConfigOffset != kNoConfig)
        config = reinterpret_cast<const rainfall::shader::Config*>(frame.uniformBuffer +
                                                                   command.shaderConfigOffset);
    const ShaderPair& shaders = shadersFor(command.shaderHash, config);
    stratus::PipelineHandle pipeline;
    if (shaders.vertex && shaders.fragment)
        pipeline = build(shaders, command.primitiveType, command.renderState);
    else if (!config)
        return {};
    s_pipelines.emplace(hash, pipeline);
    return pipeline;
}

}  // namespace rainfall::stratusgpu
