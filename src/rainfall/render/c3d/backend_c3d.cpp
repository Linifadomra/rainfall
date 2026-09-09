#ifdef __3DS__

#include "backend_c3d.h"
#include "backend_c3d_internal.h"

RFBackendC3D::RFBackendC3D() {
    kind = RF_BACKEND_KIND_C3D;
    name = "c3d";
}

static RFBackendC3D s_c3dBackend;

void RFBackendC3D::resetPersistentVertices() {
    rfC3DDestroyPersistentVertexPages();
}

IRFBackend* rfBackendCreate_C3D() {
    return &s_c3dBackend;
}

#else

#include "rainfall/render/backend.h"

IRFBackend* rfBackendCreate_C3D() {
    return nullptr;
}

#endif
