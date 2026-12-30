#include "slang-process.h"
#include "slang-string-escape-util.h"

#include <chrono>
#include <sys/file.h>
#include <thread>

extern "C" int flock(int, int) {
    return 0;
}

namespace Slang {

StringEscapeHandler* Process::getEscapeHandler() {
    return StringEscapeUtil::getHandler(StringEscapeUtil::Style::Space);
}

UnownedStringSlice Process::getExecutableSuffix() {
    return UnownedStringSlice::fromLiteral("");
}

SlangResult Process::create(const CommandLine&, Process::Flags, RefPtr<Process>&) {
    return SLANG_E_NOT_AVAILABLE;
}

void Process::sleepCurrentThread(Int timeInMs) {
    std::this_thread::sleep_for(std::chrono::milliseconds(timeInMs));
}

uint64_t Process::getClockTick() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

}
