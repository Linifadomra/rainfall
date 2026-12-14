#include "rainfall/render/gpu/shader_cache_envelope.h"

namespace rainfall::shadercache {
std::string getTargetHookTag(const std::string& source, const std::string& defaultTag) {
    size_t pos = source.find("// TARGET:");
    if (pos == std::string::npos) {
        pos = source.find("// TARGET ");
    }
    if (pos != std::string::npos) {
        size_t start = pos + 9;
        if (start < source.size() && source[start] == ':') {
            start++;
        }
        while (start < source.size() && (source[start] == ' ' || source[start] == '\t')) {
            start++;
        }
        size_t end = start;
        while (end < source.size() && source[end] != '\r' && source[end] != '\n' &&
               source[end] != ' ' && source[end] != '\t') {
            end++;
        }
        if (end > start) {
            return source.substr(start, end - start);
        }
    }
    return defaultTag;
}
} // namespace rainfall::shadercache

