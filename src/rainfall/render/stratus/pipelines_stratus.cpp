#include "pipelines_stratus.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stratus/shader_compiler.h>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "../common/shader_gen_common.h"
#include "rainfall/dev/stats.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/log.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/common/gx_render_maps.h"
#include "rainfall/render/gpu/cache_io.h"

namespace rainfall::renderthread {
extern std::atomic<unsigned int> g_rfAsyncPipelineBuilds;
}

namespace rainfall::stratusgpu {
namespace {

constexpr u8 kBlendBlend = 1;
constexpr u8 kBlendLogic = 2;
constexpr u8 kBlendSubtract = 3;
constexpr uint32_t kNoConfig = 0xFFFFFFFFu;
constexpr unsigned kMaxBuildThreads = 4;
constexpr uint32_t kRecipeMagic = 0x31525453u;

constexpr const char* kFullscreenVertexSource = R"(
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

constexpr const char* kPokeDepthFragmentSource = R"(
struct Poke {
    float2 scale;
    float2 origin;
};
[[vk::binding(0, 0)]] Texture2D<float> depths;
[[vk::binding(0, 3)]] ConstantBuffer<Poke> poke;

struct Output {
    float4 color : SV_Target0;
    float depth : SV_Depth;
};

Output main(float4 position : SV_Position) {
    Output result;
    result.color = float4(0.0, 0.0, 0.0, 0.0);
    result.depth = depths.Load(int3(int2(position.xy * poke.scale - poke.origin), 0));
    return result;
}
)";

constexpr const char* kBlurFragmentSource = R"(
struct Blur {
    int2 axis;
    int radius;
    int _pad;
    int2 origin;
    int2 size;
};
[[vk::binding(0, 0)]] Texture2D<float4> source;
[[vk::binding(0, 1)]] SamplerState linearSampler;
[[vk::push_constant]] Blur blur;

float4 main(float4 position : SV_Position) : SV_Target0 {
    uint width, height;
    source.GetDimensions(width, height);
    const float2 invSize = 1.0 / float2(width, height);
    const int2 local = int2(position.xy);
    const int2 axis = blur.axis;
    const int radius = blur.radius;
    const int center = dot(local, axis);
    const int first = max(-radius, -center);
    const int last = min(radius, dot(blur.size, axis) - center - 1);
    const float2 baseUv = (float2(local + blur.origin) + 0.5) * invSize;
    const float2 stepUv = float2(axis) * invSize;
    float4 sum = 0.0;
    int offset = first;
    for (; offset + 1 <= last; offset += 2)
        sum += source.SampleLevel(linearSampler, baseUv + stepUv * (float(offset) + 0.5), 0.0);
    sum *= 2.0;
    if (offset <= last)
        sum += source.SampleLevel(linearSampler, baseUv + stepUv * float(offset), 0.0);
    return sum / float(last - first + 1);
}
)";

constexpr const char* kDepthCopySource = R"(
struct DepthCopy {
    float4 area;
    float2 targetSize;
};
[[vk::binding(0, 0)]] Texture2D<float> depthSrc;
[[vk::binding(0, 1)]] SamplerState nearest;
[[vk::binding(0, 3)]] ConstantBuffer<DepthCopy> copy;

float2 copyUV(float4 position) {
    return copy.area.xy + position.xy / copy.targetSize * copy.area.zw;
}

float4 copyDepth(float2 at) {
    const float z16 = (1.0 - depthSrc.SampleLevel(nearest, at, 0.0)) * 65535.0;
    const float high = floor(z16 / 256.0) / 255.0;
    const float low = fmod(z16, 256.0) / 255.0;
    return float4(high, high, high, low);
}
)";

constexpr const char* kDepthCopyFragmentSource = R"(
float4 main(float4 position : SV_Position) : SV_Target0 {
    return copyDepth(copyUV(position));
}
)";

constexpr const char* kDepthColorCopyFragmentSource = R"(
struct Output {
    float4 depth : SV_Target0;
    float4 color : SV_Target1;
};
[[vk::binding(1, 0)]] Texture2D<float4> colorSrc;
[[vk::binding(1, 1)]] SamplerState colorSamp;

