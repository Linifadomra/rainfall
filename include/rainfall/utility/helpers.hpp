#pragma once
#include <string>

namespace rainfall::utils {

std::string normalizePathCasing(const std::string& path);
std::string getFullPath(const std::string& gamePath);

}
