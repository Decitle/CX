#pragma once

#include <algorithm>

namespace cx {

// World-space rectangle that fully covers a camera viewport. The small overlap
// prevents one-pixel gaps caused by fractional camera positions and rasterization.
struct WorldViewportBounds {
    float left{0.0F};
    float top{0.0F};
    float width{0.0F};
    float height{0.0F};
};

[[nodiscard]] inline WorldViewportBounds makeWorldViewportBounds(
    float centerX,
    float centerY,
    float width,
    float height,
    float edgeOverlap = 1.0F) noexcept {
    const float overlap = std::max(0.0F, edgeOverlap);
    return {
        centerX - width * 0.5F - overlap,
        centerY - height * 0.5F - overlap,
        width + overlap * 2.0F,
        height + overlap * 2.0F
    };
}

} // namespace cx
