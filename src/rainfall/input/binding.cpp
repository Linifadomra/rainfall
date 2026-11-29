#include "rainfall/input/input.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

void rainfall::input::formatBinding(rainfall::input::Binding b, char* buf, int bufSize) {
    switch (b.type) {
        case rainfall::input::SourceType::Keyboard:
            snprintf(buf, bufSize, "key:%d", b.code);
            break;
        case rainfall::input::SourceType::GamepadButton:
            snprintf(buf, bufSize, "btn:%d", b.code);
            break;
        case rainfall::input::SourceType::GamepadAxisPos:
            snprintf(buf, bufSize, "ax+:%d", b.code);
            break;
        case rainfall::input::SourceType::GamepadAxisNeg:
            snprintf(buf, bufSize, "ax-:%d", b.code);
            break;
        case rainfall::input::SourceType::MouseButton:
            snprintf(buf, bufSize, "mouse:%d", b.code);
            break;
        default:
            snprintf(buf, bufSize, "none");
            break;
    }
}

bool rainfall::input::parseBinding(const char* str, rainfall::input::Binding* out) {
    if (strncmp(str, "key:", 4) == 0) {
        out->type = rainfall::input::SourceType::Keyboard;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "btn:", 4) == 0) {
        out->type = rainfall::input::SourceType::GamepadButton;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "ax+:", 4) == 0) {
        out->type = rainfall::input::SourceType::GamepadAxisPos;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "ax-:", 4) == 0) {
        out->type = rainfall::input::SourceType::GamepadAxisNeg;
        out->code = atoi(str + 4);
        return true;
    } else if (strncmp(str, "mouse:", 6) == 0) {
        out->type = rainfall::input::SourceType::MouseButton;
        out->code = atoi(str + 6);
        return true;
    } else if (strcmp(str, "none") == 0) {
        out->type = rainfall::input::SourceType::None;
        out->code = 0;
        return true;
    }
    return false;
}
