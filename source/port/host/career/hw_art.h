#pragma once
// Nameplates and lobby frames: the art is painted by hw_paint.h at the size it is shown and kept as a texture; what
// moves (glow, flames, rays, the running glint and the sheen) is drawn over and around it.
#include "hw_paint.h"
#include "../guide/guide-source/src/ui.h"
#include <imgui.h>
#include <chrono>
#include <map>
#include <string>

namespace heavy_weapon::art {
using paint::Look;
using paint::LookOf;

inline double Seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline ImU32 Rgb(std::uint32_t c, int alpha = 255) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, alpha); }

// A four-pointed sparkle.
inline void Glint(ImDrawList* d, ImVec2 c, float r, float strength) {
  if (strength <= .02f || r <= 0) return;
  const int a = int(255 * std::min(strength, 1.f));
  const float s = r * std::min(strength, 1.f), n = s * .13f;
  d->AddQuadFilled({c.x, c.y - s}, {c.x + n, c.y}, {c.x, c.y + s}, {c.x - n, c.y}, IM_COL32(255, 255, 255, a));
  d->AddQuadFilled({c.x - s, c.y}, {c.x, c.y - n}, {c.x + s, c.y}, {c.x, c.y + n}, IM_COL32(255, 255, 255, a));
  d->AddCircleFilled(c, r * .16f * strength, IM_COL32(255, 255, 255, a), 8);
}

// The picture for `key`, painted the first time it is asked for.
template <class Paint>
rexglue_guide::ui::ImageRef Picture(const std::string& key, const Paint& make) {
  // Never freed: the window's textures are gone before the program's own objects are.
  static auto& textures = *new rexglue_guide::ui::Textures;
  static auto& made = *new std::map<std::string, rexglue_guide::ui::ImageRef>;
  if (const auto it = made.find(key); it != made.end()) return it->second;
  const paint::Canvas canvas = make();
  const auto bytes = canvas.Bytes();
  const auto image = textures.Rgba(key, bytes.data(), canvas.w, canvas.h);
  if (image) made.emplace(key, image);
  return image;
}

// The background behind a name.
inline void Plate(ImDrawList* d, ImVec2 a, ImVec2 b, std::string_view id, std::uint32_t color, std::uint32_t accent,
                  bool badges = true) {  // off for a name that needs the whole plate
  const int w = int(b.x - a.x + .5f), h = int(b.y - a.y + .5f);
  if (w < 4 || h < 4 || w > 1600 || h > 400) return;
  const auto image = Picture("plate:" + std::string(id) + ':' + std::to_string(w) + 'x' + std::to_string(h) + (badges ? "" : ":bare"),
                             [&] { return paint::PaintPlate(id, color, accent, w, h, badges); });
  if (!image) return;
  rexglue_guide::ui::Image(d, image, a, {a.x + float(w), a.y + float(h)}, IM_COL32_WHITE, 0, {0, 0}, {1, 1});
  const Look look = LookOf(id);
  if (look == Look::kCamo || look == Look::kSteel) return;  // the ones everyone starts with stay still
  // A sheen that crosses now and then, and a sparkle on each badge.
  const double time = Seconds();
  const float sweep = float(std::fmod(time * .45, 2.6));
  if (sweep < 1) {
    const float x = a.x + (b.x - a.x) * sweep, wide = float(h) * .35f, lean = float(h) * .5f;
    d->PushClipRect({a.x + 3, a.y + 2}, {b.x - 3, b.y - 2}, true);
    d->AddQuadFilled({x - wide + lean, a.y}, {x + lean, a.y}, {x - lean, b.y}, {x - wide - lean, b.y},
                     IM_COL32(255, 255, 255, 34));
    d->PopClipRect();
  }
  for (int side = 0; side < (badges && w >= h * 3.5f ? 2 : 0); ++side)
    Glint(d, {side ? b.x - h * .72f : a.x + h * .38f, a.y + h * .24f}, h * .3f,
          std::max(0.f, float(std::sin(time * 1.9 + side * 2.4)) - .7f) * 3.3f);
}

