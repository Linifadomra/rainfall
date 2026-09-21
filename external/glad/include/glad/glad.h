/*
 * Compatibility shim: Rainfall sources include <glad/glad.h> and call
 * gladLoadGLLoader(). Generated loader is glad2 (GL 3.3 core) in glad/gl.h.
 */
#pragma once

#include <glad/gl.h>

#ifndef GLADloadproc
typedef GLADloadfunc GLADloadproc;
#endif

static inline int gladLoadGLLoader(GLADloadproc load) {
    return gladLoadGL(load);
}
