#include "backend_gl_internal.h"
#include "rainfall/log.h"
#include "rainfall/render/texture/texture_pack_backend.h"
#if RAINFALL_DEV_MODE
#include "rainfall/dev/tweaker.h"
#endif

#include <glad/glad.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL();
void flushDeferredPackDeletesGL();
void drainDeferredPackDeletesGL(bool hasContext);
} // namespace rainfall::texturepack


namespace rainfall::texturepack {
namespace {

constexpr GLenum kCompressedRgbaS3tcDxt1 = 0x83F1;
constexpr GLenum kCompressedRgbaS3tcDxt3 = 0x83F2;
constexpr GLenum kCompressedRgbaS3tcDxt5 = 0x83F3;
constexpr GLenum kCompressedSrgbAlphaS3tcDxt1 = 0x8C4D;
constexpr GLenum kCompressedSrgbAlphaS3tcDxt3 = 0x8C4E;
constexpr GLenum kCompressedSrgbAlphaS3tcDxt5 = 0x8C4F;
constexpr GLenum kCompressedRgbaBptcUnorm = 0x8E8C;
constexpr GLenum kCompressedSrgbAlphaBptcUnorm = 0x8E8D;

struct GLExtensionSupport {
    bool queried = false;
    bool s3tc = false;
    bool srgbS3tc = false;
    bool bptc = false;
};

GLExtensionSupport s_support;

bool hasExtension(const char* name)
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; i++) {
        const GLubyte* ext = glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (ext && strcmp((const char*)ext, name) == 0) {
            return true;
        }
    }
    return false;
}

void queryExtensionsLocked()
{
    if (s_support.queried) {
        return;
    }
    s_support.s3tc = hasExtension("GL_EXT_texture_compression_s3tc") || hasExtension("GL_S3_s3tc");
    s_support.srgbS3tc = hasExtension("GL_EXT_texture_compression_s3tc_srgb") ||
                         (s_support.s3tc && hasExtension("GL_EXT_texture_sRGB"));
    s_support.bptc = hasExtension("GL_ARB_texture_compression_bptc");
    s_support.queried = true;
}

GLenum toGLInternalFormat(rainfall::texpack::TexFormat fmt)
{
    switch (fmt) {
    case rainfall::texpack::TexFormat::Rgba8:    return GL_RGBA8;
    case rainfall::texpack::TexFormat::Bc1:      return kCompressedRgbaS3tcDxt1;
    case rainfall::texpack::TexFormat::Bc1Srgb: return kCompressedSrgbAlphaS3tcDxt1;
    case rainfall::texpack::TexFormat::Bc2:      return kCompressedRgbaS3tcDxt3;
    case rainfall::texpack::TexFormat::Bc2Srgb: return kCompressedSrgbAlphaS3tcDxt3;
    case rainfall::texpack::TexFormat::Bc3:      return kCompressedRgbaS3tcDxt5;
    case rainfall::texpack::TexFormat::Bc3Srgb: return kCompressedSrgbAlphaS3tcDxt5;
    case rainfall::texpack::TexFormat::Bc7:      return kCompressedRgbaBptcUnorm;
    case rainfall::texpack::TexFormat::Bc7Srgb: return kCompressedSrgbAlphaBptcUnorm;
    default:                  return 0;
    }
}

bool supportsFormatCached(rainfall::texpack::TexFormat fmt)
{
    switch (fmt) {
    case rainfall::texpack::TexFormat::Rgba8:
        return true;
    case rainfall::texpack::TexFormat::Bc1:
    case rainfall::texpack::TexFormat::Bc2:
    case rainfall::texpack::TexFormat::Bc3:
        return s_support.s3tc;
    case rainfall::texpack::TexFormat::Bc1Srgb:
    case rainfall::texpack::TexFormat::Bc2Srgb:
    case rainfall::texpack::TexFormat::Bc3Srgb:
        return s_support.srgbS3tc;
    case rainfall::texpack::TexFormat::Bc7:
    case rainfall::texpack::TexFormat::Bc7Srgb:
        return s_support.bptc;
    default:
        return false;
    }
}

struct DeferredPackDelete {
    GLuint texture;
    u64 deferFrame;
};