Output main(float4 position : SV_Position) {
    const float2 at = copyUV(position);
    Output o;
    o.depth = copyDepth(at);
    o.color = colorSrc.SampleLevel(colorSamp, at, 0.0);
    return o;
}
)";

struct ShaderPair {
    stratus::ShaderHandle vertex;
    stratus::ShaderHandle fragment;
};

struct ShaderEntry {
    std::once_flag once;
    rainfall::shader::Config config;
    ShaderPair pair;
#if RAINFALL_DEV_MODE
    std::string vertexSource;
    std::string fragmentSource;
    std::atomic<bool> hasSources = false;
#endif
};

struct Recipe {
    uint64_t shaderHash;
    rainfall::gpu::RenderState state;
    u8 primitive;
    rainfall::shader::Config config;
};

struct BuildRequest {
    uint64_t pipelineHash;
    u8 primitive;
    rainfall::gpu::RenderState state;
    std::shared_ptr<ShaderEntry> shaders;
    bool wireframe;
    bool depthStencil = true;
};

struct BuildResult {
    uint64_t pipelineHash;
    stratus::PipelineHandle pipeline;
};

stratus::Device* s_device = nullptr;
std::unique_ptr<stratus::ShaderCompiler> s_compiler;
std::string s_cacheDirectory;
std::unordered_map<uint64_t, std::shared_ptr<ShaderEntry>> s_shaders;
std::unordered_map<uint64_t, stratus::PipelineHandle> s_pipelines;
std::unordered_set<uint64_t> s_pending;
std::unordered_set<uint64_t> s_waiting;
std::string s_recipePath;
std::vector<std::thread> s_buildThreads;
std::mutex s_buildMutex;
std::condition_variable s_buildSignal;
std::condition_variable s_doneSignal;
std::deque<BuildRequest> s_buildQueue;
std::vector<BuildResult> s_buildResults;
bool s_buildQuit = false;
u32 s_cacheHits = 0;
u32 s_cacheMisses = 0;
stratus::PipelineHandle s_clearPipeline;
stratus::PipelineHandle s_blurPipeline;
stratus::PipelineHandle s_pokeDepthPipeline;
stratus::PipelineHandle s_depthCopyPipeline;
stratus::PipelineHandle s_depthColorCopyPipeline;

stratus::ShaderHandle compile(stratus::ShaderStage stage, const std::string& source) {
    const std::vector<std::byte> code = s_compiler->compile({stage, source, "main"});
    if (code.empty())
        return {};
    return s_device->createShader({stage, code, "main"});
}

void compileShaders(ShaderEntry& entry) {
    rainfall::shader::Target target = {};
    target.language = rainfall::shader::Lang::Hlsl;
    target.reversedDepth = true;
    target.maxDrawInstances = 1;
    int samplers = 0;
    const std::string vertex = rainfall::shader::vertexShader(entry.config, target);
    const std::string fragment = rainfall::shader::fragmentShader(entry.config, target, &samplers);
    entry.pair.vertex = compile(stratus::ShaderStage::Vertex, vertex);
    entry.pair.fragment = compile(stratus::ShaderStage::Fragment, fragment);
#if RAINFALL_DEV_MODE
    entry.vertexSource = vertex;
    entry.fragmentSource = fragment;
    entry.hasSources.store(true, std::memory_order_release);
#endif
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
                              const rainfall::gpu::RenderState& state, bool wireframe,
                              bool depthStencil) {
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
    desc.depthStencil = depthStencil;
    desc.blend = blendState(state);
    if (depthStencil && state.depthTest)
        desc.depth = {true, state.depthWrite != 0, compareOp(state.depthFunc)};
    const rainfall::gx::CullState cull = rainfall::gx::resolveCull(state.cullMode);
    if (cull.enabled)
        desc.cull = cull.cullFront ? stratus::CullMode::Back : stratus::CullMode::Front;
    desc.colorWriteMask =
        (state.colorWrite ? stratus::kColorRed | stratus::kColorGreen | stratus::kColorBlue : 0) |
        (state.alphaWrite ? stratus::kColorAlpha : 0);
    desc.topology = topology(primitive);
    desc.depthClip = state.depthClip != 0;
    if (wireframe)
        desc.fill = stratus::FillMode::Wireframe;
    return s_device->createPipeline(desc);
}

