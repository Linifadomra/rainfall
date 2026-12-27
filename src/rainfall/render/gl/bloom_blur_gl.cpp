#include "bloom_blur_gl.h"

#include "rainfall/log.h"
#include "rainfall/render/common/shader_gen_common.h"

#include <glad/glad.h>

namespace rainfall::efb {
namespace {

struct BlurProgram {
    GLuint program = 0;
    GLint src = -1;
    GLint radius = -1;
    GLint axis = -1;
    bool failed = false;
};

BlurProgram s_blur;
BlurProgram s_depthAwareBlur;
GLuint s_vao = 0;
GLuint s_fbo = 0;
GLuint s_temp = 0;
u16 s_tempWidth = 0;
u16 s_tempHeight = 0;

GLuint compile(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
        rainfall::logging::error("bloomblur", "shader compile failed: %s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool ensureProgram(BlurProgram& blur, bool depthAware) {
    if (blur.program != 0 || blur.failed) {
        return blur.program != 0;
    }

    std::string vsSource = rainfall::shader::bloomBlurVertex(rainfall::shader::Lang::Glsl);
    std::string fsSource = rainfall::shader::bloomBlurFragment(rainfall::shader::Lang::Glsl, depthAware);
    GLuint vs = compile(GL_VERTEX_SHADER, vsSource.c_str());
    GLuint fs = compile(GL_FRAGMENT_SHADER, fsSource.c_str());
    if (vs != 0 && fs != 0) {
        blur.program = glCreateProgram();
        glAttachShader(blur.program, vs);
        glAttachShader(blur.program, fs);
        glLinkProgram(blur.program);

        GLint ok = 0;
        glGetProgramiv(blur.program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(blur.program);
            blur.program = 0;
        }
    }
    glDeleteShader(vs);
    glDeleteShader(fs);

    if (blur.program == 0) {
        blur.failed = true;
        return false;
    }

    blur.src = glGetUniformLocation(blur.program, "uSrc");
    blur.radius = glGetUniformLocation(blur.program, "uRadius");
    blur.axis = glGetUniformLocation(blur.program, "uAxis");
    if (s_vao == 0) glGenVertexArrays(1, &s_vao);
    if (s_fbo == 0) glGenFramebuffers(1, &s_fbo);
    return true;
}

void ensureTemp(u16 width, u16 height) {
    if (s_temp != 0 && s_tempWidth == width && s_tempHeight == height) {
        return;
    }
    if (s_temp == 0) {
        glGenTextures(1, &s_temp);
    }

    glBindTexture(GL_TEXTURE_2D, s_temp);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    s_tempWidth = width;
    s_tempHeight = height;
}

void blurPass(const BlurProgram& blur, GLuint src, GLuint dst, u16 width, u16 height, int radius, bool horizontal) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
    glViewport(0, 0, width, height);
    glBindTexture(GL_TEXTURE_2D, src);
    glUniform1i(blur.src, 0);
    glUniform1i(blur.radius, radius);
    glUniform2i(blur.axis, horizontal ? 1 : 0, horizontal ? 0 : 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void runBlur(const BlurProgram& blur, GLuint texture, u16 width, u16 height, int radius) {
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    ensureTemp(width, height);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(blur.program);
    glBindVertexArray(s_vao);
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);

    blurPass(blur, texture, s_temp, width, height, radius, true);
    blurPass(blur, s_temp, texture, width, height, radius, false);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}

}
} // namespace rainfall::efb


namespace rainfall::efb {
void bloomBlurGL(unsigned int texture, u16 width, u16 height, int radius) {
    if (ensureProgram(s_blur, false)) {
        runBlur(s_blur, texture, width, height, radius);
    }
}

void depthAwareBlurGL(unsigned int texture, u16 width, u16 height, int radius, unsigned int depth,
                      const ScaledSrcRect& depthRect, bool reversedDepth) {
    if (width == 0 || height == 0) {
        return;
    }
    if (depth == 0 || !ensureProgram(s_depthAwareBlur, true)) {
        bloomBlurGL(texture, width, height, radius);
        return;
    }

    GLint previousTexture = 0;
    GLint previousSampler = 0;
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
    glGetIntegerv(GL_SAMPLER_BINDING, &previousSampler);
    glBindSampler(1, 0);
    glBindTexture(GL_TEXTURE_2D, depth);

    const GLuint program = s_depthAwareBlur.program;
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "uDepth"), 1);
    glUniform4f(glGetUniformLocation(program, "uDepthMap"), (float)depthRect.x, (float)(depthRect.yBottom + depthRect.h),
                (float)depthRect.w / (float)width, -(float)depthRect.h / (float)height);
    glUniform2f(glGetUniformLocation(program, "uDepthRange"), reversedDepth ? 0.0f : 1.0f, reversedDepth ? 1.0f : -1.0f);

    runBlur(s_depthAwareBlur, texture, width, height, radius);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previousTexture);
    glBindSampler(1, (GLuint)previousSampler);
    glActiveTexture(GL_TEXTURE0);
}

void bloomBlurGLShutdown() {
    glDeleteTextures(1, &s_temp);
    glDeleteFramebuffers(1, &s_fbo);
    glDeleteVertexArrays(1, &s_vao);
    if (s_blur.program != 0) glDeleteProgram(s_blur.program);
    if (s_depthAwareBlur.program != 0) glDeleteProgram(s_depthAwareBlur.program);
    s_blur = {};
    s_depthAwareBlur = {};
    s_vao = s_fbo = s_temp = 0;
    s_tempWidth = s_tempHeight = 0;
}
} // namespace rainfall::efb

