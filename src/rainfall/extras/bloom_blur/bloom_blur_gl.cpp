#include "rainfall/extras/bloom_blur/bloom_blur_internal.h"

#if HAS_OPENGL_BACKEND

#include "rainfall/log.h"

#include <glad/glad.h>

namespace {

const char* kVertexSource =
    "#version 330 core\n"
    "void main() {\n"
    "    vec2 uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

const char* kFragmentSource =
    "#version 330 core\n"
    "uniform sampler2D uSrc;\n"
    "uniform int uRadius;\n"
    "uniform ivec2 uAxis;\n"
    "out vec4 oColor;\n"
    "void main() {\n"
    "    ivec2 size = textureSize(uSrc, 0);\n"
    "    ivec2 c = ivec2(gl_FragCoord.xy);\n"
    "    vec4 sum = vec4(0.0);\n"
    "    float count = 0.0;\n"
    "    for (int o = -uRadius; o <= uRadius; o++) {\n"
    "        ivec2 p = c + uAxis * o;\n"
    "        if (all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, size))) {\n"
    "            sum += texelFetch(uSrc, p, 0);\n"
    "            count += 1.0;\n"
    "        }\n"
    "    }\n"
    "    oColor = sum / max(count, 1.0);\n"
    "}\n";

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
        RF_ERROR("bloomblur", "shader compile failed: %s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool ensureProgram() {
    if (s_program != 0 || s_failed) {
        return s_program != 0;
    }

    GLuint vs = compile(GL_VERTEX_SHADER, kVertexSource);
    GLuint fs = compile(GL_FRAGMENT_SHADER, kFragmentSource);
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

void rfBloomBlurGL(unsigned int texture, u16 dstW, u16 dstH, u16 capW, u16 capH) {
    const int radius = rfBloomBlurRadius(dstW, dstH, capW);
    if (radius == 0 || !ensureProgram()) {
        return;
    }

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    ensureTemp(capW, capH);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glUseProgram(s_program);
    glBindVertexArray(s_vao);
    glBindFramebuffer(GL_FRAMEBUFFER, s_fbo);
    glActiveTexture(GL_TEXTURE0);

    blurPass(texture, s_temp, capW, capH, radius, true);
    blurPass(s_temp, texture, capW, capH, radius, false);

    glBindTexture(GL_TEXTURE_2D, 0);
    glBindVertexArray(0);
    glUseProgram(0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}

void rfBloomBlurGLShutdown(void) {
    glDeleteTextures(1, &s_temp);
    glDeleteFramebuffers(1, &s_fbo);
    glDeleteVertexArrays(1, &s_vao);
    if (s_program != 0) glDeleteProgram(s_program);
    s_program = s_vao = s_fbo = s_temp = 0;
    s_tempWidth = s_tempHeight = 0;
    s_failed = false;
}

#endif
