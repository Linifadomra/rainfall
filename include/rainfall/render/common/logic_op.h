#pragma once

#include "dolphin/types.h"

#include <ostream>

namespace rainfall::render::blend {

/* GX_LO_? */
inline const char* logicOpIntExpr(u8 op) {
    static const char* kExprs[16] = {
        "int4(0, 0, 0, 0)",         // CLEAR
        "src & dst",                // AND
        "src & ~dst",               // REVAND
        "src",                      // COPY
        "~src & dst",               // INVAND
        "dst",                      // NOOP
        "src ^ dst",                // XOR
        "src | dst",                // OR
        "~(src | dst)",             // NOR
        "~(src ^ dst)",             // EQUIV
        "~dst",                     // INV
        "src | ~dst",               // REVOR
        "~src",                     // INVCOPY
        "~src | dst",               // INVOR
        "~(src & dst)",             // NAND
        "int4(255, 255, 255, 255)", // SET
    };
    return kExprs[op & 15u];
}

inline void emitLogicOp(std::ostream& fs, u8 op, const char* prev = "prev") {
    fs << "    {\n";
    fs << "        float4 rf_fb = RF_FRAMEBUFFER_LOAD();\n";
    fs << "        int4 src = int4(round(" << prev << " * 255.0));\n";
    fs << "        int4 dst = int4(round(rf_fb * 255.0));\n";
    fs << "        int4 outc = (" << logicOpIntExpr(op) << ") & int4(255, 255, 255, 255);\n";
    fs << "        " << prev << " = float4(outc) * (1.0 / 255.0);\n";
    fs << "    }\n";
}

} // namespace rainfall::render::blend
