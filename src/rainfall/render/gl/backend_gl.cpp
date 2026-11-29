#include "backend_gl.h"
#include "backend_gl_internal.h"

rainfall::backend::GL::GL() {
    kind = rainfall::backend::Kind::Opengl;
    name = "opengl";
}

static rainfall::backend::GL s_glBackend;

namespace rainfall::gl {
bool reversedDepthActive(void) {
    return s_glBackend.reversedDepth;
}
} // namespace rainfall::gl


void rainfall::backend::GL::resetPersistentVertices() {
    rainfall::gl::resetPersistentVertices(nullptr);
}

namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendGL();
} // namespace rainfall::texturepack


IRFTexturePackBackend* rainfall::backend::GL::texturePackBackend() {
    return rainfall::texturepack::createBackendGL();
}

namespace rainfall::backend {
IRFBackend* createGL() {
    return &s_glBackend;
}
} // namespace rainfall::backend

