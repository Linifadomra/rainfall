#ifdef RF_POST_PROCESSING

#include "post_process_stratus.h"
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <stratus/shader_compiler.h>
#include <string>
#include <utility>
#include <vector>
#include "rainfall/log.h"
#include "rainfall/platform.h"
#include "rainfall/render/rf/post_process.h"

namespace rainfall::postprocess {
const u8* getSlotUniforms(u32 idx);
u32 getSlotUniformSize(u32 idx);
bool slotIsActive(u32 idx);
}  // namespace rainfall::postprocess

namespace rainfall::stratusgpu {
namespace {

constexpr uint32_t kColorSlot = 0;
constexpr uint32_t kDepthSlot = 1;
constexpr uint32_t kParamsSlot = 0;
constexpr uint32_t kFrameSlot = 1;

constexpr const char* kVertexSource = R"(
float4 main(uint vertex : SV_VertexID) : SV_Position {
    float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

constexpr const char* kEffectPrelude = R"(
struct FrameInfo {
    float2 size;
    float2 texelSize;
    float time;
};
[[vk::binding(0, 0)]] Texture2D<float4> colorTexture;
[[vk::binding(1, 0)]] Texture2D<float> depthTexture;
[[vk::binding(0, 1)]] SamplerState linearSampler;
[[vk::binding(1, 1)]] SamplerState nearestSampler;
[[vk::binding(1, 3)]] ConstantBuffer<FrameInfo> frame;

#define EFFECT_PARAMS(Type, name) [[vk::binding(0, 3)]] ConstantBuffer<Type> name;

float4 sampleColor(float2 uv) {
    return colorTexture.SampleLevel(linearSampler, uv, 0.0);
}

float sampleDepth(float2 uv) {
    return 1.0 - depthTexture.SampleLevel(nearestSampler, uv, 0.0);
}
#line 1
)";

constexpr const char* kEffectEntry = R"(
float4 main(float4 position : SV_Position) : SV_Target0 {
    return effect(position.xy * frame.texelSize);
}
)";

struct FrameInfo {
    float size[2];
    float texelSize[2];
    float time;
};

struct Effect {
    stratus::PipelineHandle pipeline;
    bool includeHud = false;
};

struct ActiveEffect {
    u32 slot;
    u8 uniforms[rainfall::postprocess::kMaxUniformSize];
    bool hasUniforms;
};

stratus::Device* s_device = nullptr;
std::unique_ptr<stratus::ShaderCompiler> s_compiler;
std::mutex s_mutex;
Effect s_effects[rainfall::postprocess::kMaxEffects];
float s_time = 0.0f;
std::vector<ActiveEffect> s_active;
stratus::TextureHandle s_targets[2];
stratus::SamplerHandle s_linear;
stratus::SamplerHandle s_nearest;

stratus::ShaderHandle compile(stratus::ShaderStage stage, const std::string& source) {
    const std::vector<std::byte> code = s_compiler->compile({stage, source, "main"});
    if (code.empty())
        return {};
    return s_device->createShader({stage, code, "main"});
}

}  // namespace

void postProcessInit(stratus::Device& device, const char* cacheDirectory) {
    s_device = &device;
    const std::string directory = cacheDirectory && cacheDirectory[0] ?
                                      std::string(cacheDirectory) + "/stratus" :
                                      std::string();
    s_compiler = stratus::createShaderCompiler(
        {.cacheDirectory = directory.empty() ? nullptr : directory.c_str()});
    s_linear = device.createSampler({});
    s_nearest = device.createSampler(
        {.minFilter = stratus::Filter::Nearest, .magFilter = stratus::Filter::Nearest});
}

void postProcessShutdown() {
    const std::lock_guard lock(s_mutex);
    for (Effect& effect : s_effects)
        effect = {};
    s_active.clear();
    s_targets[0] = {};
    s_targets[1] = {};
    s_compiler.reset();
    s_device = nullptr;
}

