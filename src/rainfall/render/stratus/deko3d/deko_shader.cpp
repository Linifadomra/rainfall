#include "deko_device.h"

#include <stratus/log.h>
#include <stratus/shader_compiler.h>

#include <compiler_iface.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <regex>

namespace rainfall::stratusgpu::deko {
namespace {

constexpr uint32_t kCodeBlockBytes = 4 * 1024 * 1024;
constexpr uint32_t kCodeFlags =
    DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code;
constexpr uint32_t kShaderVersion = 2;

constexpr const char* kCompatDefines =
    "#define gl_InstanceIndex (gl_InstanceID + gl_BaseInstance)\n"
    "#define gl_VertexIndex gl_VertexID\n"
    "#define sampler int\n";

struct Bindings {
    uint32_t textures = 0;
    std::array<uint8_t, stratus::kMaxTextureSlots> samplerOfTexture = {};
};

void replaceAll(std::string& text, const std::string& from, const std::string& to) {
    for (size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
}

std::unordered_map<std::string, uint32_t> takeDeclarations(std::string& source,
                                                          const std::regex& pattern,
                                                          const std::string& replacement) {
    std::unordered_map<std::string, uint32_t> found;
    for (std::sregex_iterator at(source.begin(), source.end(), pattern), end; at != end; ++at)
        found.emplace((*at)[3].str(), static_cast<uint32_t>(std::stoul((*at)[1].str())));
    source = std::regex_replace(source, pattern, replacement);
    return found;
}

std::string prepareSource(std::string source, Bindings& bindings) {
    source = std::regex_replace(source, std::regex(R"(,\s*set\s*=\s*\d+)"), "");
    source = std::regex_replace(
        source, std::regex(R"(layout\(push_constant\)(\s*layout\()std430)"),
        "layout(binding = " + std::to_string(kPushConstantSlot) + ")$1std140");
    source = std::regex_replace(source, std::regex(R"(\[\[\w+(\([^\]]*\))?\]\])"), "");

    const std::regex textureDeclaration(
        R"(layout\(binding = (\d+)\)\s*uniform (highp |mediump )?texture\w+ (\w+))");
    const std::regex samplerDeclaration(
        R"(layout\(binding = (\d+)\)\s*uniform (highp |mediump )?sampler (\w+);)");
    std::unordered_map<std::string, uint32_t> textures;
    for (std::sregex_iterator at(source.begin(), source.end(), textureDeclaration), end; at != end;
         ++at)
        textures.emplace((*at)[3].str(), static_cast<uint32_t>(std::stoul((*at)[1].str())));
    const auto samplers = takeDeclarations(source, samplerDeclaration, "const int $3 = 0;");

    for (uint32_t slot = 0; slot < bindings.samplerOfTexture.size(); slot++)
        bindings.samplerOfTexture[slot] = static_cast<uint8_t>(slot % stratus::kMaxSamplerSlots);

    const std::regex combined(R"((sampler\w+)\((\w+),\s*(\w+)\s*\))");
    for (std::sregex_iterator at(source.begin(), source.end(), combined), end; at != end; ++at) {
        const auto texture = textures.find((*at)[2].str());
        const auto sampler = samplers.find((*at)[3].str());
        if (texture != textures.end() && sampler != samplers.end() &&
            texture->second < bindings.samplerOfTexture.size())
            bindings.samplerOfTexture[texture->second] = static_cast<uint8_t>(sampler->second);
    }
    source = std::regex_replace(source, combined, "$2");

    for (const auto& [name, slot] : textures) {
        if (slot < stratus::kMaxTextureSlots)
            bindings.textures |= 1u << slot;
        source = std::regex_replace(
            source, std::regex("uniform (highp |mediump )?texture(\\w+) " + name + "\\b"),
            "uniform $1sampler$2 " + name);
    }
    replaceAll(source, "#extension GL_EXT_samplerless_texture_functions : require", "");
    replaceAll(source, "#extension GL_EXT_control_flow_attributes : require", "");

    const size_t afterVersion = source.find('\n');
    if (afterVersion != std::string::npos)
        source.insert(afterVersion + 1, kCompatDefines);
    return source;
}

std::vector<std::byte> buildShader(std::span<const std::byte> code, stratus::ShaderStage stage) {
    static std::mutex s_mutex;
    Bindings bindings;
    const std::string source = prepareSource(
        std::string(reinterpret_cast<const char*>(code.data()), code.size()), bindings);

    const std::lock_guard lock(s_mutex);
    DekoCompiler compiler(stage == stratus::ShaderStage::Vertex ? pipeline_stage_vertex
                                                                : pipeline_stage_fragment);
    void* data = nullptr;
    size_t size = 0;
    if (!compiler.CompileGlsl(source.c_str()) || !compiler.OutputDkshToMemory(&data, &size)) {
        stratus::logging::error("deko3d", "uam rejected a shader");
        std::fprintf(stderr, "%s\n", source.c_str());
        return {};
    }
    std::vector<std::byte> result(sizeof(bindings) + size);
    std::memcpy(result.data(), &bindings, sizeof(bindings));
    std::memcpy(result.data() + sizeof(bindings), data, size);
    std::free(data);
    return result;
}

}  // namespace

void useCustomShaders() {
    stratus::setCustomShaders({.input = stratus::ShaderFormat::Glsl,
                               .extension = "dksh",
                               .version = kShaderVersion,
                               .build = buildShader});
}

bool DekoDevice::loadShader(const std::vector<std::byte>& dksh, DkShader* shader) {
    struct Header {
        uint32_t magic;
        uint32_t headerSize;
        uint32_t controlSize;
        uint32_t codeSize;
        uint32_t programsOffset;
        uint32_t programCount;
    };
    Header header = {};
    if (dksh.size() < sizeof(header))
        return false;
    std::memcpy(&header, dksh.data(), sizeof(header));
    if (dksh.size() < size_t{header.controlSize} + header.codeSize || !header.codeSize)
        return false;

    const std::lock_guard lock(m_mutex);
    const uint32_t size = alignUp(header.codeSize, DK_SHADER_CODE_ALIGNMENT);
    if (!m_code || m_codeUsed + size + DK_SHADER_CODE_UNUSABLE_SIZE > m_code.size) {
        m_code = m_memory.allocate(
            std::max(kCodeBlockBytes, alignUp(size + DK_SHADER_CODE_UNUSABLE_SIZE,
                                              DK_MEMBLOCK_ALIGNMENT)),
            DK_MEMBLOCK_ALIGNMENT, kCodeFlags);
        if (!m_code)
            return false;
        m_codeBlocks.push_back(m_code);
        m_codeUsed = 0;
    }
    std::memcpy(m_code.cpu() + m_codeUsed, dksh.data() + header.controlSize, header.codeSize);

    DkShaderMaker maker;
    dkShaderMakerDefaults(&maker, m_code.block, m_code.offset + m_codeUsed);
    maker.control = dksh.data();
    maker.programId = 0;
    dkShaderInitialize(shader, &maker);
    m_codeUsed += size;
    return dkShaderIsValid(shader);
}

stratus::ShaderHandle DekoDevice::createShader(const stratus::ShaderDesc& desc) {
    Bindings bindings;
    if (desc.code.size() <= sizeof(bindings) || desc.stage == stratus::ShaderStage::Compute)
        return {};
    std::memcpy(&bindings, desc.code.data(), sizeof(bindings));
    const std::vector<std::byte> dksh(desc.code.begin() + sizeof(bindings), desc.code.end());

    Shader shader;
    shader.stage = desc.stage;
    shader.textures = bindings.textures;
    shader.samplerOfTexture = bindings.samplerOfTexture;
    if (!loadShader(dksh, &shader.shader))
        return {};
    const std::lock_guard lock(m_mutex);
    return {m_shaders.add(shader)};
}

void DekoDevice::destroy(stratus::ShaderHandle shader) {
    const std::lock_guard lock(m_mutex);
    m_shaders.erase(shader.id);
}

}  // namespace rainfall::stratusgpu::deko
