#pragma once
// Nameplates and lobby frames, drawn as shapes so they stay sharp at any resolution. Each has its own pattern.
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace heavy_weapon::art {
inline ImU32 Rgb(std::uint32_t c, int alpha = 255) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, alpha); }
inline std::uint32_t Shade(std::uint32_t c, float by) {
  const auto part = [&](int shift) {
    return std::uint32_t(std::clamp(float(c >> shift & 255) * by, 0.f, 255.f)) << shift;
  };
  return part(16) | part(8) | part(0);
}
inline double Seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

enum class Look {
  kSteel, kFounder, kStreak, kWeekend, kHoliday, kNewYear, kValentine, kClover, kFireworks, kNight,
  kChevrons, kHex, kWaves, kCircuit, kLattice, kScales, kFlames, kSunburst, kZigzag, kLaurel, kDiamond,
  kSpring, kSummer, kFall, kWinter, kCamo
};
inline Look LookOf(std::string_view id) {
  const auto name = id.substr(id.find('.') + 1);
  struct Row { std::string_view name; Look look; };
  static constexpr Row kRows[]{
      {"standard", Look::kSteel},       {"recruit", Look::kCamo},        {"founder", Look::kFounder},
      {"streak", Look::kStreak},        {"weekend", Look::kWeekend},     {"holiday", Look::kHoliday},
      {"newyear", Look::kNewYear},      {"valentine", Look::kValentine}, {"spring", Look::kSpring},
      {"fourth", Look::kFireworks},     {"halloween", Look::kNight},     {"summer", Look::kSummer},
      {"fall", Look::kFall},            {"winter", Look::kWinter},       {"master", Look::kDiamond},
      {"prestige1", Look::kChevrons},   {"prestige2", Look::kHex},       {"prestige3", Look::kWaves},
      {"prestige4", Look::kCircuit},    {"prestige5", Look::kLattice},   {"prestige6", Look::kScales},
      {"prestige7", Look::kFlames},     {"prestige8", Look::kSunburst},  {"prestige9", Look::kZigzag},
      {"prestige10", Look::kLaurel}};
  // The plate for March is the lucky one; the frame of that name is for the spring challenge.
  if (id == "plate.spring") return Look::kClover;
  for (const auto& row : kRows)
    if (row.name == name) return row.look;
  return Look::kSteel;
}

// A five-or-more pointed star, filled.
inline void Star(ImDrawList* d, ImVec2 c, float r, ImU32 color, int points = 5, float inner = .45f, float turn = -1.5708f) {
  for (int i = 0; i < points; ++i) {
    const float a = turn + 6.28318f * i / points, b = 3.14159f / points;
    const ImVec2 tip{c.x + std::cos(a) * r, c.y + std::sin(a) * r};
    const ImVec2 left{c.x + std::cos(a - b) * r * inner, c.y + std::sin(a - b) * r * inner};
    const ImVec2 right{c.x + std::cos(a + b) * r * inner, c.y + std::sin(a + b) * r * inner};
    d->AddTriangleFilled(c, left, tip, color);
    d->AddTriangleFilled(c, tip, right, color);
  }
}
inline void Glint(ImDrawList* d, ImVec2 c, float r, float strength) {
  if (strength <= 0 || r <= 0) return;
  const int a = int(255 * std::min(strength, 1.f));
  Star(d, c, r * strength, IM_COL32(255, 255, 255, a), 4, .14f);
  d->AddCircleFilled(c, r * .16f * strength, IM_COL32(255, 255, 255, a));
}
// A cut diamond seen from the front: a flat table, three crown facets and the facets down to its point. `w` wide.
inline void Gem(ImDrawList* d, ImVec2 c, float w, float shine = 0) {
  const float h = w * .82f, top = c.y - h * .46f, girdle = c.y - h * .1f, tip = c.y + h * .54f;
  const float l = c.x - w / 2, r = c.x + w / 2;
  const ImVec2 t1{c.x - w * .27f, top}, t2{c.x + w * .27f, top};
  const ImVec2 g0{l, girdle}, g1{c.x - w * .22f, girdle}, g2{c.x + w * .22f, girdle}, g3{r, girdle}, p{c.x, tip};
  const ImVec2 mid{c.x, top + (girdle - top) * .15f};
  const auto tri = [&](ImVec2 a, ImVec2 b, ImVec2 e, ImU32 color) { d->AddTriangleFilled(a, b, e, color); };
  // Crown, left to right: each facet catches the light differently.
  tri(g0, t1, g1, IM_COL32(150, 214, 244, 255));
  tri(t1, mid, g1, IM_COL32(238, 253, 255, 255));
  tri(g1, mid, g2, IM_COL32(176, 232, 252, 255));
  tri(mid, t2, g2, IM_COL32(112, 188, 232, 255));
  tri(t1, t2, mid, IM_COL32(255, 255, 255, 255));
  tri(t2, g3, g2, IM_COL32(204, 240, 255, 255));
  // Pavilion.
  tri(g0, g1, p, IM_COL32(72, 146, 208, 255));
  tri(g1, g2, p, IM_COL32(214, 246, 255, 255));
  tri({c.x, girdle}, g2, p, IM_COL32(132, 204, 244, 255));
  tri(g2, g3, p, IM_COL32(48, 104, 170, 255));
  tri({c.x - w * .09f, girdle}, {c.x + w * .02f, girdle}, {c.x - w * .03f, girdle + h * .3f}, IM_COL32(255, 255, 255, 190));
  const float line = std::max(1.f, w * .025f);
  const ImVec2 outline[]{t1, t2, g3, p, g0};
  d->AddPolyline(outline, 5, IM_COL32(235, 252, 255, 255), ImDrawFlags_Closed, line);
  d->AddLine(g0, g3, IM_COL32(255, 255, 255, 170), line);
  Glint(d, {c.x - w * .24f, top + h * .08f}, w * .42f, shine);
}