bool postProcessSnapshot() {
    const std::lock_guard lock(s_mutex);
    s_active.clear();
    bool hasSceneEffects = false;
    s_time = static_cast<float>(rainfall::platform::getTicksNS() / 1.0e9);
    for (u32 i = 0; i < rainfall::postprocess::kMaxEffects; i++) {
        if (!rainfall::postprocess::slotIsActive(i) || !s_effects[i].pipeline)
            continue;
        ActiveEffect active = {};
        active.slot = i;
        const u32 size = rainfall::postprocess::getSlotUniformSize(i);
        active.hasUniforms = size > 0;
        if (size > 0)
            std::memcpy(active.uniforms, rainfall::postprocess::getSlotUniforms(i), size);
        s_active.push_back(active);
        hasSceneEffects |= !s_effects[i].includeHud;
    }
    return hasSceneEffects;
}

void postProcessResize() {
    const std::lock_guard lock(s_mutex);
    for (stratus::TextureHandle& target : s_targets) {
        if (target)
            s_device->destroy(target);
        target = {};
    }
}

void postProcessRun(stratus::CommandList& commands, stratus::TextureHandle& color,
                    stratus::TextureHandle depth, uint32_t width, uint32_t height,
                    PostProcessStage stage) {
    const std::lock_guard lock(s_mutex);
    stratus::BufferSlice frame;
    uint32_t next = 0;
    for (const ActiveEffect& active : s_active) {
        const Effect& effect = s_effects[active.slot];
        if (!effect.pipeline)
            continue;
        if (stage != PostProcessStage::Everything &&
            effect.includeHud != (stage == PostProcessStage::Frame))
            continue;

        if (!frame) {
            const FrameInfo info = {{static_cast<float>(width), static_cast<float>(height)},
                                    {1.0f / width, 1.0f / height},
                                    s_time};
            frame = commands.writeTransient(std::as_bytes(std::span(&info, 1)),
                                            stratus::BufferUsage::Uniform);
            if (!frame)
                return;
        }
        stratus::BufferSlice params;
        if (active.hasUniforms)
            params = commands.writeTransient(std::as_bytes(std::span(active.uniforms)),
                                             stratus::BufferUsage::Uniform);
        stratus::TextureHandle& target = s_targets[next];
        if (!target) {
            target = s_device->createTexture({.width = width, .height = height, .renderTarget = true});
            if (!target)
                return;
        }
        commands.beginRenderPass({.target = target});
        commands.setPipeline(effect.pipeline);
        commands.setViewport(
            {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f});
        commands.setScissor({0, 0, width, height});
        commands.setTexture(kColorSlot, color);
        commands.setTexture(kDepthSlot, depth);
        commands.setSampler(kColorSlot, s_linear);
        commands.setSampler(kDepthSlot, s_nearest);
        commands.setUniformBuffer(kFrameSlot, frame.buffer, frame.offset);
        if (params)
            commands.setUniformBuffer(kParamsSlot, params.buffer, params.offset);
        commands.draw(3);
        commands.endRenderPass();
        if (stage == PostProcessStage::Scene) {
            std::swap(color, target);
        } else {
            color = target;
            next ^= 1;
        }
    }
}

}  // namespace rainfall::stratusgpu

namespace rainfall::postprocess {

bool stratusRegisterEffect(u32 slotIndex, const char* source, const char* name, bool includeHud) {
    using namespace rainfall::stratusgpu;
    if (!s_device || slotIndex >= kMaxEffects || !source)
        return false;

    stratus::PipelineDesc desc;
    desc.vertex = compile(stratus::ShaderStage::Vertex, kVertexSource);
    desc.fragment = compile(stratus::ShaderStage::Fragment,
                            std::string(kEffectPrelude) + source + kEffectEntry);
    desc.colorFormat = stratus::TextureFormat::RGBA8;
    const stratus::PipelineHandle pipeline =
        desc.vertex && desc.fragment ? s_device->createPipeline(desc) : stratus::PipelineHandle{};
    if (!pipeline) {
        rainfall::logging::error("postfx", "could not build the effect '%s'", name);
        return false;
    }

    const std::lock_guard lock(s_mutex);
    s_effects[slotIndex] = {pipeline, includeHud};
    return true;
}

void stratusUnregisterEffect(u32 slotIndex) {
    using namespace rainfall::stratusgpu;
    const std::lock_guard lock(s_mutex);
    if (!s_device || slotIndex >= kMaxEffects || !s_effects[slotIndex].pipeline)
        return;
    s_device->destroy(s_effects[slotIndex].pipeline);
    s_effects[slotIndex] = {};
}

}  // namespace rainfall::postprocess

#endif
