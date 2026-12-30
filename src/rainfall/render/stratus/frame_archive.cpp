#include "frame_archive.h"
#include "frame_replay.h"
#include "resources_stratus.h"
#include "rainfall/render/gx_internal/shader.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace rainfall::stratusgpu {
namespace {

using Bytes = std::vector<std::byte>;

struct Header {
    char magic[8] = {'R', 'F', 'F', 'R', 'A', 'M', 'E', 1};
    u32 cacheVersion = gpu::kCacheVersion;
    u32 drawSize = sizeof(gpu::DrawCommand);
    u32 configSize = sizeof(shader::Config);
    u32 copySize = sizeof(gpu::EFBCopyCmd);
    u64 checksum = 0;

    bool operator==(const Header&) const = default;
};

struct Image {
    stratus::TextureFormat format;
    u32 width, height, levels;
    u32 generateMips, target;
};

struct Binding {
    u32 texture, sampler;
};

struct Texture {
    Image image;
    Bytes pixels;
};

std::mutex s_mutex;
std::unordered_map<u32, Texture> s_textures;
std::unordered_map<u32, stratus::SamplerDesc> s_samplers;
std::unordered_map<u32, Bytes> s_pages;

struct Writer {
    Bytes bytes;

    template <class T> void append(std::span<T> values) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto data = std::as_bytes(values);
        bytes.insert(bytes.end(), data.begin(), data.end());
    }

    template <class T> void put(const T& value) {
        append(std::span(&value, 1));
    }

    void array(const auto& values) {
        put(static_cast<u32>(values.size()));
        if (!values.empty()) append(std::span(values));
    }
};

struct Reader {
    std::span<const std::byte> bytes;

    template <class T> bool get(T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (bytes.size() < sizeof(T)) return false;
        std::memcpy(&value, bytes.data(), sizeof(T));
        bytes = bytes.subspan(sizeof(T));
        return true;
    }

    template <class T> bool array(std::vector<T>& values, size_t limit = UINT32_MAX) {
        static_assert(std::is_trivially_copyable_v<T>);
        u32 count;
        if (!get(count) || count > limit || count > bytes.size() / sizeof(T)) return false;
        values.resize(count);
        if (count) std::memcpy(values.data(), bytes.data(), count * sizeof(T));
        bytes = bytes.subspan(count * sizeof(T));
        return true;
    }
};

}  // namespace

void rememberTexture(stratus::TextureHandle handle, const stratus::TextureDesc& desc) {
    const std::lock_guard lock(s_mutex);
    s_textures[handle.id] = {{desc.format, desc.width, desc.height, desc.mipLevels,
                              desc.generateMipmaps, desc.renderTarget},
                             {desc.data.begin(), desc.data.end()}};
}

void rememberSampler(stratus::SamplerHandle handle, const stratus::SamplerDesc& desc) {
    const std::lock_guard lock(s_mutex);
    s_samplers[handle.id] = desc;
}

void rememberVertices(stratus::BufferHandle handle, u32 offset, std::span<const std::byte> data) {
    const std::lock_guard lock(s_mutex);
    Bytes& bytes = s_pages[handle.id];
    bytes.resize(offset + data.size());
    std::memcpy(bytes.data() + offset, data.data(), data.size());
}

void forgetTexture(stratus::TextureHandle handle) {
    const std::lock_guard lock(s_mutex);
    s_textures.erase(handle.id);
}

void forgetVertices(stratus::BufferHandle handle) {
    const std::lock_guard lock(s_mutex);
    s_pages.erase(handle.id);
}

void clearFrameResources() {
    const std::lock_guard lock(s_mutex);
    s_textures.clear();
    s_samplers.clear();
    s_pages.clear();
}