void buildFullscreenPipelines() {
    const auto vertex = compile(stratus::ShaderStage::Vertex, kFullscreenVertexSource);
    const auto buildPipeline = [&](const std::string& source, stratus::PipelineDesc desc = {}) {
        desc.vertex = vertex;
        desc.fragment = compile(stratus::ShaderStage::Fragment, source);
        desc.colorFormat = stratus::TextureFormat::RGBA8;
        if (!desc.vertex || !desc.fragment)
            return stratus::PipelineHandle{};
        return s_device->createPipeline(desc);
    };

    stratus::PipelineDesc depth;
    depth.depthStencil = true;
    depth.depth = {true, true, stratus::CompareOp::Always};
    s_clearPipeline = buildPipeline(kClearFragmentSource, depth);
    depth.colorWriteMask = 0;
    s_pokeDepthPipeline = buildPipeline(kPokeDepthFragmentSource, depth);

    s_blurPipeline = buildPipeline(kBlurFragmentSource);
    const std::string depthCopy = kDepthCopySource;
    s_depthCopyPipeline = buildPipeline(depthCopy + kDepthCopyFragmentSource);
    const stratus::ColorTarget color = {stratus::TextureFormat::RGBA8};
    s_depthColorCopyPipeline = buildPipeline(depthCopy + kDepthColorCopyFragmentSource,
                                             {.extraTargets = std::span(&color, 1)});
}

void buildLoop() {
    std::unique_lock lock(s_buildMutex);
    while (true) {
        s_buildSignal.wait(lock, [] { return s_buildQuit || !s_buildQueue.empty(); });
        if (s_buildQuit)
            return;
        const BuildRequest request = std::move(s_buildQueue.front());
        s_buildQueue.pop_front();
        lock.unlock();

        ShaderEntry& entry = *request.shaders;
        std::call_once(entry.once, [&] { compileShaders(entry); });
        stratus::PipelineHandle pipeline;
        if (entry.pair.vertex && entry.pair.fragment)
            pipeline = build(entry.pair, request.primitive, request.state, request.wireframe,
                             request.depthStencil);

        lock.lock();
        s_buildResults.push_back({request.pipelineHash, pipeline});
        s_doneSignal.notify_all();
    }
}

void startBuildThreads() {
    s_buildQuit = false;
    const unsigned count =
        std::clamp(std::thread::hardware_concurrency() / 2, 1u, kMaxBuildThreads);
    for (unsigned i = 0; i < count; i++)
        s_buildThreads.emplace_back(buildLoop);
}

void stopBuildThreads() {
    {
        const std::lock_guard lock(s_buildMutex);
        s_buildQuit = true;
    }
    s_buildSignal.notify_all();
    for (std::thread& thread : s_buildThreads)
        thread.join();
    s_buildThreads.clear();
    s_buildQueue.clear();
    s_buildResults.clear();
    s_pending.clear();
    s_waiting.clear();
    rainfall::renderthread::g_rfAsyncPipelineBuilds.store(0, std::memory_order_relaxed);
}

bool wireframeForced() {
#if RAINFALL_DEV_MODE
    return rainfall::dev::tweakerGetOverrides()->forceWireframe;
#else
    return false;
#endif
}

uint64_t pipelineHashWithWireframe(uint64_t shader, u8 primitive,
                                   const rainfall::gpu::RenderState& state, bool wireframe,
                                   bool depthStencil = true) {
    struct Key {
        uint64_t shader;
        rainfall::gpu::RenderState state;
        u8 primitive;
        bool wireframe;
        bool depthStencil;
    } key;
    std::memset(&key, 0, sizeof(key));
    key.shader = shader;
    key.state = state;
    key.primitive = primitive;
    key.wireframe = wireframe;
    key.depthStencil = depthStencil;
    return rainfall::gpu::hashBytes64(&key, sizeof(key), 0);
}

