#include "backend_gl.h"
#include "backend_gl_internal.h"

RFBackendGL::RFBackendGL() {
    kind = RF_BACKEND_KIND_OPENGL;
    name = "opengl";
}

static RFBackendGL s_glBackend;

extern "C" bool rfGLReversedDepthActive(void) {
    return s_glBackend.reversedDepth;
}

void RFBackendGL::resetPersistentVertices() {
    gl_resetPersistentVertices(nullptr);
}

IRFTexturePackBackend* rfTexturePackBackendCreate_GL();

IRFTexturePackBackend* RFBackendGL::texturePackBackend() {
    return rfTexturePackBackendCreate_GL();
}

IRFBackend* rfBackendCreate_GL() {
    return &s_glBackend;
}
