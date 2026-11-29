#pragma once

#ifndef RAINFALL_VIEWPORT_MATH_H
#define RAINFALL_VIEWPORT_MATH_H

namespace rainfall {
struct LetterboxViewport {
    int x, y, width, height;
};
} // namespace rainfall

namespace rainfall::viewport {
inline LetterboxViewport computeLetterboxViewport(int windowWidth, int windowHeight,
                                                       float gameAspect) {
    LetterboxViewport vp = {0, 0, windowWidth, windowHeight};
    if (windowWidth <= 0 || windowHeight <= 0) return vp;

    const float windowAspect = (float)windowWidth / (float)windowHeight;
    if (windowAspect > gameAspect) {
        vp.width = (int)(windowHeight * gameAspect + 0.5f);
        vp.height = windowHeight;
    } else {
        vp.width = windowWidth;
        vp.height = (int)(windowWidth / gameAspect + 0.5f);
    }
    vp.x = (windowWidth - vp.width) / 2;
    vp.y = (windowHeight - vp.height) / 2;
    return vp;
}
} // namespace rainfall::viewport


#endif
