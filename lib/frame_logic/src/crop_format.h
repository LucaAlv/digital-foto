#pragma once
#include <cstddef>

namespace crop_format {
constexpr int kWidth = 800;
constexpr int kHeight = 480;
constexpr std::size_t kBytes = kWidth * kHeight / 2;  // 4 bits per pixel
}
