#include "image.h"

#include <algorithm>
#include <climits>
#include <cmath>

// Static, so it can't clash with the stb_image rexglue builds in.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_ONLY_TGA
#include "stb/stb_image.h"

namespace rexglue_guide::image {

bool InflateZlib(std::span<const char> input, std::span<char> output) {
  if (input.size() > INT_MAX || output.size() > INT_MAX) return false;
  return stbi_zlib_decode_buffer(output.data(), int(output.size()), input.data(), int(input.size())) ==
         int(output.size());
}

std::vector<uint8_t> Decode(const void* data, size_t size, int* width, int* height) {
  *width = *height = 0;
  if (!data || size == 0 || size > size_t(INT_MAX)) return {};
  int w = 0, h = 0, channels = 0;
  stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(data), int(size), &w, &h, &channels, 4);
  if (!pixels) return {};
  std::vector<uint8_t> rgba(pixels, pixels + size_t(w) * h * 4);
  stbi_image_free(pixels);
  *width = w;
  *height = h;
  return rgba;
}

std::vector<uint8_t> ResizeBox(const uint8_t* rgba, int pitch, int width, int height,
                               int output_width, int output_height) {
  std::vector<uint8_t> out(size_t(output_width) * output_height * 4);
  for (int y = 0; y < output_height; ++y) {
    const int y0 = y * height / output_height;
    const int y1 = std::max(y0 + 1, (y + 1) * height / output_height);
    for (int x = 0; x < output_width; ++x) {
      const int x0 = x * width / output_width;
      const int x1 = std::max(x0 + 1, (x + 1) * width / output_width);
      float rgb[3] = {}, alpha = 0.0f;
      for (int sy = y0; sy < y1; ++sy) {
        for (int sx = x0; sx < x1; ++sx) {
          const uint8_t* p = rgba + size_t(sy) * pitch + sx * 4;
          for (int channel = 0; channel < 3; ++channel) rgb[channel] += p[channel] * float(p[3]);
          alpha += p[3];
        }
      }
      uint8_t* pixel = &out[(size_t(y) * output_width + x) * 4];
      for (int channel = 0; channel < 3; ++channel) {
        pixel[channel] = alpha > 0.0f ? uint8_t(std::lround(rgb[channel] / alpha)) : 0;
      }
      pixel[3] = uint8_t(std::lround(alpha / float((x1 - x0) * (y1 - y0))));
    }
  }
  return out;
}

}  // namespace rexglue_guide::image