// Circles here take few segments: the renderer's indices are 16-bit, so everything in one draw list must stay under
// 65536 vertices, with four frames on screen at once.
// One piece of a pattern, about `r` across, at `c`. `i` counts the pieces, `along` is the way the row runs.
inline void Motif(ImDrawList* d, Look look, ImVec2 c, float r, int i, ImVec2 along, ImU32 main, ImU32 light) {
  const ImVec2 across{-along.y, along.x};
  const auto at = [&](float u, float v) {
    return ImVec2{c.x + along.x * u * r + across.x * v * r, c.y + along.y * u * r + across.y * v * r};
  };
  const float line = std::max(1.f, r * .22f);
  const float wink = std::max(0.f, float(std::sin(Seconds() * 2.2 + i * 1.7)) - .55f) * 2.2f;
  switch (look) {
    case Look::kSteel:  // rivets
      d->AddCircleFilled(c, r * .52f, main, 10);
      d->AddCircleFilled(at(-.12f, -.12f), r * .24f, light, 8);
      d->AddCircle(c, r * .52f, IM_COL32(0, 0, 0, 150), 10, line * .6f);
      break;
    case Look::kCamo: {  // woodland blotches
      static constexpr std::uint32_t kGreens[]{0x55663A, 0x2C3520, 0x7A6A44, 0x3E4A2A};
      d->AddEllipseFilled(at(0, (i % 3 - 1) * .5f), {r * 1.25f, r * .7f}, Rgb(kGreens[i % 4]), i * .9f);
      d->AddEllipseFilled(at(.7f, -(i % 3 - 1) * .4f), {r * .7f, r * .45f}, Rgb(kGreens[(i + 2) % 4]), i * 2.1f);
      break;
    }
    case Look::kFounder:  // twisted rope
      d->AddLine(at(-.9f, .8f), at(.9f, -.8f), main, r * .7f);
      d->AddLine(at(-.7f, .9f), at(1.1f, -.7f), light, r * .22f);
      break;
    case Look::kStreak:  // tank tracks
      d->AddQuadFilled(at(-.7f, -.85f), at(.5f, -.85f), at(.5f, .85f), at(-.7f, .85f), main);
      d->AddLine(at(-.7f, -.25f), at(.5f, -.25f), light, line);
      d->AddLine(at(-.7f, .35f), at(.5f, .35f), light, line);
      break;
    case Look::kWeekend:  // the chequered flag
      for (int cell = 0; cell < 4; ++cell) {
        const float u = cell & 1 ? 0.f : -.85f, v = cell & 2 ? 0.f : -.85f;
        d->AddQuadFilled(at(u, v), at(u + .85f, v), at(u + .85f, v + .85f), at(u, v + .85f),
                         (cell == 0 || cell == 3) ? light : Rgb(0x14081F));
      }
      break;
    case Look::kHoliday:  // candy cane
      d->AddQuadFilled(at(-1.0f, .85f), at(-.2f, -.85f), at(.7f, -.85f), at(-.1f, .85f),
                       i & 1 ? IM_COL32(214, 37, 43, 255) : IM_COL32(248, 248, 248, 255));
      break;
    case Look::kNewYear:  // confetti
      d->AddQuadFilled(at(-.3f, -.6f + (i % 3) * .4f), at(.3f, -.4f), at(.1f, .3f), at(-.5f, .1f),
                       i % 3 == 0 ? main : i % 3 == 1 ? light : IM_COL32(120, 200, 255, 255));
      Glint(d, at(.4f, i & 1 ? -.4f : .4f), r * .9f, wink);
      break;
    case Look::kValentine: {  // hearts
      const ImU32 heart = i & 1 ? light : main;
      d->AddCircleFilled(at(-.3f, -.18f), r * .36f, heart);
      d->AddCircleFilled(at(.3f, -.18f), r * .36f, heart);
      d->AddTriangleFilled(at(-.65f, -.06f), at(.65f, -.06f), at(0, .72f), heart);
      break;
    }
    case Look::kClover:
      for (int leaf = 0; leaf < 4; ++leaf) {
        const float a = leaf * 1.5708f + .7854f;
        d->AddCircleFilled({c.x + std::cos(a) * r * .38f, c.y + std::sin(a) * r * .38f}, r * .36f, i & 1 ? light : main);
      }
      d->AddCircleFilled(c, r * .14f, IM_COL32(20, 60, 30, 255));
      break;
    case Look::kFireworks:
      for (int ray = 0; ray < 8; ++ray) {
        const float a = ray * .7854f + i;
        const ImU32 color = i % 3 == 0 ? IM_COL32(255, 110, 110, 255) : i % 3 == 1 ? IM_COL32(255, 255, 255, 255)
                                                                                   : IM_COL32(120, 160, 255, 255);
        d->AddLine({c.x + std::cos(a) * r * .28f, c.y + std::sin(a) * r * .28f},
                   {c.x + std::cos(a) * r * .9f, c.y + std::sin(a) * r * .9f}, color, line * .8f);
      }
      break;
    case Look::kNight:  // bats and a pumpkin now and then
      if (i % 3 == 2) {
        d->AddEllipseFilled(c, {r * .7f, r * .55f}, IM_COL32(255, 140, 26, 255));
        d->AddTriangleFilled(at(-.3f, -.2f), at(-.05f, -.2f), at(-.18f, .05f), IM_COL32(40, 10, 0, 255));
        d->AddTriangleFilled(at(.3f, -.2f), at(.05f, -.2f), at(.18f, .05f), IM_COL32(40, 10, 0, 255));
      } else {
        d->AddTriangleFilled(at(0, .1f), at(-1.0f, -.45f), at(-.55f, .3f), main);
        d->AddTriangleFilled(at(0, .1f), at(1.0f, -.45f), at(.55f, .3f), main);
        d->AddCircleFilled(at(0, .05f), r * .26f, main);
      }
      break;
    case Look::kChevrons:
      d->AddLine(at(-.5f, -.8f), at(.35f, 0), i & 1 ? light : main, line * 1.5f);
      d->AddLine(at(.35f, 0), at(-.5f, .8f), i & 1 ? light : main, line * 1.5f);
      break;
    case Look::kHex: {
      const ImVec2 o = at(0, i & 1 ? .32f : -.32f);
      d->AddNgonFilled(o, r * .62f, i & 1 ? main : Rgb(0x1B3A1E), 6);
      d->AddNgon(o, r * .68f, light, 6, line * .7f);
      break;
    }
    case Look::kWaves:
      for (int row = -1; row <= 1; row += 2)
        d->AddBezierCubic(at(-1.1f, row * .35f), at(-.5f, row * .35f - .75f), at(.5f, row * .35f + .75f),
                          at(1.1f, row * .35f), row < 0 ? light : main, line);
      break;
    case Look::kCircuit:
      d->AddLine(at(-1.1f, 0), at(-.3f, 0), main, line);
      d->AddLine(at(-.3f, 0), at(.2f, i & 1 ? -.65f : .65f), main, line);
      d->AddLine(at(.2f, i & 1 ? -.65f : .65f), at(1.1f, i & 1 ? -.65f : .65f), main, line);
      d->AddCircleFilled(at(.45f, i & 1 ? -.65f : .65f), r * .24f, light);
      d->AddCircleFilled(at(-.3f, 0), r * .18f, light);
      break;
    case Look::kLattice:
      d->AddQuadFilled(at(0, -.85f), at(.7f, 0), at(0, .85f), at(-.7f, 0), main);
      d->AddQuadFilled(at(0, -.42f), at(.34f, 0), at(0, .42f), at(-.34f, 0), light);
      break;
    case Look::kScales:
      for (int row = -1; row <= 1; ++row) {
        const ImVec2 o = at(row & 1 ? .6f : 0, row * .55f);
        d->AddCircleFilled(o, r * .55f, row & 1 ? main : Rgb(0x5A1A42), 10);
        d->AddCircle(o, r * .55f, light, 10, line * .6f);
      }
      break;
    case Look::kFlames: {
      const float lick = .25f * float(std::sin(Seconds() * 5 + i * 2.3));
      d->AddTriangleFilled(at(-.75f, .85f), at(.75f, .85f), at(lick, -1.05f), IM_COL32(214, 52, 24, 255));
      d->AddTriangleFilled(at(-.45f, .85f), at(.45f, .85f), at(lick * .6f, -.45f), IM_COL32(255, 136, 30, 255));
      d->AddTriangleFilled(at(-.22f, .85f), at(.22f, .85f), at(lick * .3f, .1f), IM_COL32(255, 226, 120, 255));
      break;
    }
    case Look::kSunburst:
      Star(d, c, r * 1.05f, main, 8, .5f, float(Seconds() * .4) + i);
      d->AddCircleFilled(c, r * .34f, light, 8);
      break;
    case Look::kZigzag:
      for (int row = -1; row <= 1; row += 2) {
        d->AddLine(at(-1.0f, row * .35f + .35f), at(0, row * .35f - .35f), row < 0 ? light : main, line);
        d->AddLine(at(0, row * .35f - .35f), at(1.0f, row * .35f + .35f), row < 0 ? light : main, line);
      }
      break;
    case Look::kLaurel:
      if (i % 4 == 0) {
        Star(d, c, r * .95f, light);
        Glint(d, c, r * 1.2f, wink);
      } else {
        for (int side = -1; side <= 1; side += 2) {
          const float a = std::atan2(along.y, along.x) + side * .62f;
          d->AddEllipseFilled(at(0, side * .38f), {r * .72f, r * .26f}, side < 0 ? light : main, a);
        }
      }
      break;
    case Look::kDiamond:
      Gem(d, c, r * 1.9f, wink);
      break;
    case Look::kSpring:  // a flowering vine
      d->AddBezierCubic(at(-1.1f, 0), at(-.4f, i & 1 ? .8f : -.8f), at(.4f, i & 1 ? .8f : -.8f), at(1.1f, 0),
                        IM_COL32(58, 140, 70, 255), line);
      for (int petal = 0; petal < 5; ++petal) {
        const float a = petal * 1.2566f;
        d->AddCircleFilled({c.x + std::cos(a) * r * .34f, c.y + std::sin(a) * r * .34f}, r * .27f,
                           i & 1 ? IM_COL32(255, 176, 208, 255) : IM_COL32(250, 250, 255, 255));
      }
      d->AddCircleFilled(c, r * .2f, IM_COL32(255, 214, 66, 255));
      break;
    case Look::kSummer:  // suns over dunes
      d->AddTriangleFilled(at(-1.1f, .85f), at(1.1f, .85f), at(-.2f, -.05f), IM_COL32(196, 140, 68, 255));
      if (i & 1) {
        Star(d, at(.15f, -.35f), r * .72f, IM_COL32(255, 196, 40, 255), 10, .55f, float(Seconds() * .5));
        d->AddCircleFilled(at(.15f, -.35f), r * .3f, IM_COL32(255, 240, 160, 255));
      }
      break;
    case Look::kFall: {  // leaves
      const ImU32 leaf = i % 3 == 0 ? IM_COL32(204, 82, 28, 255) : i % 3 == 1 ? IM_COL32(230, 160, 40, 255)
                                                                              : IM_COL32(150, 48, 28, 255);
      Star(d, c, r * .95f, leaf, 5, .42f, -1.5708f + (i % 5 - 2) * .5f);
      d->AddLine(c, at((i & 1) ? .35f : -.35f, .9f), IM_COL32(96, 52, 20, 255), line * .8f);
      break;
    }
    case Look::kWinter:  // snowflakes
      for (int arm = 0; arm < 6; ++arm) {
        const float a = arm * 1.0472f + i * .4f, ca = std::cos(a), sa = std::sin(a);
        const ImVec2 end{c.x + ca * r * .95f, c.y + sa * r * .95f}, mid{c.x + ca * r * .55f, c.y + sa * r * .55f};
        d->AddLine(c, end, IM_COL32(236, 248, 255, 255), line * .7f);
        d->AddLine(mid, {mid.x + std::cos(a + .8f) * r * .3f, mid.y + std::sin(a + .8f) * r * .3f},
                   IM_COL32(236, 248, 255, 255), line * .5f);
        d->AddLine(mid, {mid.x + std::cos(a - .8f) * r * .3f, mid.y + std::sin(a - .8f) * r * .3f},
                   IM_COL32(236, 248, 255, 255), line * .5f);
      }
      Glint(d, c, r, wink);
      break;
  }
}