void enqueue(BuildRequest request) {
    s_pipelines.emplace(request.pipelineHash, stratus::PipelineHandle{});
    s_pending.insert(request.pipelineHash);
    rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_add(1, std::memory_order_relaxed);
    {
        const std::lock_guard lock(s_buildMutex);
        s_buildQueue.push_back(std::move(request));
    }
    s_buildSignal.notify_one();
}

void hurry(uint64_t hash) {
    const std::lock_guard lock(s_buildMutex);
    const auto queued =
        std::find_if(s_buildQueue.begin(), s_buildQueue.end(),
                     [hash](const BuildRequest& request) { return request.pipelineHash == hash; });
    if (queued != s_buildQueue.end())
        std::rotate(s_buildQueue.begin(), queued, queued + 1);
}

void collectLocked() {
    for (const BuildResult& result : s_buildResults) {
        s_pipelines[result.pipelineHash] = result.pipeline;
        s_pending.erase(result.pipelineHash);
        s_waiting.erase(result.pipelineHash);
    }
    rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_sub(
        static_cast<unsigned>(s_buildResults.size()), std::memory_order_relaxed);
    s_buildResults.clear();
}

void prewarm(const void* record, void*) {
    Recipe recipe;
    std::memcpy(&recipe, record, sizeof(recipe));
    const uint64_t hash =
        pipelineHashWithWireframe(recipe.shaderHash, recipe.primitive, recipe.state, false);
    if (s_pipelines.contains(hash))
        return;
    std::shared_ptr<ShaderEntry>& shaders = s_shaders[recipe.shaderHash];
    if (!shaders) {
        shaders = std::make_shared<ShaderEntry>();
        shaders->config = recipe.config;
    }
    enqueue({hash, recipe.primitive, recipe.state, shaders, false});
}

void saveRecipe(const BuildRequest& request, uint64_t shaderHash) {
    const rainfall::shader::Config& config = request.shaders->config;
    if (s_recipePath.empty() || request.wireframe || config.texDebugMode || config.outDebugMode)
        return;
    Recipe recipe;
    std::memset(&recipe, 0, sizeof(recipe));
    recipe.shaderHash = shaderHash;
    recipe.state = request.state;
    recipe.primitive = request.primitive;
    recipe.config = config;
    rainfall::cache::logAppendMany(s_recipePath.c_str(), kRecipeMagic, sizeof(recipe), &recipe, 1);
}

}  // namespace

void pipelinesInit(stratus::Device& device, const char* cacheDirectory) {
    s_device = &device;
    s_cacheDirectory = cacheDirectory && cacheDirectory[0] ?
                           std::string(cacheDirectory) + "/stratus" :
                           std::string();
    s_compiler = stratus::createShaderCompiler(
        {.cacheDirectory = s_cacheDirectory.empty() ? nullptr : s_cacheDirectory.c_str()});
    buildFullscreenPipelines();
    startBuildThreads();
    if (s_cacheDirectory.empty())
        return;
    std::error_code error;
    std::filesystem::create_directories(s_cacheDirectory, error);
    s_recipePath =
        s_cacheDirectory + "/pipelines_v" + std::to_string(rainfall::gpu::kCacheVersion) + ".bin";
    rainfall::cache::logLoad(s_recipePath.c_str(), kRecipeMagic, sizeof(Recipe), prewarm, nullptr);
}

void pipelinesShutdown() {
    stopBuildThreads();
    s_pipelines.clear();
    s_shaders.clear();
    s_recipePath.clear();
    s_clearPipeline = {};
    s_pokeDepthPipeline = {};
    s_blurPipeline = {};
    s_depthCopyPipeline = {};
    s_depthColorCopyPipeline = {};
    s_compiler.reset();
    s_device = nullptr;
}

