#include "backend_deko3d.h"
#include "backend_deko3d_internal.h"

rainfall::backend::Deko3d::Deko3d() {
    kind = rainfall::backend::Kind::Deko3d;
    name = "deko3d";
}

static rainfall::backend::Deko3d s_deko3dBackend;

namespace rainfall::backend {
IRFBackend* createDeko3d() {
    return &s_deko3dBackend;
}
} // namespace rainfall::backend

