#include "rainfall/input/input.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

void RF_FormatBinding(RF_InputBinding b, char* buf, int bufSize) {
    switch (b.type) {
        case RF_SRC_KEYBOARD:
            snprintf(buf, bufSize, "key:%d", b.code);
            break;
        case RF_SRC_GAMEPAD_BUTTON:
            snprintf(buf, bufSize, "btn:%d", b.code);
            break;
        case RF_SRC_GAMEPAD_AXIS_POS:
            snprintf(buf, bufSize, "ax+:%d", b.code);
            break;
        case RF_SRC_GAMEPAD_AXIS_NEG:
            snprintf(buf, bufSize, "ax-:%d", b.code);
            break;
        case RF_SRC_MOUSE_BUTTON:
            snprintf(buf, bufSize, "mouse:%d", b.code);
            break;
        default:
            snprintf(buf, bufSize, "none");
            break;
    }
}

bool RF_ParseBinding(const char* str, RF_InputBinding* out) {
    if (strncmp(str, "key:", 4) == 0) {
        out->type = RF_SRC_KEYBOARD;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "btn:", 4) == 0) {
        out->type = RF_SRC_GAMEPAD_BUTTON;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "ax+:", 4) == 0) {
        out->type = RF_SRC_GAMEPAD_AXIS_POS;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "ax-:", 4) == 0) {
        out->type = RF_SRC_GAMEPAD_AXIS_NEG;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "mouse:", 6) == 0) {
        out->type = RF_SRC_MOUSE_BUTTON;
        out->code = atoi(str + 6);
        return true;
    } else if (strcmp(str, "none") == 0) {
        out->type = RF_SRC_NONE;
        out->code = 0;
        return true;
    }
    return false;
}
