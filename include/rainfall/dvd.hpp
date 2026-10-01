
#pragma once
#include <string>

namespace rainfall::dvd {
using GameId = char[8];

void setDiscLocation(const std::string& location);
GameId* getDiscId();

}
