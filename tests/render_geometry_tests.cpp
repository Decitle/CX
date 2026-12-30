#include "cx/render_geometry.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void expectNear(float actual, float expected, const std::string& message) {
    if (std::abs(actual - expected) > 0.0001F) {
        throw std::runtime_error(message);
    }
}

void testCenteredViewportIncludesSmallOverlap() {
    const auto bounds = cx::makeWorldViewportBounds(100.0F, 50.0F, 80.0F, 40.0F);
    expectNear(bounds.left, 59.0F, "left bound should include one-world-unit overlap");
    expectNear(bounds.top, 29.0F, "top bound should include one-world-unit overlap");
    expectNear(bounds.width, 82.0F, "width should include overlap on both sides");
    expectNear(bounds.height, 42.0F, "height should include overlap on both sides");
}

void testPositiveShakeMovesOverlayWithCamera() {
    const auto bounds = cx::makeWorldViewportBounds(106.0F, 53.0F, 80.0F, 40.0F);
    expectNear(bounds.left + bounds.width * 0.5F, 106.0F,
               "positive camera shake must move the overlay center in X");
    expectNear(bounds.top + bounds.height * 0.5F, 53.0F,
               "positive camera shake must move the overlay center in Y");
}

void testNegativeShakeMovesOverlayWithCamera() {
    const auto bounds = cx::makeWorldViewportBounds(94.0F, 47.0F, 80.0F, 40.0F);
    expectNear(bounds.left + bounds.width * 0.5F, 94.0F,
               "negative camera shake must move the overlay center in X");
    expectNear(bounds.top + bounds.height * 0.5F, 47.0F,
               "negative camera shake must move the overlay center in Y");
}

void testNegativeOverlapIsClampedToZero() {
    const auto bounds = cx::makeWorldViewportBounds(10.0F, 20.0F, 80.0F, 40.0F, -4.0F);
    expectNear(bounds.left, -30.0F, "negative overlap must not shrink the left edge");
    expectNear(bounds.top, 0.0F, "negative overlap must not shrink the top edge");
    expectNear(bounds.width, 80.0F, "negative overlap must not shrink the width");
    expectNear(bounds.height, 40.0F, "negative overlap must not shrink the height");
}

} // namespace

int main() {
    try {
        testCenteredViewportIncludesSmallOverlap();
        testPositiveShakeMovesOverlayWithCamera();
        testNegativeShakeMovesOverlayWithCamera();
        testNegativeOverlapIsClampedToZero();
        std::cout << "CX_RENDER_GEOMETRY_TESTS_OK\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Render geometry test failure: " << error.what() << '\n';
        return 1;
    }
}
