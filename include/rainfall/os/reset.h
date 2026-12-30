#pragma once

#ifndef RAINFALL_OS_RESET_H
#define RAINFALL_OS_RESET_H

#include <dolphin/types.h>
#include "rainfall/rf_export.h"

namespace rainfall::os {

using ResetSystemCallbackFn = void (*)(int reset, u32 resetCode, BOOL forceMenu);
using ResetButtonQueryFn = bool (*)();

RF_EXPORT void setResetSystemCallback(ResetSystemCallbackFn fn);
RF_EXPORT void setResetButtonQuery(ResetButtonQueryFn fn);
RF_EXPORT void setResetCode(u32 resetCode);

} // namespace rainfall::os

#endif
