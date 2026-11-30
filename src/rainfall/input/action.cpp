#include "rainfall/input/action.h"
#include "rainfall/input/hooks.h"

namespace rainfall::input {
namespace {
struct ActionInfo {
    const char* name;
    const char* key;
};

constexpr ActionInfo kGameCubeActions[GC_ACTION_COUNT] = {
    { "A Button",       "a"      },
    { "B Button",       "b"      },
    { "X Button",       "x"      },
    { "Y Button",       "y"      },
    { "L Trigger",      "l"      },
    { "R Trigger",      "r"      },
    { "Z Button",       "z"      },
    { "Start",          "start"  },
    { "D-Pad Up",       "dup"    },
    { "D-Pad Down",     "ddown"  },
    { "D-Pad Left",     "dleft"  },
    { "D-Pad Right",    "dright" },
    { "Stick Up",       "sup"    },
    { "Stick Down",     "sdown"  },
    { "Stick Left",     "sleft"  },
    { "Stick Right",    "sright" },
    { "C-Stick Up",     "cup"    },
    { "C-Stick Down",   "cdown"  },
    { "C-Stick Left",   "cleft"  },
    { "C-Stick Right",  "cright" },
    { "Slow Modifier",  "mslow"  },
    { "Turbo Modifier", "mturbo" },
    { "Rewind",         "rewind" },
};

constexpr ActionInfo kWiiActions[WII_ACTION_COUNT] = {
    { "A Button",       "a"       },
    { "B Button",       "b"       },
    { "1 Button",       "one"     },
    { "2 Button",       "two"     },
    { "C Button",       "c"       },
    { "Z Button",       "z"       },
    { "Plus",           "plus"    },
    { "Minus",          "minus"   },
    { "D-Pad Up",       "dup"     },
    { "D-Pad Down",     "ddown"   },
    { "D-Pad Left",     "dleft"   },
    { "D-Pad Right",    "dright"  },
    { "Stick Up",       "sup"     },
    { "Stick Down",     "sdown"   },
    { "Stick Left",     "sleft"   },
    { "Stick Right",    "sright"  },
    { "Pointer Up",     "pup"     },
    { "Pointer Down",   "pdown"   },
    { "Pointer Left",   "pleft"   },
    { "Pointer Right",  "pright"  },
    { "Center Pointer", "pcenter" },
    { "Shake",          "shake"   },
    { "Slow Modifier",  "mslow"   },
    { "Turbo Modifier", "mturbo"  },
    { "Rewind",         "rewind"  },
};

const ActionInfo* find(rainfall::input::Profile profile, int action) {
    if (action < 0 || action >= rainfall::input::profileActionCount(profile)) {
        return nullptr;
    }
    return profile == rainfall::input::Profile::Wii ? &kWiiActions[action] : &kGameCubeActions[action];
}
}
} // namespace rainfall::input


int rainfall::input::profileActionCount(rainfall::input::Profile profile) {
    return profile == rainfall::input::Profile::Wii ? WII_ACTION_COUNT : GC_ACTION_COUNT;
}

int rainfall::input::profileBindingSlots(rainfall::input::Profile profile) {
    return profile == rainfall::input::Profile::Wii ? rainfall::input::kWiiBindingSlots : rainfall::input::kGcBindingSlots;
}

const char* rainfall::input::actionName(rainfall::input::Profile profile, int action) {
    const ActionInfo* info = find(profile, action);
    return info ? info->name : "???";
}

const char* rainfall::input::actionKey(rainfall::input::Profile profile, int action) {
    const ActionInfo* info = find(profile, action);
    return info ? info->key : "";
}