// A border `t` thick just inside a..b.
inline void Frame(ImDrawList* d, ImVec2 a, ImVec2 b, float t, std::string_view id, std::uint32_t color, std::uint32_t accent) {
  const int w = int(b.x - a.x + .5f), h = int(b.y - a.y + .5f);
  if (w < 8 || h < 8 || w > 1600 || h > 1600 || t < 1) return;
  const Look look = LookOf(id);
  const double time = Seconds();
  const auto image = Picture("frame:" + std::string(id) + ':' + std::to_string(w) + 'x' + std::to_string(h) + ':' +
                                 std::to_string(int(t * 4)),
                             [&] { return paint::PaintFrame(id, color, accent, w, h, t); });
  if (!image) return;
  // Around the border first, so it covers the roots: what tells the top ranks apart across the lobby.
  if (look == Look::kSunburst || look == Look::kZigzag || look == Look::kLaurel || look == Look::kDiamond) {
    const float pulse = .65f + .35f * float(std::sin(time * 2.1));
    for (int ring = 4; ring >= 1; --ring) {
      const float g = t * .13f * ring;
      d->AddRect({a.x - g, a.y - g}, {b.x + g, b.y + g}, Rgb(accent, int((100 - ring * 20) * pulse)), t * .5f + g, 0, t * .16f);
    }
  }
  if (look == Look::kFlames || look == Look::kSunburst) {
    const auto tongues = [&](ImVec2 from, ImVec2 to, ImVec2 out, int first) {
      const float length = std::abs(to.x - from.x) + std::abs(to.y - from.y);
      const int count = std::max(1, int(length / (t * 1.1f)));
      for (int i = 0; i < count; ++i) {
        const float u = (i + .5f) / count, half = length / count * .5f;
        const ImVec2 along{(to.x - from.x) / length, (to.y - from.y) / length};
        const ImVec2 c{from.x + (to.x - from.x) * u, from.y + (to.y - from.y) * u};
        const float flick = float(std::sin(time * (look == Look::kFlames ? 6 : 2) + (first + i) * 1.7));
        const float reach = t * (.45f + .22f * flick);
        const ImVec2 l{c.x - along.x * half, c.y - along.y * half}, r{c.x + along.x * half, c.y + along.y * half};
        const float lean = look == Look::kFlames ? flick * half * .5f : 0;
        d->AddTriangleFilled(l, {c.x + out.x * reach + along.x * lean, c.y + out.y * reach + along.y * lean}, r,
                             look == Look::kFlames ? IM_COL32(236, 84, 28, 235) : Rgb(accent, 220));
        if (look == Look::kFlames)
          d->AddTriangleFilled(l, {c.x + out.x * reach * .55f, c.y + out.y * reach * .55f}, r, IM_COL32(255, 196, 60, 245));
      }
      return first + count;
    };
    const float in = t * .25f;
    int i = tongues({a.x + t, a.y + in}, {b.x - t, a.y + in}, {0, -1}, 0);
    i = tongues({b.x - in, a.y + t}, {b.x - in, b.y - t}, {1, 0}, i);
    i = tongues({b.x - t, b.y - in}, {a.x + t, b.y - in}, {0, 1}, i);
    tongues({a.x + in, b.y - t}, {a.x + in, a.y + t}, {-1, 0}, i);
  }
  rexglue_guide::ui::Image(d, image, a, {a.x + float(w), a.y + float(h)}, IM_COL32_WHITE, 0, {0, 0}, {1, 1});
  if (look == Look::kSteel) return;
  // A glint running round the band.
  const float lap = float(std::fmod(time * .16, 1.0)) * 4, part = lap - int(lap), m = t * .75f;
  const ImVec2 corner[]{{a.x + m, a.y + m}, {b.x - m, a.y + m}, {b.x - m, b.y - m}, {a.x + m, b.y - m}};
  const ImVec2 p = corner[int(lap) % 4], q = corner[(int(lap) + 1) % 4];
  Glint(d, {p.x + (q.x - p.x) * part, p.y + (q.y - p.y) * part}, t, 1.f);
  if (look == Look::kDiamond || look == Look::kWinter || look == Look::kFireworks || look == Look::kNewYear)
    for (int i = 0; i < 4; ++i)
      Glint(d, corner[i], t * 1.1f, std::max(0.f, float(std::sin(time * 2 + i * 1.6)) - .5f) * 2.f);
}
}  // namespace heavy_weapon::art