// The background behind a name: its colour shaded top to bottom, its pattern, and a darker middle for the letters.
inline void Plate(ImDrawList* d, ImVec2 a, ImVec2 b, std::string_view id, std::uint32_t color, std::uint32_t accent) {
  const Look look = LookOf(id);
  const float w = b.x - a.x, h = b.y - a.y, round = h * .22f;
  d->AddRectFilled(a, b, Rgb(color), round);
  d->PushClipRect(a, b, true);
  d->AddRectFilledMultiColor({a.x + round * .4f, a.y + 1}, {b.x - round * .4f, b.y - 1}, Rgb(Shade(color, 1.6f)),
                             Rgb(Shade(color, 1.1f)), Rgb(Shade(color, .45f)), Rgb(Shade(color, .8f)));
  if (look == Look::kDiamond) {
    // Ice-blue rays behind two clusters of cut stones, with light moving across them.
    for (int i = 0; i < 16; ++i) {
      const float x = a.x + w * (i + .5f) / 16;
      d->AddLine({x - h * .5f, b.y}, {x + h * .5f, a.y}, IM_COL32(170, 232, 255, i & 1 ? 40 : 85), h * .09f);
    }
    struct Stone { float x, y, size; };
    static constexpr Stone kStones[]{{.035f, .34f, .30f}, {.075f, .74f, .46f}, {.205f, .66f, .34f}, {.135f, .32f, .62f},
                                     {.965f, .34f, .30f}, {.925f, .74f, .46f}, {.795f, .66f, .34f}, {.865f, .32f, .62f}};
    for (int i = 0; i < 8; ++i) {
      const auto& s = kStones[i];
      const float phase = float(std::fmod(Seconds() * .55 + i * .37, 2.0));
      Gem(d, {a.x + w * s.x, a.y + h * s.y}, h * s.size, phase < 1 ? float(std::sin(phase * 3.14159f)) * .9f : 0);
    }
    for (int i = 0; i < 14; ++i) {
      const float wink = std::max(0.f, float(std::sin(Seconds() * 2.6 + i * 2.4)) - .7f) * 3.3f;
      Glint(d, {a.x + w * float(std::fmod(i * .137, 1.0)), a.y + h * float(std::fmod(i * .391 + .1, .9))}, h * .2f, wink);
    }
  } else {
    const float r = h * .3f;
    const int count = std::max(4, int(w / (r * 2.3f)));
    for (int i = 0; i < count; ++i)
      Motif(d, look, {a.x + w * (i + .5f) / count, a.y + h * .5f}, r, i, {1, 0}, Rgb(accent, 170), Rgb(Shade(accent, 1.25f), 190));
  }
  // The letters stay readable over any pattern.
  const float soft = w * .12f, l = a.x + w * .2f, rr = b.x - w * .2f;
  const ImU32 shade = IM_COL32(0, 0, 0, 150), none = IM_COL32(0, 0, 0, 0);
  d->AddRectFilledMultiColor({l, a.y}, {l + soft, b.y}, none, shade, shade, none);
  d->AddRectFilled({l + soft, a.y}, {rr - soft, b.y}, shade);
  d->AddRectFilledMultiColor({rr - soft, a.y}, {rr, b.y}, shade, none, none, shade);
  d->PopClipRect();
  d->AddRect(a, b, Rgb(accent), round, 0, std::max(1.f, h * .07f));
}