std::mutex s_deferredDeleteMutex;
std::vector<DeferredPackDelete> s_deferredDeletes;
std::atomic<u64> s_packFrameCounter{0};

class BackendGL final : public IRFTexturePackBackend {
public:
    bool supportsFormat(rainfall::texpack::TexFormat format) override
    {
        return supportsFormatCached(format);
    }

    bool canGenerateMips(rainfall::texpack::TexFormat format) override
    {
        return format == rainfall::texpack::TexFormat::Rgba8;
    }

    void* createTexture(const rainfall::PackTexUpload& upload) override
    {
        const GLenum internalFormat = toGLInternalFormat(upload.format);
        if (internalFormat == 0) {
            return nullptr;
        }
        if (!rainfall::gl::isContextHeld()) {
            return (void*)(uintptr_t)rainfall::gl::packTextureCreatePooled(internalFormat, upload);
        }

        GLuint tex = 0;
        glGenTextures(1, &tex);
        if (!tex) {
            return nullptr;
        }

        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)upload.totalLevels - 1);

        for (u32 i = 0; i < upload.levelCount; i++) {
            const GLsizei w = upload.levelWidth[i] > 0 ? upload.levelWidth[i] : 1;
            const GLsizei h = upload.levelHeight[i] > 0 ? upload.levelHeight[i] : 1;
            if (upload.format == rainfall::texpack::TexFormat::Rgba8) {
                glTexImage2D(GL_TEXTURE_2D, (GLint)i, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             upload.levelData[i]);
            } else {
                glCompressedTexImage2D(GL_TEXTURE_2D, (GLint)i, internalFormat, w, h, 0,
                                       (GLsizei)upload.levelSize[i], upload.levelData[i]);
            }
        }

        if (upload.generateMips) {
            glGenerateMipmap(GL_TEXTURE_2D);
        }

        glBindTexture(GL_TEXTURE_2D, 0);
        return (void*)(uintptr_t)tex;
    }

    void releaseTexture(void* texture) override
    {
        const GLuint id = (GLuint)(uintptr_t)texture;
        if (!id) {
            return;
        }
        std::lock_guard<std::mutex> lock(s_deferredDeleteMutex);
        for (const DeferredPackDelete& entry : s_deferredDeletes) {
            if (entry.texture == id) {
                return;
            }
        }
        s_deferredDeletes.push_back({ id, s_packFrameCounter.load(std::memory_order_relaxed) });
    }
};

BackendGL s_backend;

}
} // namespace rainfall::texturepack


namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL()
{
    if (!s_support.queried && rainfall::gl::acquireContext()) {
        queryExtensionsLocked();
        rainfall::gl::releaseContext();
    }
    return &s_backend;
}

void flushDeferredPackDeletesGL()
{
#if RAINFALL_DEV_MODE
    dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (ov && ov->freezeFrame) {
        return;
    }
#endif
    const u64 curFrame = s_packFrameCounter.fetch_add(1, std::memory_order_acq_rel) + 1;
    std::vector<GLuint> toDelete;
    {
        std::lock_guard<std::mutex> lock(s_deferredDeleteMutex);
        size_t kept = 0;
        for (size_t i = 0; i < s_deferredDeletes.size(); i++) {
            const DeferredPackDelete& entry = s_deferredDeletes[i];
            if (curFrame >= entry.deferFrame + (u64)rainfall::gpu::kTextureDestroyDelay) {
                toDelete.push_back(entry.texture);
            } else {
                s_deferredDeletes[kept++] = entry;
            }
        }
        s_deferredDeletes.resize(kept);
    }
    if (!toDelete.empty()) {
        glDeleteTextures((GLsizei)toDelete.size(), toDelete.data());
    }
}

void drainDeferredPackDeletesGL(bool hasContext)
{
    std::vector<GLuint> toDelete;
    {
        std::lock_guard<std::mutex> lock(s_deferredDeleteMutex);
        toDelete.reserve(s_deferredDeletes.size());
        for (const DeferredPackDelete& entry : s_deferredDeletes) {
            toDelete.push_back(entry.texture);
        }
        s_deferredDeletes.clear();
    }
    s_support = {};
    if (hasContext && !toDelete.empty()) {
        glDeleteTextures((GLsizei)toDelete.size(), toDelete.data());
    }
}
} // namespace rainfall::texturepack

