#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#include <cassert>
#include <cstdint>

extern "C" void rfGPUFrameTestSetFailAfter(int count);
IRFBackend* g_rfBackend = nullptr;

int main() {
    for (int failAfter = 0; failAfter <= 7; failAfter++) {
        RFGPUFrameData frame{};
        rfGPUFrameTestSetFailAfter(failAfter);
        rainfall::frame::init(&frame, 4096, 4096, 4);

        const bool complete = frame.cpuBuffer && frame.cpuIndexBuffer &&
                              frame.uniformBuffer && frame.commands &&
                              frame.renderCommandBuffer && frame.texBindingsPool &&
                              frame.paletteArena && frame.paletteSnapshots;
        const bool empty = !frame.cpuBuffer && !frame.cpuIndexBuffer &&
                           !frame.uniformBuffer && !frame.commands &&
                           !frame.renderCommandBuffer && !frame.texBindingsPool &&
                           !frame.paletteArena && !frame.paletteSnapshots;
        assert(complete || empty);
        rainfall::frame::shutdown(&frame);
    }

    rfGPUFrameTestSetFailAfter(-1);
    return 0;
}
