#include "backend_deko3d.h"
#include "backend_deko3d_internal.h"

RFBackendDeko3d::RFBackendDeko3d() {
    kind = RF_BACKEND_KIND_DEKO3D;
    name = "deko3d";
}

static RFBackendDeko3d s_deko3dBackend;

namespace rainfall::backend {
IRFBackend* createDeko3d() {
    return &s_deko3dBackend;
}
} // namespace rainfall::backend