bool FrameArchive::write(const char* path, stratus::Device& device, const FrameReplay& replay,
                         const gpu::FrameData& frame, std::span<const stratus::BufferHandle> buffers) {
    const std::lock_guard lock(s_mutex);
    Writer out;
    out.put(info);
    out.array(std::span(frame.cpuBuffer, frame.cpuWriteOffset));
    out.array(std::span(frame.cpuIndexBuffer, frame.indexWriteOffset));
    out.array(std::span(frame.uniformBuffer, frame.uniformWriteOffset));
    out.array(depths);

    std::vector<Binding> slots;
    std::unordered_set<u32> textures, samplers, pagesUsed;
    draws.assign(frame.commands, frame.commands + frame.commandCount);
    for (size_t i = 0; i < draws.size(); ++i) {
        auto& draw = draws[i];
        draw.resolvedPipeline = nullptr;
        draw.texBindingsHash = 0;
        draw.vertexBufferHandle = buffers[i].id;
        if (buffers[i]) pagesUsed.insert(buffers[i].id);
        if (!draw.vertexCount || draw.texBindingsOffset == gpu::kTexbindingsOffsetNone)
            draw.numTexBindings = 0;
        if (!draw.numTexBindings) continue;
        const auto* src = reinterpret_cast<const gpu::TexBinding*>(frame.texBindingsPool + draw.texBindingsOffset);
        draw.texBindingsOffset = static_cast<u32>(slots.size() * sizeof(gpu::TexBinding));
        for (u32 j = 0; j < draw.numTexBindings; ++j) {
            const auto texture = toTexture(src[j].texture);
            const auto sampler = static_cast<u32>(reinterpret_cast<uintptr_t>(src[j].sampler));
            slots.push_back({texture.id, sampler});
            if (texture) textures.insert(texture.id);
            if (sampler) samplers.insert(sampler);
        }
    }
    out.array(draws);
    out.array(slots);
    copies.assign(frame.efbCopies, frame.efbCopies + frame.efbCopyCount);
    for (auto& copy : copies) copy.destPtr = nullptr;
    out.array(copies);
    for (auto& copy : prepared) {
        if (copy.target) textures.insert(copy.target.id);
        copy.temporary = {};
    }
    out.array(prepared);
    out.put(static_cast<u32>(pagesUsed.size()));
    for (u32 id : pagesUsed) {
        const auto it = s_pages.find(id);
        if (it == s_pages.end()) return false;
        out.put(id);
        out.array(it->second);
    }
    out.put(static_cast<u32>(samplers.size()));
    for (u32 id : samplers) {
        const auto it = s_samplers.find(id);
        if (it == s_samplers.end()) return false;
        out.put(id);
        out.put(it->second);
    }
    if (savedColor) textures.insert(savedColor.id);
    out.put(savedColor.id);
    out.put(static_cast<u32>(textures.size()));
    for (u32 id : textures) {
        out.put(id);
        const auto it = s_textures.find(id);
        if (id != savedColor.id && it == s_textures.end()) return false;
        const Image image = id == savedColor.id ?
            Image{stratus::TextureFormat::RGBA8, info.width, info.height, 1, 0, 1} : it->second.image;
        out.put(image);
        if (image.target) {
            Bytes pixels(size_t(image.width) * image.height * 4);
            if (!device.readTexture(replay.initialTexture({id}), pixels)) return false;
            out.array(pixels);
        } else {
            out.array(it->second.pixels);
        }
    }
    if (out.bytes.size() > UINT32_MAX) return false;
    Header header;
    header.checksum = gpu::hashBytes64(out.bytes.data(), static_cast<u32>(out.bytes.size()), 0);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(&header), sizeof(header));
    file.write(reinterpret_cast<const char*>(out.bytes.data()), out.bytes.size());
    file.close();
    return file.good();
}

