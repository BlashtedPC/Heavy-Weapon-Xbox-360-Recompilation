#pragma once

#include <cstdint>
#include <string_view>

namespace rexglue_guide::deck_glyphs {

// SDL (and the Linux hid-steam driver) identify the built-in LCD/OLED pad as
// Valve 28de:1205. SDL may return that original identity through Steam Input.
// Steam's 28de:11ff wrapper alone identifies no physical controller.
constexpr bool IsDeck(uint16_t vendor, uint16_t product, std::string_view name,
                      std::string_view path = {}, std::string_view opt_in_path = {}) {
  if (vendor != 0x28de) return false;
  if (product == 0x1205) return true;
  if (product != 0x11ff) return false;
  return name == "Steam Deck Controller" || name == "Valve Software Steam Deck Controller" ||
         (!path.empty() && !opt_in_path.empty() && path == opt_in_path);
}

// South, east, west, north, right bumper, and Menu. Menu is not the
// Steam/system or Quick Access button and must not use their markings.
constexpr std::string_view Icon(unsigned position) {
  constexpr std::string_view icons[] = {
      "steamdeck_button_a", "steamdeck_button_b", "steamdeck_button_x",
      "steamdeck_button_y", "steamdeck_button_r1", "steamdeck_button_options"};
  return position < 6 ? icons[position] : std::string_view{};
}

constexpr std::string_view FaceIcon(char button) {
  switch (button) {
    case 'A': return Icon(0);
    case 'B': return Icon(1);
    case 'X': return Icon(2);
    case 'Y': return Icon(3);
    default: return {};
  }
}

}  // namespace rexglue_guide::deck_glyphs
