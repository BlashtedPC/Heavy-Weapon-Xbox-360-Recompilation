#pragma once
// Pictures to RGBA: PNG, JPEG, BMP, GIF (first frame) and TGA. The Guide's own
// decoder, as rexglue's reads only PNG.

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace rexglue_guide::image {

// RGBA pixels, or empty (with *width and *height 0) if it can't be read.
std::vector<uint8_t> Decode(const void* data, size_t size, int* width, int* height);

bool InflateZlib(std::span<const char> input, std::span<char> output);

// Resample a cropped RGBA region with alpha-weighted box filtering.
std::vector<uint8_t> ResizeBox(const uint8_t* rgba, int pitch, int width, int height,
                               int output_width, int output_height);

}  // namespace rexglue_guide::image
