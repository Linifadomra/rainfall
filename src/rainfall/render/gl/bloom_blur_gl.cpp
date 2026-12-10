#include "bloom_blur_gl.h"

#include "rainfall/log.h"
#include "rainfall/render/common/shader_gen_common.h"

#include <glad/glad.h>

namespace rainfall::efb {
namespace {

GLuint s_program = 0;
GLuint s_vao = 0;
GLuint s_fbo = 0;
GLuint s_temp = 0;
GLint s_srcLocation = -1;
GLint s_radiusLocation = -1;
GLint s_axisLocation = -1;
u16 s_tempWidth = 0;
u16 s_tempHeight = 0;
bool s_failed = false;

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

bool ensureProgram() {
    if (s_program != 0 || s_failed) {
        return s_program != 0;
    }

    std::string vsSource = rainfall::shader::bloomBlurVertex(rainfall::shader::Lang::Glsl);
    std::string fsSource = rainfall::shader::bloomBlurFragment(rainfall::shader::Lang::Glsl);
    GLuint vs = compile(GL_VERTEX_SHADER, vsSource.c_str());
    GLuint fs = compile(GL_FRAGMENT_SHADER, fsSource.c_str());
    if (vs != 0 && fs != 0) {
        s_program = glCreateProgram();
        glAttachShader(s_program, vs);
        glAttachShader(s_program, fs);
        glLinkProgram(s_program);

        GLint ok = 0;
        glGetProgramiv(s_program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glDeleteProgram(s_program);
            s_program = 0;
        }
    }
    glDeleteShader(vs);
    glDeleteShader(fs);

    if (s_program == 0) {
        s_failed = true;
        return false;
    }

    s_srcLocation = glGetUniformLocation(s_program, "uSrc");
    s_radiusLocation = glGetUniformLocation(s_program, "uRadius");
    s_axisLocation = glGetUniformLocation(s_program, "uAxis");
    glGenVertexArrays(1, &s_vao);
    glGenFramebuffers(1, &s_fbo);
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

void blurPass(GLuint src, GLuint dst, u16 width, u16 height, int radius, bool horizontal) {
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dst, 0);
    glViewport(0, 0, width, height);
    glBindTexture(GL_TEXTURE_2D, src);
    glUniform1i(s_srcLocation, 0);
    glUniform1i(s_radiusLocation, radius);
    glUniform2i(s_axisLocation, horizontal ? 1 : 0, horizontal ? 0 : 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

}
} // namespace rainfall::efb


namespace rainfall::efb {
void bloomBlurGL(unsigned int texture, u16 width, u16 height, int radius) {
    if (!ensureProgram()) {
        return;
    }

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    ensureTemp(width, height);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glUseProgram(s_program);
    glBindVertexArray(s_vao);
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, 0);

    blurPass(texture, s_temp, width, height, radius, true);
    blurPass(s_temp, texture, width, height, radius, false);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}

void bloomBlurGLShutdown() {
    glDeleteTextures(1, &s_temp);
    glDeleteFramebuffers(1, &s_fbo);
    glDeleteVertexArrays(1, &s_vao);
    if (s_program != 0) glDeleteProgram(s_program);
    s_program = s_vao = s_fbo = s_temp = 0;
    s_tempWidth = s_tempHeight = 0;
    s_failed = false;
}
} // namespace rainfall::efb

