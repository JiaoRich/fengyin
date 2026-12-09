#pragma once
#include "CapturePolicy.h"
#include <cstddef>

namespace fengyin::screen {
// DIB pixels are top-down BGRA. Convert to BT.709 limited-range NV12,
// averaging chroma over each 2x2 block in the already resized image.
inline void compatibilityNv12(const std::uint32_t* bgra, std::uint8_t* output, Size size) {
    const auto width = size.width;
    auto* chroma = output + std::size_t(width) * size.height;
    for (int y = 0; y < size.height; y += 2) {
        for (int x = 0; x < width; x += 2) {
            int sumR = 0, sumG = 0, sumB = 0;
            for (int dy = 0; dy < 2; ++dy) {
                auto offset = std::size_t(y + dy) * width + x;
                for (int dx = 0; dx < 2; ++dx, ++offset) {
                    const auto pixel = bgra[offset];
                    const int r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
                    output[offset] = std::uint8_t(std::clamp(16 + (47*r + 157*g + 16*b + 128)/256, 16, 235));
                    sumR += r;
                    sumG += g;
                    sumB += b;
                }
            }
            const auto offset = std::size_t(y/2) * width + x;
            chroma[offset] = std::uint8_t(std::clamp((131584 - 26*sumR - 86*sumG + 112*sumB)/1024, 16, 240));
            chroma[offset+1] = std::uint8_t(std::clamp((131584 + 112*sumR - 102*sumG - 10*sumB)/1024, 16, 240));
        }
    }
}
}
