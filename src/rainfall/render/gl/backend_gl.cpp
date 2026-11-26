#include "backend_gl.h"
#include "backend_gl_internal.h"

RFBackendGL::RFBackendGL() {
    kind = RF_BACKEND_KIND_OPENGL;
    name = "opengl";
}

static RFBackendGL s_glBackend;

namespace rainfall::gl {
bool reversedDepthActive(void) {
    return s_glBackend.reversedDepth;
}
} // namespace rainfall::gl


void RFBackendGL::resetPersistentVertices() {
    rainfall::gl::resetPersistentVertices(nullptr);
}

namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL();
} // namespace rainfall::texturepack


IRFTexturePackBackend* RFBackendGL::texturePackBackend() {
    return rainfall::texturepack::createBackendGL();
}

namespace rainfall::backend {
IRFBackend* createGL() {
    return &s_glBackend;
}
} // namespace rainfall::backend