bool FrameArchive::read(const char* path, stratus::Device& device, gpu::FrameData& frame) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= std::streamoff(sizeof(Header)) || size > std::streamoff(UINT32_MAX)) return false;
    Header header, expected;
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
    expected.checksum = header.checksum;
    if (header != expected) return false;
    Bytes data(static_cast<size_t>(size) - sizeof(header));
    if (!file.read(reinterpret_cast<char*>(data.data()), data.size()) ||
        gpu::hashBytes64(data.data(), static_cast<u32>(data.size()), 0) != header.checksum)
        return false;

    Reader in{data};
    std::vector<Binding> slots;
    if (!in.get(info) || !info.width || !info.height || info.width > 16384 || info.height > 16384 ||
        !(info.baseWidth > 0 && info.baseHeight > 0) ||
        !in.array(vertices, gpu::kRingBufferSize) || !in.array(indices, gpu::kRingBufferSize) ||
        !in.array(uniforms) || !in.array(depths, 640 * 528) ||
        depths.size() != size_t(info.poke.w) * info.poke.h ||
        !in.array(draws, 131072) || !in.array(slots, draws.size() * shader::kMaxTextures) ||
        !in.array(copies, gpu::kMaxEfbCopies) || !in.array(prepared, copies.size()) ||
        prepared.size() != copies.size())
        return false;

    std::unordered_map<u32, stratus::BufferHandle> buffers;
    std::unordered_map<u32, stratus::SamplerHandle> samplers;
    std::unordered_map<u32, stratus::TextureHandle> textures;
    u32 count, id, saved;
    if (!in.get(count) || count > draws.size()) return false;
    Bytes bytes;
    for (u32 i = 0; i < count; ++i) {
        if (!in.get(id) || !id || !in.array(bytes, 16 * 1024 * 1024)) return false;
        buffers[id] = device.createBuffer({bytes, stratus::BufferUsage::Vertex});
        if (!buffers[id]) return false;
    }
    if (!in.get(count) || count > slots.size()) return false;
    for (u32 i = 0; i < count; ++i) {
        stratus::SamplerDesc desc;
        if (!in.get(id) || !id || !in.get(desc)) return false;
        samplers[id] = device.createSampler(desc);
        if (!samplers[id]) return false;
    }
    if (!in.get(saved) || !in.get(count) || count > slots.size() + copies.size() + 1) return false;
    for (u32 i = 0; i < count; ++i) {
        Image image;
        if (!in.get(id) || !id || !in.get(image) || !image.width || !image.height ||
            image.width > 16384 || image.height > 16384 || !in.array(bytes) || bytes.empty())
            return false;
        textures[id] = device.createTexture({.format = image.format, .width = image.width,
            .height = image.height, .renderTarget = image.target != 0, .data = bytes,
            .mipLevels = image.levels, .generateMipmaps = image.generateMips != 0});
        if (!textures[id]) return false;
    }
    if (!in.bytes.empty()) return false;
    if (saved) {
        savedColor = textures[saved];
        if (!savedColor) return false;
    }
    for (size_t i = 0; i < copies.size(); ++i) {
        copies[i].destPtr = nullptr;
        auto& copy = prepared[i];
        copy.temporary = {};
        if (!copy.target) continue;
        copy.target = textures[copy.target.id];
        if (!copy.target || copy.radius < 0 || copy.radius > 32) return false;
        if (copy.radius) {
            copy.temporary = device.createTexture({.width = copy.width, .height = copy.height, .renderTarget = true});
            if (!copy.temporary) return false;
        }
    }
    for (const Binding& slot : slots) {
        auto& binding = bindings.emplace_back();
        binding.texture = toPointer(textures[slot.texture]);
        binding.sampler = reinterpret_cast<void*>(uintptr_t(samplers[slot.sampler].id));
        if ((slot.texture && !binding.texture) || (slot.sampler && !binding.sampler)) return false;
    }
    for (auto& draw : draws) {
        auto& page = pages.emplace_back();
        if (draw.vertexBufferHandle) {
            page = buffers[static_cast<u32>(draw.vertexBufferHandle)];
            if (!page) return false;
        }
        draw.resolvedPipeline = nullptr;
        if (!draw.vertexCount) continue;
        if (draw.numTexBindings > shader::kMaxTextures ||
            (draw.numTexBindings && (draw.texBindingsOffset % sizeof(gpu::TexBinding) ||
             draw.texBindingsOffset / sizeof(gpu::TexBinding) + draw.numTexBindings > bindings.size())))
            return false;
        if (draw.shaderHash) {
            if (size_t(draw.shaderConfigOffset) + sizeof(shader::Config) > uniforms.size()) return false;
            shader::Config config;
            std::memcpy(&config, uniforms.data() + draw.shaderConfigOffset, sizeof(config));
            if (config.numTevStages > shader::kMaxTevStages || config.numTexGens > shader::kMaxTexCoords ||
                config.numIndStages > 4 || config.numColorChans > shader::kMaxColors) return false;
        }
        for (u32 offset : {draw.drawVtxUniformOffset, draw.stateVtxUniformOffset, draw.boneVtxUniformOffset,
                           draw.fragUniformOffset, draw.fragPaletteUniformOffset})
            if (offset != UINT32_MAX && (offset >= uniforms.size() || offset % stratus::kUniformOffsetAlignment))
                return false;
    }
    frame.cpuBuffer = vertices.data();
    frame.cpuWriteOffset = static_cast<u32>(vertices.size());
    frame.cpuIndexBuffer = indices.data();
    frame.indexWriteOffset = static_cast<u32>(indices.size());
    frame.uniformBuffer = uniforms.data();
    frame.uniformWriteOffset = static_cast<u32>(uniforms.size());
    frame.texBindingsPool = reinterpret_cast<u8*>(bindings.data());
    frame.commands = draws.data();
    frame.commandCount = static_cast<u32>(draws.size());
    frame.preMergeCommandCount = info.recorded;
    frame.postMergeCommandCount = info.merged;
    frame.efbCopyCount = static_cast<u32>(copies.size());
    std::copy(copies.begin(), copies.end(), frame.efbCopies);
    std::copy_n(info.clearColor, 4, frame.clearColor);
    return true;
}

}  // namespace rainfall::stratusgpu
