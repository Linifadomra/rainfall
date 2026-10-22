/*
 * Compatibility shim: Rainfall sources include <glad/glad.h> and call
 * gladLoadGLLoader(). Generated loader is glad2 (GL 3.3 core) in glad/gl.h.
 */
#pragma once

#if !RAINFALL_USE_GLES3 && !IMGUI_IMPL_OPENGL_ES3
#include <glad/gl.h>

#ifndef GLADloadproc
typedef GLADloadfunc GLADloadproc;
#endif

static inline int gladLoadGLLoader(GLADloadproc load) {
    return gladLoadGL(load);
}
#else
#include <glad/gles2.h>

#ifndef GLADloadproc
typedef GLADloadfunc GLADloadproc;
#endif

// GLES made these have float and double variants
#define glClearDepth glClearDepthf
#define glDepthRange glDepthRangef

// GLES only has glDrawBuffers
#define glDrawBuffer(x) {GLenum val = x; glDrawBuffers(1, &val);}

// GL_EXT_buffer_storage
#define GL_MAP_PERSISTENT_BIT GL_MAP_PERSISTENT_BIT_EXT
#define GL_MAP_COHERENT_BIT GL_MAP_COHERENT_BIT_EXT
#define glBufferStorage glBufferStorageEXT

// GL_NV_polygon_offset
#define glPolygonMode glPolygonModeNV
#define GL_POLYGON_MODE GL_POLYGON_MODE_NV
#define GL_FILL GL_FILL_NV
#define GL_LINE GL_LINE_NV
#define GL_POINT GL_POINT_NV

static inline int gladLoadGLLoader(GLADloadproc load) {
    return gladLoadGLES2(load);
}
#endif