// A patterned border `t` thick just inside a..b.
inline void Frame(ImDrawList* d, ImVec2 a, ImVec2 b, float t, std::string_view id, std::uint32_t color, std::uint32_t accent) {
  const Look look = LookOf(id);
  const std::uint32_t band = look == Look::kDiamond ? 0x1C4258 : color;
  d->AddRectFilled(a, {b.x, a.y + t}, Rgb(Shade(band, .75f)));
  d->AddRectFilled({a.x, b.y - t}, b, Rgb(Shade(band, .75f)));
  d->AddRectFilled({a.x, a.y + t}, {a.x + t, b.y - t}, Rgb(Shade(band, .75f)));
  d->AddRectFilled({b.x - t, a.y + t}, {b.x, b.y - t}, Rgb(Shade(band, .75f)));
  const float line = std::max(1.f, t * .13f);
  d->AddRect(a, b, Rgb(accent), t * .35f, 0, line);
  d->AddRect({a.x + t, a.y + t}, {b.x - t, b.y - t}, Rgb(accent), t * .2f, 0, line);
  // The motif walks the four sides, leaving the corners for a larger one.
  const float r = t * .52f;
  const auto side = [&](ImVec2 from, ImVec2 to, int first) {
    const float dx = to.x - from.x, dy = to.y - from.y, length = std::sqrt(dx * dx + dy * dy);
    const float spacing = look == Look::kDiamond ? t * 1.55f : t * 1.2f;
    const int count = std::max(1, int((length - t) / spacing));
    const ImVec2 along{dx / length, dy / length};
    for (int i = 0; i < count; ++i) {
      const float at = t * .5f + (length - t) * (i + .5f) / count;
      Motif(d, look, {from.x + along.x * at, from.y + along.y * at}, r, first + i, along, Rgb(accent), Rgb(Shade(accent, 1.3f)));
    }
    return first + count;
  };
  const float m = t * .5f;
  int i = side({a.x + m, a.y + m}, {b.x - m, a.y + m}, 0);
  i = side({b.x - m, a.y + m}, {b.x - m, b.y - m}, i);
  i = side({b.x - m, b.y - m}, {a.x + m, b.y - m}, i);
  side({a.x + m, b.y - m}, {a.x + m, a.y + m}, i);
  const ImVec2 corners[]{{a.x + m, a.y + m}, {b.x - m, a.y + m}, {b.x - m, b.y - m}, {a.x + m, b.y - m}};
  for (int c = 0; c < 4; ++c) {
    if (look == Look::kDiamond) {
      Gem(d, corners[c], t * 2.0f, std::max(0.f, float(std::sin(Seconds() * 2 + c * 1.6))));
    } else {
      d->AddCircleFilled(corners[c], t * .78f, Rgb(Shade(color, .9f)));
      d->AddCircle(corners[c], t * .78f, Rgb(accent), 0, line * 1.4f);
      Motif(d, look == Look::kWeekend || look == Look::kHoliday || look == Look::kFounder ? Look::kSteel : look, corners[c],
            t * .55f, c * 4, {1, 0}, Rgb(accent), Rgb(Shade(accent, 1.3f)));
    }
  }
}
}  // namespace heavy_weapon::art