stratus::PipelineHandle pokeDepthPipeline() {
    return s_pokeDepthPipeline;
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

stratus::PipelineHandle depthColorCopyPipeline() {
    return s_depthColorCopyPipeline;
}

bool pipelinesWait() {
    std::unique_lock lock(s_buildMutex);
    const bool requested = !s_waiting.empty();
    collectLocked();
    if (s_waiting.empty())
        return requested;
    s_doneSignal.wait(lock, [] {
        collectLocked();
        return s_waiting.empty();
    });
    return true;
}

uint64_t pipelineHash(uint64_t shader, u8 primitive, const rainfall::gpu::RenderState* state) {
    rainfall::gpu::RenderState resolved = {};
    if (state) {
        resolved = *state;
    } else {
        resolved.depthFunc = 3;
        resolved.depthTest = 1;
        resolved.depthWrite = 1;
        resolved.colorWrite = 1;
        resolved.alphaWrite = 1;
    }
    return pipelineHashWithWireframe(shader, primitive, resolved, wireframeForced());
}

stratus::PipelineHandle pipelineFor(const rainfall::gpu::FrameData& frame,
                                    const rainfall::gpu::DrawCommand& command, bool depthStencil) {
    if (command.shaderHash == 0)
        return {};
    const bool wireframe = wireframeForced();
    const uint64_t hash = pipelineHashWithWireframe(command.shaderHash, command.primitiveType,
                                                    command.renderState, wireframe, depthStencil);

    const auto found = s_pipelines.find(hash);
    if (found != s_pipelines.end()) {
        if (s_pending.contains(hash) && s_waiting.insert(hash).second)
            hurry(hash);
        s_cacheHits++;
        return found->second;
    }

    auto shaders = s_shaders.find(command.shaderHash);
    if (shaders == s_shaders.end()) {
        if (command.shaderConfigOffset == kNoConfig)
            return {};
        auto entry = std::make_shared<ShaderEntry>();
        std::memcpy(&entry->config, frame.uniformBuffer + command.shaderConfigOffset,
                    sizeof(entry->config));
        shaders = s_shaders.emplace(command.shaderHash, std::move(entry)).first;
#if RAINFALL_DEV_MODE
        rainfall::dev::statsRecordShaderCompile();
#endif
    }

    s_cacheMisses++;
    const BuildRequest request = {hash, command.primitiveType, command.renderState, shaders->second,
                                  wireframe, depthStencil};
    if (depthStencil)
        saveRecipe(request, command.shaderHash);
    enqueue(request);
    s_waiting.insert(hash);
    hurry(hash);
    return {};
}

}  // namespace rainfall::stratusgpu

#if RAINFALL_DEV_MODE
namespace rainfall::dev {
namespace {

const rainfall::stratusgpu::ShaderEntry* shaderSources(u64 hash) {
    const auto found = rainfall::stratusgpu::s_shaders.find(hash);
    if (found == rainfall::stratusgpu::s_shaders.end() ||
        !found->second->hasSources.load(std::memory_order_acquire))
        return nullptr;
    return found->second.get();
}

}  // namespace

int shaderGetCacheSize() {
    return static_cast<int>(rainfall::stratusgpu::s_shaders.size());
}

int shaderGetCacheEntries(u64* outHashes, int maxEntries) {
    int count = 0;
    for (const auto& [hash, entry] : rainfall::stratusgpu::s_shaders) {
        if (count >= maxEntries)
            break;
        outHashes[count++] = hash;
    }
    return count;
}

const char* shaderGetVertexSource(u64 hash) {
    const rainfall::stratusgpu::ShaderEntry* entry = shaderSources(hash);
    return entry ? entry->vertexSource.c_str() : nullptr;
}

const char* shaderGetFragmentSource(u64 hash) {
    const rainfall::stratusgpu::ShaderEntry* entry = shaderSources(hash);
    return entry ? entry->fragmentSource.c_str() : nullptr;
}

void shaderGetCacheStats(u32* hits, u32* misses) {
    if (hits)
        *hits = rainfall::stratusgpu::s_cacheHits;
    if (misses)
        *misses = rainfall::stratusgpu::s_cacheMisses;
}

}  // namespace rainfall::dev
#endif
