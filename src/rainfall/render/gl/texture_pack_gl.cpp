#include "backend_gl_internal.h"
#include "rainfall/log.h"
#include "rainfall/render/texture/texture_pack_backend.h"

#include <glad/glad.h>

#include <cstring>

namespace rainfall::deferred {
void deferRelease(void (*callback)(void*), void* userdata);
} // namespace rainfall::deferred


namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL();
} // namespace rainfall::texturepack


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

GLenum toGLInternalFormat(RFPackTexFormat fmt)
{
    switch (fmt) {
    case RF_PACKTEX_RGBA8:    return GL_RGBA8;
    case RF_PACKTEX_BC1:      return kCompressedRgbaS3tcDxt1;
    case RF_PACKTEX_BC1_SRGB: return kCompressedSrgbAlphaS3tcDxt1;
    case RF_PACKTEX_BC2:      return kCompressedRgbaS3tcDxt3;
    case RF_PACKTEX_BC2_SRGB: return kCompressedSrgbAlphaS3tcDxt3;
    case RF_PACKTEX_BC3:      return kCompressedRgbaS3tcDxt5;
    case RF_PACKTEX_BC3_SRGB: return kCompressedSrgbAlphaS3tcDxt5;
    case RF_PACKTEX_BC7:      return kCompressedRgbaBptcUnorm;
    case RF_PACKTEX_BC7_SRGB: return kCompressedSrgbAlphaBptcUnorm;
    default:                  return 0;
    }
}

bool supportsFormatCached(RFPackTexFormat fmt)
{
    switch (fmt) {
    case RF_PACKTEX_RGBA8:
        return true;
    case RF_PACKTEX_BC1:
    case RF_PACKTEX_BC2:
    case RF_PACKTEX_BC3:
        return s_support.s3tc;
    case RF_PACKTEX_BC1_SRGB:
    case RF_PACKTEX_BC2_SRGB:
    case RF_PACKTEX_BC3_SRGB:
        return s_support.srgbS3tc;
    case RF_PACKTEX_BC7:
    case RF_PACKTEX_BC7_SRGB:
        return s_support.bptc;
    default:
        return false;
    }
}

void releaseTextureCallback(void* userdata)
{
    if (!userdata || !rainfall::gl::acquireContext()) {
        return;
    }
    GLuint id = (GLuint)(uintptr_t)userdata;
    glDeleteTextures(1, &id);
    rainfall::gl::releaseContext();
}

class RFTexturePackBackendGL final : public IRFTexturePackBackend {
public:
    bool supportsFormat(RFPackTexFormat format) override
    {
        return supportsFormatCached(format);
    }

    bool canGenerateMips(RFPackTexFormat format) override
    {
        return format == RF_PACKTEX_RGBA8;
    }

    void* createTexture(const RFPackTexUpload& upload) override
    {
        const GLenum internalFormat = toGLInternalFormat(upload.format);
        if (internalFormat == 0) {
            return nullptr;
        }
        if (!rainfall::gl::acquireContext()) {
            return nullptr;
        }

        GLuint tex = 0;
        glGenTextures(1, &tex);
        if (!tex) {
            rainfall::gl::releaseContext();
            return nullptr;
        }

        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)upload.totalLevels - 1);

        for (u32 i = 0; i < upload.levelCount; i++) {
            const GLsizei w = upload.levelWidth[i] > 0 ? upload.levelWidth[i] : 1;
            const GLsizei h = upload.levelHeight[i] > 0 ? upload.levelHeight[i] : 1;
            if (upload.format == RF_PACKTEX_RGBA8) {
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
        rainfall::gl::releaseContext();
        return (void*)(uintptr_t)tex;
    }

    void releaseTexture(void* texture) override
    {
        if (texture) {
            rainfall::deferred::deferRelease(releaseTextureCallback, texture);
        }
    }
};

RFTexturePackBackendGL s_backend;

}

namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL()
{
    if (!s_support.queried && rainfall::gl::acquireContext()) {
        queryExtensionsLocked();
        rainfall::gl::releaseContext();
    }
    return &s_backend;
}
} // namespace rainfall::texturepack

