#pragma once
// Original nameplate and lobby-frame art, painted on the CPU at the size it is shown: every piece is a shape with a
// bevel, lit from the upper left, so it stays sharp at any resolution and needs no image files. No ImGui here, so the
// preview tool can paint the same pictures.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace heavy_weapon::paint {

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

struct Color { float r, g, b; };
inline Color Hex(std::uint32_t c) { return {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f}; }
inline Color Mul(Color c, float k) { return {c.r * k, c.g * k, c.b * k}; }
inline Color Mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
struct Pt { float x, y; };

struct Canvas {
  int w, h;
  std::vector<float> px;  // premultiplied RGBA
  Canvas(int width, int height) : w(width), h(height), px(std::size_t(width) * height * 4, 0.f) {}
  void Blend(int x, int y, Color c, float a) {
    if (a <= 0) return;
    a = std::min(a, 1.f);
    float* p = &px[(std::size_t(y) * w + x) * 4];
    p[0] = c.r * a + p[0] * (1 - a);
    p[1] = c.g * a + p[1] * (1 - a);
    p[2] = c.b * a + p[2] * (1 - a);
    p[3] = a + p[3] * (1 - a);
  }
  std::vector<std::uint8_t> Bytes() const {
    std::vector<std::uint8_t> out(px.size());
    for (std::size_t i = 0; i < px.size(); i += 4) {
      const float a = px[i + 3];
      for (int k = 0; k < 3; ++k) out[i + k] = std::uint8_t(std::clamp(a > 0 ? px[i + k] / a : 0.f, 0.f, 1.f) * 255 + .5f);
      out[i + 3] = std::uint8_t(std::clamp(a, 0.f, 1.f) * 255 + .5f);
    }
    return out;
  }
};

inline float Noise(int x, int y) {
  std::uint32_t n = std::uint32_t(x) * 374761393u + std::uint32_t(y) * 668265263u;
  n = (n ^ (n >> 13)) * 1274126177u;
  return float((n ^ (n >> 16)) & 1023) / 1023.f;
}
inline float Smooth(float x, float y) {
  const int ix = int(std::floor(x)), iy = int(std::floor(y));
  const float fx = x - ix, fy = y - iy, sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
  const float a = Noise(ix, iy) + (Noise(ix + 1, iy) - Noise(ix, iy)) * sx;
  const float b = Noise(ix, iy + 1) + (Noise(ix + 1, iy + 1) - Noise(ix, iy + 1)) * sx;
  return a + (b - a) * sy;
}

// Signed distances, negative inside.
inline float Disc(Pt p, Pt c, float r) { return std::hypot(p.x - c.x, p.y - c.y) - r; }
inline float Box(Pt p, Pt lo, Pt hi, float round) {
  const float cx = (lo.x + hi.x) / 2, cy = (lo.y + hi.y) / 2;
  const float dx = std::abs(p.x - cx) - (hi.x - lo.x) / 2 + round, dy = std::abs(p.y - cy) - (hi.y - lo.y) / 2 + round;
  return std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) + std::min(std::max(dx, dy), 0.f) - round;
}
inline float Segment(Pt p, Pt a, Pt b) {
  const float vx = b.x - a.x, vy = b.y - a.y, wx = p.x - a.x, wy = p.y - a.y;
  const float t = std::clamp((wx * vx + wy * vy) / std::max(1e-6f, vx * vx + vy * vy), 0.f, 1.f);
  return std::hypot(wx - vx * t, wy - vy * t);
}
inline float Polygon(Pt p, const std::vector<Pt>& v) {
  float best = 1e12f;
  bool inside = false;
  for (std::size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
    best = std::min(best, Segment(p, v[j], v[i]));
    if ((v[i].y > p.y) != (v[j].y > p.y) && p.x < (v[j].x - v[i].x) * (p.y - v[i].y) / (v[j].y - v[i].y) + v[i].x)
      inside = !inside;
  }
  return inside ? -best : best;
}

struct Material {
  Color base;
  float bevel = 0;   // pixels over which the edge rounds up
  float gloss = .5f; // strength of the highlight
  float grain = 0;   // speckle
  float alpha = 1;
  float shadow = 0;  // darkness of the drop shadow
};

// Fills the shape whose signed distance is `sdf`, inside lo..hi.
template <class Sdf>
void Shape(Canvas& cv, Pt lo, Pt hi, const Sdf& sdf, const Material& m) {
  const float drop = m.shadow > 0 ? std::max(2.f, m.bevel * 1.3f) : 0;
  const int x0 = std::max(0, int(lo.x - drop - 1)), y0 = std::max(0, int(lo.y - drop - 1));
  const int x1 = std::min(cv.w, int(hi.x + drop * 2 + 2)), y1 = std::min(cv.h, int(hi.y + drop * 2 + 2));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const Pt p{x + .5f, y + .5f};
      const float d = sdf(p);
      if (drop > 0 && d > -.5f) {
        const float s = sdf({p.x - drop * .5f, p.y - drop * .8f});
        cv.Blend(x, y, {0, 0, 0}, m.shadow * m.alpha * std::clamp(.6f - s / (drop * 1.4f), 0.f, 1.f));
      }
      const float cover = std::clamp(.5f - d, 0.f, 1.f);
      if (cover <= 0) continue;
      Color c = m.base;
      if (m.grain > 0) c = Mul(c, 1 + m.grain * (Noise(x, y) - .5f));
      if (m.bevel > 0) {
        const float depth = std::max(0.f, -d);
        float nx = 0, ny = 0, nz = 1;
        if (depth < m.bevel) {
          float gx = sdf({p.x + .7f, p.y}) - sdf({p.x - .7f, p.y}), gy = sdf({p.x, p.y + .7f}) - sdf({p.x, p.y - .7f});
          const float len = std::max(1e-4f, std::hypot(gx, gy)), slope = (1 - depth / m.bevel) * .96f;
          nx = gx / len * slope, ny = gy / len * slope, nz = std::sqrt(std::max(0.f, 1 - nx * nx - ny * ny));
        }
        const float light = -.46f * nx - .66f * ny + .59f * nz;                 // from the upper left
        const float half = -.256f * nx - .367f * ny + .894f * nz;
        c = Mul(c, std::max(.18f, .46f + .92f * std::max(0.f, light)));
        const float spec = m.gloss * std::pow(std::max(0.f, half), 26.f);
        c = {c.r + spec, c.g + spec, c.b + spec};
      }
      cv.Blend(x, y, c, cover * m.alpha);
    }
}

inline void Ball(Canvas& cv, Pt c, float r, Material m) {
  if (m.bevel <= 0) m.bevel = r;
  Shape(cv, {c.x - r, c.y - r}, {c.x + r, c.y + r}, [=](Pt p) { return Disc(p, c, r); }, m);
}
inline void Ring(Canvas& cv, Pt c, float r, float width, const Material& m) {
  Shape(cv, {c.x - r - width, c.y - r - width}, {c.x + r + width, c.y + r + width},
        [=](Pt p) { return std::abs(Disc(p, c, r)) - width / 2; }, m);
}
inline void Stroke(Canvas& cv, Pt a, Pt b, float width, const Material& m) {
  Shape(cv, {std::min(a.x, b.x) - width, std::min(a.y, b.y) - width}, {std::max(a.x, b.x) + width, std::max(a.y, b.y) + width},
        [=](Pt p) { return Segment(p, a, b) - width / 2; }, m);
}
inline void Poly(Canvas& cv, const std::vector<Pt>& v, const Material& m) {
  Pt lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
  for (const Pt& p : v) lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
  Shape(cv, lo, hi, [&](Pt p) { return Polygon(p, v); }, m);
}
inline std::vector<Pt> StarPoints(Pt c, float r, int points, float inner, float turn = -1.5708f) {
  std::vector<Pt> v;
  for (int i = 0; i < points * 2; ++i) {
    const float a = turn + 3.14159265f * i / points, k = i & 1 ? r * inner : r;
    v.push_back({c.x + std::cos(a) * k, c.y + std::sin(a) * k});
  }
  return v;
}
// Points given as -1..1 around `c`, `r` across the unit, turned by `a`.
inline std::vector<Pt> At(Pt c, float r, std::initializer_list<Pt> unit, float a = 0, float mirror = 1) {
  std::vector<Pt> v;
  const float ca = std::cos(a), sa = std::sin(a);
  for (const Pt& u : unit) v.push_back({c.x + (u.x * mirror * ca - u.y * sa) * r, c.y + (u.x * mirror * sa + u.y * ca) * r});
  return v;
}

inline const Color kGold = Hex(0xF2C14E), kSilver = Hex(0xC9D1DA), kBronze = Hex(0xC07A3E), kWhite = Hex(0xF4F6FA),
                   kRed = Hex(0xD7263D), kDark = Hex(0x1A1C22), kLeaf = Hex(0x3E9B4F), kIce = Hex(0xBDE8FF);
inline Material Metal(Color c, float r, float shadow = .55f) { return {c, std::max(1.5f, r * .16f), .75f, .07f, 1, shadow}; }
inline Material Enamel(Color c, float r, float shadow = .35f) { return {c, std::max(1.5f, r * .22f), .55f, 0, 1, shadow}; }

inline void Gem(Canvas& cv, Pt c, float r, Color tone) {
  const float line = std::max(1.f, r * .05f);
  const auto body = At(c, r, {{-.55f, -.7f}, {.55f, -.7f}, {1, -.2f}, {0, .95f}, {-1, -.2f}});
  Poly(cv, body, {tone, r * .12f, .6f, 0, 1, .55f});
  const auto facet = [&](std::initializer_list<Pt> u, float k) { Poly(cv, At(c, r, u), {Mix(tone, kWhite, k)}); };
  facet({{-.55f, -.7f}, {-.42f, -.2f}, {-1, -.2f}}, .25f);
  facet({{-.55f, -.7f}, {0, -.55f}, {-.42f, -.2f}}, .75f);
  facet({{-.42f, -.2f}, {0, -.55f}, {.42f, -.2f}}, .45f);
  facet({{-.55f, -.7f}, {.55f, -.7f}, {0, -.55f}}, 1.f);
  facet({{0, -.55f}, {.55f, -.7f}, {.42f, -.2f}}, .1f);
  facet({{-.42f, -.2f}, {.42f, -.2f}, {0, .95f}}, .6f);
  facet({{.42f, -.2f}, {1, -.2f}, {0, .95f}}, -.25f);
  Stroke(cv, {c.x - r, c.y - r * .2f}, {c.x + r, c.y - r * .2f}, line, {kWhite, 0, 0, 0, .8f});
}

inline void Heart(Canvas& cv, Pt c, float r, Color tone) {
  std::vector<Pt> v;
  for (int i = 0; i < 48; ++i) {
    const float t = 6.2831853f * i / 48, s = std::sin(t);
    v.push_back({c.x + 16 * s * s * s * r / 16.5f,
                 c.y - (13 * std::cos(t) - 5 * std::cos(2 * t) - 2 * std::cos(3 * t) - std::cos(4 * t) + 2) * r / 16.5f});
  }
  Poly(cv, v, {tone, r * .55f, .9f, 0, 1, .55f});
}

inline void Leaf(Canvas& cv, Pt c, float r, float a, Color tone) {
  Poly(cv, At(c, r, {{0, -1}, {.28f, -.55f}, {.75f, -.62f}, {.6f, -.2f}, {1, 0}, {.55f, .22f}, {.62f, .55f}, {.18f, .45f},
                    {0, .7f}, {-.18f, .45f}, {-.62f, .55f}, {-.55f, .22f}, {-1, 0}, {-.6f, -.2f}, {-.75f, -.62f},
                    {-.28f, -.55f}}, a), {tone, r * .2f, .35f, .25f, 1, .45f});
  const auto tip = At(c, r, {{0, -.75f}, {0, 1}}, a);
  Stroke(cv, tip[0], tip[1], std::max(1.f, r * .07f), {Mul(tone, .55f)});
}

inline void Flake(Canvas& cv, Pt c, float r) {
  const Material m{kWhite, r * .08f, .6f, 0, 1, .4f};
  for (int arm = 0; arm < 6; ++arm) {
    const float a = arm * 1.0471976f, ca = std::cos(a), sa = std::sin(a);
    Stroke(cv, c, {c.x + ca * r, c.y + sa * r}, std::max(1.2f, r * .13f), m);
    for (float at : {.45f, .72f})
      for (int side : {-1, 1}) {
        const Pt from{c.x + ca * r * at, c.y + sa * r * at};
        Stroke(cv, from, {from.x + std::cos(a + side * .85f) * r * .28f, from.y + std::sin(a + side * .85f) * r * .28f},
               std::max(1.f, r * .08f), m);
      }
  }
  Ball(cv, c, r * .16f, {kIce, r * .16f, .9f});
}

inline void Flame(Canvas& cv, Pt c, float r) {
  const std::initializer_list<Pt> shape{{0, -1.1f}, {.18f, -.55f}, {.55f, -.72f}, {.5f, -.2f}, {.78f, .15f}, {.66f, .62f},
                                        {.28f, .92f}, {-.28f, .92f}, {-.66f, .62f}, {-.76f, .1f}, {-.42f, -.34f},
                                        {-.3f, .02f}, {-.14f, -.6f}};
  Poly(cv, At(c, r, shape), {Hex(0xC72C12), r * .25f, .5f, 0, 1, .5f});
  Poly(cv, At({c.x, c.y + r * .22f}, r * .7f, shape), {Hex(0xFF8A1F), r * .2f, .4f});
  Poly(cv, At({c.x, c.y + r * .46f}, r * .42f, shape), {Hex(0xFFE27A), r * .15f, .3f});
}

inline void Chevron(Canvas& cv, Pt c, float r, Color tone) {
  Poly(cv, At(c, r, {{-1, -.05f}, {0, -.55f}, {1, -.05f}, {1, .34f}, {0, -.16f}, {-1, .34f}}), Metal(tone, r));
}
inline void StarMedal(Canvas& cv, Pt c, float r, Color tone, int points = 5) {
  Poly(cv, StarPoints(c, r, points, points == 5 ? .45f : .55f), Metal(tone, r));
}
inline void Wing(Canvas& cv, Pt c, float r, float side, Color tone) {
  for (int i = 2; i >= 0; --i)
    Poly(cv, At({c.x, c.y + r * (.24f * i - .2f)}, r,
                {{0, -.14f}, {.62f - .1f * i, -.62f + .06f * i}, {1.18f - .2f * i, -.7f + .1f * i}, {.82f - .14f * i, -.3f},
                 {.3f, .12f}, {0, .14f}}, 0, side), Metal(Mix(tone, kDark, i * .12f), r));
}

// The badge that names a theme, centred on `c`, `r` from the middle to its edge.
inline void Emblem(Canvas& cv, Look look, Pt c, float r, Color main, Color light) {
  const float line = std::max(1.2f, r * .1f);
  switch (look) {
    case Look::kSteel:  // a hex bolt
      Ball(cv, c, r * .86f, Metal(Mix(main, kDark, .25f), r));
      Poly(cv, StarPoints(c, r * .62f, 3, 1.f), Metal(light, r));
      Ball(cv, c, r * .2f, {Mul(main, .6f), r * .2f, .8f});
      break;
    case Look::kCamo:  // a stencilled army star
      Ball(cv, c, r * .92f, Metal(Hex(0x4C5A34), r));
      Ring(cv, c, r * .68f, line, Enamel(Hex(0xD9D3B4), r, 0));
      StarMedal(cv, c, r * .6f, Hex(0xE6E0C2));
      break;
    case Look::kFounder:  // a gold medallion between laurel leaves
      for (int i = 0; i < 9; ++i)
        for (int side : {-1, 1}) {
          const float a = 1.5708f + side * (.42f + i * .27f);
          Leaf(cv, {c.x + std::cos(a) * r * .86f, c.y + std::sin(a) * r * .86f}, r * .2f, a + side * 1.9f, kGold);
        }
      Ball(cv, c, r * .66f, Metal(kGold, r));
      Ring(cv, c, r * .5f, line * .7f, Metal(Mul(kGold, .7f), r, 0));
      StarMedal(cv, c, r * .44f, Hex(0xFFE29A));
      break;
    case Look::kStreak:  // a road wheel on its track, with a flame
      Ring(cv, c, r * .78f, r * .26f, Metal(Hex(0x39404A), r));
      for (int i = 0; i < 14; ++i) {
        const float a = i * .4488f;
        Ball(cv, {c.x + std::cos(a) * r * .78f, c.y + std::sin(a) * r * .78f}, r * .09f, Metal(light, r, 0));
      }
      Ball(cv, c, r * .56f, Metal(main, r));
      Flame(cv, {c.x, c.y + r * .04f}, r * .4f);
      break;
    case Look::kWeekend: {  // crossed chequered flags
      for (int side : {-1, 1}) {
        Stroke(cv, {c.x + side * r * .62f, c.y + r * .85f}, {c.x - side * r * .34f, c.y - r * .62f}, line, Metal(kSilver, r));
        for (int gx = 0; gx < 4; ++gx)
          for (int gy = 0; gy < 3; ++gy) {
            const auto cell = [&](float u, float v) {
              return Pt{c.x - side * r * (.3f - u * .25f), c.y - r * (.66f - v * .25f) + std::sin(u * 1.6f) * r * .08f + u * r * .03f};
            };
            Poly(cv, {cell(float(gx), float(gy)), cell(gx + 1.f, float(gy)), cell(gx + 1.f, gy + 1.f), cell(float(gx), gy + 1.f)},
                 {(gx + gy) & 1 ? kDark : kWhite});
          }
      }
      Ball(cv, {c.x, c.y + r * .42f}, r * .26f, Metal(main, r));
      break;
    }
    case Look::kHoliday: {  // holly with berries over a candy ring
      for (int i = 0; i < 20; ++i) {
        const float a = i * .31416f;
        Stroke(cv, {c.x + std::cos(a) * r * .76f, c.y + std::sin(a) * r * .76f},
               {c.x + std::cos(a + .34f) * r * .76f, c.y + std::sin(a + .34f) * r * .76f}, r * .22f,
               Enamel(i & 1 ? kRed : kWhite, r));
      }
      for (float a : {-.55f, 2.6f, 1.1f}) Leaf(cv, {c.x + std::cos(a) * r * .36f, c.y + std::sin(a) * r * .36f}, r * .52f, a + 1.57f, Hex(0x1F7A3A));
      for (Pt b : {Pt{-.14f, -.1f}, Pt{.2f, -.02f}, Pt{-.02f, .24f}}) Ball(cv, {c.x + b.x * r, c.y + b.y * r}, r * .19f, Enamel(kRed, r));
      break;
    }
    case Look::kNewYear:  // a clock at midnight in a burst
      Poly(cv, StarPoints(c, r, 16, .72f), Metal(main, r));
      Ball(cv, c, r * .64f, Metal(kGold, r));
      Ball(cv, c, r * .5f, {Hex(0x10143A), r * .1f, .6f});
      for (int i = 0; i < 12; ++i)
        Ball(cv, {c.x + std::cos(i * .5236f) * r * .39f, c.y + std::sin(i * .5236f) * r * .39f}, r * .035f, {kWhite});
      Stroke(cv, c, {c.x, c.y - r * .38f}, line * .8f, {kWhite, line * .3f, .6f});
      Stroke(cv, c, {c.x - r * .03f, c.y - r * .24f}, line * 1.3f, {kGold, line * .4f, .6f});
      break;
    case Look::kValentine:  // a heart struck by an arrow
      Stroke(cv, {c.x - r, c.y + r * .55f}, {c.x + r, c.y - r * .55f}, line, Metal(kSilver, r));
      Heart(cv, c, r * .72f, Hex(0xE0245E));
      Poly(cv, At({c.x + r * .9f, c.y - r * .5f}, r * .26f, {{1, -.1f}, {-.6f, -.7f}, {-.2f, 0}, {-.3f, .9f}}, -.45f), Metal(kSilver, r));
      for (float t : {0.f, .2f})
        Stroke(cv, {c.x - r * (1 - t), c.y + r * (.55f - t * .55f)}, {c.x - r * (1.02f - t), c.y + r * (.28f - t * .55f)}, line, Metal(kWhite, r));
      break;
    case Look::kClover:  // four glossy leaves on a gold coin
      Ball(cv, c, r * .94f, Metal(kGold, r));
      Ball(cv, c, r * .74f, {Hex(0x0F3D22), r * .12f, .5f});
      for (int leaf = 0; leaf < 4; ++leaf) {
        const float a = leaf * 1.5708f + .7854f;
        Heart(cv, {c.x + std::cos(a) * r * .32f, c.y + std::sin(a) * r * .32f}, r * .31f, Hex(0x35B558));
      }
      Ball(cv, c, r * .11f, Metal(kGold, r, 0));
      break;
    case Look::kFireworks:  // three bursts
      for (int burst = 0; burst < 3; ++burst) {
        const Pt o = burst == 0 ? c : Pt{c.x + (burst == 1 ? -.72f : .7f) * r, c.y + (burst == 1 ? -.45f : .5f) * r};
        const float size = burst == 0 ? r * .86f : r * .42f;
        const Color tone = burst == 0 ? kWhite : burst == 1 ? Hex(0xFF5D6C) : Hex(0x6FA8FF);
        for (int ray = 0; ray < 12; ++ray) {
          const float a = ray * .5236f + burst;
          Stroke(cv, {o.x + std::cos(a) * size * .3f, o.y + std::sin(a) * size * .3f},
                 {o.x + std::cos(a) * size * .76f, o.y + std::sin(a) * size * .76f}, std::max(1.f, size * .09f), {tone, size * .04f, .5f});
          Ball(cv, {o.x + std::cos(a) * size * .93f, o.y + std::sin(a) * size * .93f}, size * .075f, {tone, size * .07f, .8f});
        }
        StarMedal(cv, o, size * .3f, burst == 0 ? kGold : tone, 6);
      }
      break;
    case Look::kNight:  // a pumpkin under the moon, with bats
      Ball(cv, {c.x + r * .3f, c.y - r * .34f}, r * .6f, {Hex(0xF4E9B8), r * .2f, .2f, .12f, 1, .3f});
      for (float side : {-.36f, .36f, 0.f})
        Shape(cv, {c.x - r, c.y - r * .3f}, {c.x + r, c.y + r},
              [=](Pt p) { return (std::hypot((p.x - c.x - side * r) / .8f, p.y - c.y - r * .3f) - r * .56f) * .8f; },
              {Hex(0xF07C12), r * .3f, .45f, .08f, 1, .4f});
      Poly(cv, At(c, r, {{-.08f, -.2f}, {-.02f, -.52f}, {.16f, -.48f}, {.08f, -.18f}}), Enamel(Hex(0x49702B), r));
      for (float side : {-1.f, 1.f}) Poly(cv, At({c.x + side * r * .3f, c.y + r * .16f}, r * .18f, {{-1, .6f}, {0, -.8f}, {1, .6f}}), {Hex(0x2A0E02)});
      Poly(cv, At({c.x, c.y + r * .52f}, r * .42f, {{-1, -.3f}, {-.5f, 0}, {-.25f, -.2f}, {0, .08f}, {.25f, -.2f}, {.5f, 0}, {1, -.3f}, {.45f, .5f}, {0, .34f}, {-.45f, .5f}}), {Hex(0x2A0E02)});
      for (Pt b : {Pt{-.74f, -.5f}, Pt{-.2f, -.82f}})
        Poly(cv, At({c.x + b.x * r, c.y + b.y * r}, r * .34f, {{0, -.15f}, {.14f, -.4f}, {.24f, -.1f}, {1, -.35f}, {.8f, .25f}, {.55f, .05f}, {.4f, .35f}, {.18f, .1f}, {0, .4f}, {-.18f, .1f}, {-.4f, .35f}, {-.55f, .05f}, {-.8f, .25f}, {-1, -.35f}, {-.24f, -.1f}, {-.14f, -.4f}}), Enamel(Hex(0x2B1B3D), r));
      break;
    case Look::kChevrons:  // Prestige I: a chevron
      Ball(cv, c, r * .92f, Metal(Hex(0x565B63), r));
      Chevron(cv, {c.x, c.y + r * .06f}, r * .68f, kSilver);
      break;
    case Look::kHex:  // II: two chevrons on a green hexagon
      Poly(cv, StarPoints(c, r, 3, 1.f), Metal(Hex(0x2F6B37), r));
      for (int i = 0; i < 2; ++i) Chevron(cv, {c.x, c.y - r * .2f + i * r * .4f}, r * .6f, Hex(0xBDF2BF));
      break;
    case Look::kWaves:  // III: three chevrons
      Ball(cv, c, r * .94f, Metal(Hex(0x1F6470), r));
      for (int i = 0; i < 3; ++i) Chevron(cv, {c.x, c.y - r * .34f + i * r * .34f}, r * .6f, Hex(0xB7F6FF));
      break;
    case Look::kCircuit:  // IV: a shield with a star over a bar
      Poly(cv, At(c, r, {{-.85f, -.8f}, {0, -1}, {.85f, -.8f}, {.8f, .2f}, {0, 1}, {-.8f, .2f}}), Metal(Hex(0x2B469E), r));
      StarMedal(cv, {c.x, c.y - r * .26f}, r * .46f, Hex(0xE4ECFF));
      for (float y : {.28f, .52f}) Stroke(cv, {c.x - r * (.48f - y * .3f), c.y + r * y}, {c.x + r * (.48f - y * .3f), c.y + r * y}, r * .13f, Metal(kGold, r));
      break;
    case Look::kLattice:  // V: a violet shield with two stars
      Poly(cv, At(c, r, {{-.85f, -.8f}, {0, -1}, {.85f, -.8f}, {.8f, .2f}, {0, 1}, {-.8f, .2f}}), Metal(Hex(0x6A35A0), r));
      for (float side : {-1.f, 1.f}) StarMedal(cv, {c.x + side * r * .34f, c.y - r * .3f}, r * .35f, kGold);
      Chevron(cv, {c.x, c.y + r * .34f}, r * .52f, Hex(0xE9D4FF));
      break;
    case Look::kScales:  // VI: three stars on a rose medal
      Ball(cv, c, r * .94f, Metal(Hex(0x9C2F6E), r));
      Ring(cv, c, r * .76f, line, Metal(kSilver, r, 0));
      for (int i = 0; i < 3; ++i) StarMedal(cv, {c.x + std::cos(-1.5708f + i * 2.0944f) * r * .38f, c.y + std::sin(-1.5708f + i * 2.0944f) * r * .38f}, r * .33f, Hex(0xFFE3F1));
      break;
    case Look::kFlames:  // VII: a blazing star
      Flame(cv, {c.x, c.y - r * .05f}, r * .96f);
      StarMedal(cv, {c.x, c.y + r * .3f}, r * .5f, kGold);
      break;
    case Look::kSunburst:  // VIII: a winged star
      for (float side : {-1.f, 1.f}) Wing(cv, c, r * .9f, side, Hex(0xE89A3C));
      Ball(cv, c, r * .5f, Metal(Hex(0x8A4A12), r));
      StarMedal(cv, c, r * .42f, Hex(0xFFE2B0));
      break;
    case Look::kZigzag:  // IX: a winged crown
      for (float side : {-1.f, 1.f}) Wing(cv, {c.x, c.y + r * .2f}, r * .92f, side, kSilver);
      Poly(cv, At(c, r * .72f, {{-.85f, .55f}, {-.95f, -.5f}, {-.42f, -.02f}, {0, -.8f}, {.42f, -.02f}, {.95f, -.5f}, {.85f, .55f}}), Metal(kGold, r));
      Stroke(cv, {c.x - r * .56f, c.y + r * .48f}, {c.x + r * .56f, c.y + r * .48f}, r * .16f, Metal(kGold, r));
      Ball(cv, {c.x, c.y + r * .12f}, r * .14f, Enamel(kRed, r));
      break;
    case Look::kLaurel:  // X: a black and gold war medal
      Poly(cv, StarPoints(c, r, 8, .7f), Metal(kGold, r));
      Ball(cv, c, r * .66f, Metal(Hex(0x17171B), r));
      Ring(cv, c, r * .55f, line * .7f, Metal(kGold, r, 0));
      StarMedal(cv, {c.x, c.y - r * .06f}, r * .42f, kGold);
      for (float side : {-1.f, 1.f}) Chevron(cv, {c.x, c.y + r * (.34f + (side > 0 ? .15f : 0))}, r * .26f, kGold);
      break;
    case Look::kDiamond:
      Gem(cv, c, r * .98f, Hex(0x58C4F4));
      break;
    case Look::kSpring: {  // a blossom with leaves
      for (float a : {-.9f, .9f, 3.14f}) Leaf(cv, {c.x + std::sin(a) * r * .62f, c.y - std::cos(a) * r * .62f}, r * .42f, a, kLeaf);
      for (int petal = 0; petal < 5; ++petal) {
        const float a = petal * 1.2566f - 1.5708f;
        Ball(cv, {c.x + std::cos(a) * r * .38f, c.y + std::sin(a) * r * .38f}, r * .34f, Enamel(Hex(0xFFB7D5), r));
      }
      Ball(cv, c, r * .24f, Enamel(kGold, r));
      break;
    }
    case Look::kSummer:  // a sun over dunes
      Poly(cv, StarPoints({c.x, c.y - r * .12f}, r * .92f, 14, .68f), Metal(Hex(0xFFB627), r));
      Ball(cv, {c.x, c.y - r * .12f}, r * .48f, Enamel(Hex(0xFFE27A), r));
      Poly(cv, At(c, r, {{-1.1f, .85f}, {-.45f, .15f}, {.15f, .66f}, {.55f, .3f}, {1.1f, .85f}}), {Hex(0xB9813F), r * .14f, .2f, .3f, 1, .4f});
      break;
    case Look::kFall:  // three leaves
      Leaf(cv, {c.x - r * .42f, c.y + r * .18f}, r * .58f, -.8f, Hex(0x9E3418));
      Leaf(cv, {c.x + r * .42f, c.y + r * .2f}, r * .58f, .85f, Hex(0xE39A22));
      Leaf(cv, {c.x, c.y - r * .16f}, r * .82f, 0, Hex(0xD2571C));
      break;
    case Look::kWinter:
      Ball(cv, c, r * .92f, {Hex(0x2F5A86), r * .2f, .6f, .06f, 1, .5f});
      Flake(cv, c, r * .8f);
      break;
  }
}

// The surface behind a plate or along a frame: the theme's texture, painted over lo..hi.
inline void Ground(Canvas& cv, Look look, Pt lo, Pt hi, float unit, Color color, Color accent) {
  const float w = hi.x - lo.x, h = hi.y - lo.y;
  for (int y = std::max(0, int(lo.y)); y < std::min(cv.h, int(hi.y + 1)); ++y)
    for (int x = std::max(0, int(lo.x)); x < std::min(cv.w, int(hi.x + 1)); ++x) {
      if (!cv.px[(std::size_t(y) * cv.w + x) * 4 + 3]) continue;  // only where the piece already is
      const float u = (x - lo.x) / unit, v = (y - lo.y) / unit, down = (y - lo.y) / std::max(1.f, h);
      Color c = Mul(color, 1.35f - .8f * down);
      const float brushed = Smooth(u * .6f, v * 9) - .5f, mottled = Smooth(u * 2.3f, v * 2.3f) - .5f;
      float mark = 0;  // toward the accent
      switch (look) {
        case Look::kCamo: {
          const float a = Smooth(u * 1.4f + 3, v * 1.8f), b = Smooth(u * 2.1f, v * 2.4f + 9), d = Smooth(u * 1.7f + 20, v * 1.7f);
          c = a > .56f ? Hex(0x2C3520) : b > .58f ? Hex(0x7A6A44) : d > .55f ? Hex(0x55663A) : Hex(0x424F2E);
          c = Mul(c, 1.25f - .6f * down);
          break;
        }
        case Look::kSteel: case Look::kStreak: case Look::kChevrons: c = Mul(c, 1 + brushed * .45f); break;
        case Look::kFounder: case Look::kLaurel: mark = std::fmod(u * 1.6f + v * 1.6f, 1.f) < .22f ? .18f : 0; c = Mul(c, 1 + brushed * .3f); break;
        case Look::kWeekend: mark = (int(u * 2.4f) + int(v * 2.4f)) & 1 ? .14f : 0; break;
        case Look::kHoliday: mark = std::fmod(u + v, 1.f) < .5f ? .13f : 0; break;
        case Look::kHex: case Look::kLattice: {
          const float a = std::abs(std::fmod(u * 2 + v * 2, 1.f) - .5f), b = std::abs(std::fmod(u * 2 - v * 2 + 64, 1.f) - .5f);
          mark = std::min(a, b) < .07f ? .3f : 0;
          break;
        }
        case Look::kWaves: mark = std::abs(std::fmod(v * 3 + std::sin(u * 4) * .35f + 8, 1.f) - .5f) < .09f ? .28f : 0; break;
        case Look::kCircuit: {
          const int cx = int(u * 3), cy = int(v * 3);
          const float fx = u * 3 - cx, fy = v * 3 - cy, pick = Noise(cx, cy);
          if ((pick < .4f && std::abs(fy - .5f) < .07f) || (pick > .65f && std::abs(fx - .5f) < .07f)) mark = .32f;
          if (std::hypot(fx - .5f, fy - .5f) < .16f && pick > .4f && pick < .65f) mark = .45f;
          break;
        }
        case Look::kScales: {
          const float row = std::floor(v * 3), fx = std::fmod(u * 2.4f + (int(row) & 1) * .5f, 1.f) - .5f, fy = v * 3 - row;
          mark = std::abs(std::hypot(fx, fy * .7f) - .46f) < .06f ? .3f : 0;
          break;
        }
        case Look::kZigzag: mark = std::abs(std::fmod(v * 2.5f + std::abs(std::fmod(u * 2.5f, 1.f) - .5f) + 8, 1.f) - .5f) < .1f ? .25f : 0; break;
        case Look::kSunburst: {
          const float a = std::atan2(y - (lo.y + h * 1.25f), x - (lo.x + w / 2));
          mark = std::fmod(a * 9 + 64, 1.f) < .5f ? .14f : 0;
          break;
        }
        case Look::kFlames: {
          const float heat = std::clamp(down * 1.5f - .55f + (Smooth(u * 3, v * 4) - .5f) * 1.2f, 0.f, 1.f);
          c = Mix(c, Hex(0xE8561A), heat * .75f);
          break;
        }
        case Look::kNight: case Look::kNewYear: case Look::kFireworks: case Look::kDiamond:
          if (Noise(x / 2, y / 2) > .994f) mark = .8f;
          if (look == Look::kDiamond) mark = std::max(mark, std::max(0.f, Smooth(u * 3 - v * 3, (u + v) * .4f) - .55f) * .9f);
          break;
        case Look::kWinter: c = Mix(c, kWhite, std::max(0.f, Smooth(u * 4, v * 4) - .62f) * 1.3f); break;
        case Look::kSummer: c = Mul(c, 1 + (Smooth(u * 1.5f, v * 6) - .5f) * .5f); break;
        default: mark = std::max(0.f, mottled - .2f) * .5f; break;
      }
      if (mark > 0) c = Mix(c, accent, mark);
      c = Mul(c, 1 + mottled * .18f + (Noise(x, y) - .5f) * .07f);
      float* p = &cv.px[(std::size_t(y) * cv.w + x) * 4];
      const float a = p[3];
      p[0] = std::clamp(c.r, 0.f, 1.f) * a, p[1] = std::clamp(c.g, 0.f, 1.f) * a, p[2] = std::clamp(c.b, 0.f, 1.f) * a;
    }
}

inline Color BezelOf(Look look, Color accent) {
  switch (look) {
    case Look::kFounder: case Look::kLaurel: case Look::kNewYear: case Look::kClover: return kGold;
    case Look::kSteel: case Look::kCamo: return Mix(accent, kSilver, .35f);
    case Look::kDiamond: case Look::kWinter: return kIce;
    default: return Mul(accent, .92f);
  }
}

// The background of a name: bezel, textured face, a badge at each end and a quiet middle for the letters.
inline Canvas PaintPlate(std::string_view id, std::uint32_t rgb, std::uint32_t accent_rgb, int width, int height, bool badges = true) {
  Canvas cv(width, height);
  const Look look = LookOf(id);
  const Color color = Hex(rgb), accent = Hex(accent_rgb), bezel = BezelOf(look, accent);
  const float w = float(width), h = float(height), round = h * .24f, rim = std::max(2.f, h * .09f);
  const auto outer = [=](Pt p) { return Box(p, {0, 0}, {w, h}, round); };
  Shape(cv, {0, 0}, {w, h}, outer, {color});
  Ground(cv, look, {0, 0}, {w, h}, h, color, accent);
  const bool named = w >= h * 3.5f;  // a short plate is a sample: one badge in the middle, no name over it
  // Darker toward the middle so the name reads.
  for (int y = 0; named && y < height; ++y)
    for (int x = 0; x < width; ++x) {
      const float off = std::abs(x + .5f - w / 2) / (w / 2), quiet = std::clamp((.72f - off) / .3f, 0.f, 1.f) * .55f;
      const float there = cv.px[(std::size_t(y) * width + x) * 4 + 3];
      if (there > 0) cv.Blend(x, y, {0, 0, 0}, quiet * there);
    }
  if (named && badges)
    for (float x : {h * .55f, w - h * .55f}) Emblem(cv, look, {x, h * .5f}, h * .42f, accent, Mix(accent, kWhite, .4f));
  else if (!named)
    Emblem(cv, look, {w / 2, h * .5f}, h * .43f, accent, Mix(accent, kWhite, .4f));
  Shape(cv, {0, 0}, {w, h}, [=](Pt p) { return std::max(outer(p), -(outer(p) + rim)); }, {bezel, rim * .55f, .85f, .08f});
  Shape(cv, {0, 0}, {w, h}, [=](Pt p) { return std::abs(outer(p) + rim + 1) - .8f; }, {{0, 0, 0}, 0, 0, 0, .7f});
  return cv;
}

// A border `t` thick just inside the picture, clear in the middle, with a badge at each corner.
inline Canvas PaintFrame(std::string_view id, std::uint32_t rgb, std::uint32_t accent_rgb, int width, int height, float t) {
  Canvas cv(width, height);
  const Look look = LookOf(id);
  const Color color = Hex(rgb), accent = Hex(accent_rgb), bezel = BezelOf(look, accent);
  const float w = float(width), h = float(height);
  const float corner = t * 1.02f, in = corner * .72f;  // the badges overlap the band
  const Pt lo{in - t / 2, in - t / 2}, hi{w - in + t / 2, h - in + t / 2};
  const auto band = [=](Pt p) { return std::max(Box(p, lo, hi, t * .45f), -Box(p, {lo.x + t, lo.y + t}, {hi.x - t, hi.y - t}, t * .2f)); };
  Shape(cv, lo, hi, band, {color, t * .3f, .5f, 0, 1, .5f});
  Ground(cv, look == Look::kFounder ? Look::kSteel : look, lo, hi, t * 2.2f, color, accent);
  const float rim = std::max(1.5f, t * .13f);
  Shape(cv, lo, hi, [=](Pt p) { return std::max(band(p), -(band(p) + rim)); }, {bezel, rim * .6f, .9f, .08f});
  // The details walking the four sides.
  const float m = in;
  const auto side = [&](Pt from, Pt to) {
    const float dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy), ux = dx / length, uy = dy / length;
    const float room = length - corner * 2.1f;
    const int count = std::max(1, int(room / (t * (look == Look::kDiamond ? 1.5f : 1.25f))));
    for (int i = 0; i < count; ++i) {
      const float at = corner * 1.05f + room * (i + .5f) / count, r = t * .3f;
      const Pt c{from.x + ux * at, from.y + uy * at};
      const auto along = [&](float u, float v) { return Pt{c.x + ux * u * r - uy * v * r, c.y + uy * u * r + ux * v * r}; };
      switch (look) {
        case Look::kFounder:  // a gold rope
          Stroke(cv, along(-1.5f, .9f), along(1.5f, -.9f), r * .95f, Metal(kGold, t, .4f));
          break;
        case Look::kStreak:  // track links
          Poly(cv, {along(-1.1f, -1.05f), along(.8f, -1.05f), along(.8f, 1.05f), along(-1.1f, 1.05f)}, Metal(Hex(0x565E68), t));
          Ball(cv, along(-.15f, 0), r * .34f, Metal(kSilver, t, 0));
          break;
        case Look::kHoliday:  // candy stripes
          Poly(cv, {along(-1.5f, 1.15f), along(-.2f, -1.15f), along(1.0f, -1.15f), along(-.3f, 1.15f)}, Enamel(i & 1 ? kRed : kWhite, t));
          break;
        case Look::kFall: Leaf(cv, c, r * 1.25f, (i % 5 - 2) * .6f, i % 3 == 0 ? Hex(0xC9511C) : i % 3 == 1 ? Hex(0xE39A22) : Hex(0x93301A)); break;
        case Look::kWinter: Flake(cv, c, r * (i & 1 ? .8f : 1.1f)); break;
        case Look::kValentine: Heart(cv, c, r * (i & 1 ? .8f : 1.05f), i & 1 ? Hex(0xFF8FB0) : Hex(0xD81E54)); break;
        case Look::kFlames: Flame(cv, c, r * 1.05f); break;
        case Look::kDiamond: Gem(cv, c, r * 1.3f, Hex(0x58C4F4)); break;
        case Look::kSummer:
          if (i & 1) Ball(cv, c, r * .7f, Enamel(Hex(0xFFD24A), t));
          else StarMedal(cv, c, r * 1.1f, Hex(0xFFB627), 8);
          break;
        case Look::kSpring: case Look::kClover:
          if (i & 1) Leaf(cv, c, r, std::atan2(uy, ux) + 1.57f, kLeaf);
          else {
            for (int petal = 0; petal < 5; ++petal) Ball(cv, {c.x + std::cos(petal * 1.2566f) * r * .55f, c.y + std::sin(petal * 1.2566f) * r * .55f}, r * .45f, Enamel(Hex(0xFFC4DC), t, .2f));
            Ball(cv, c, r * .34f, Enamel(kGold, t, 0));
          }
          break;
        case Look::kNight:
          Ball(cv, c, r * .75f, Enamel(i & 1 ? Hex(0xF07C12) : Hex(0x5B2A86), t));
          Ball(cv, c, r * .25f, Enamel(i & 1 ? Hex(0x3A1600) : Hex(0xF4E9B8), t, 0));
          break;
        case Look::kWeekend:
          for (int k = 0; k < 4; ++k) {
            const float u = k & 1 ? 0.f : -1.f, v = k & 2 ? 0.f : -1.f;
            Poly(cv, {along(u, v), along(u + 1, v), along(u + 1, v + 1), along(u, v + 1)}, {(k == 0 || k == 3) ? kWhite : kDark, r * .15f, .4f});
          }
          break;
        case Look::kChevrons: case Look::kHex: case Look::kWaves:
          Poly(cv, {along(-.9f, -1), along(.1f, -1), along(1.0f, 0), along(.1f, 1), along(-.9f, 1), along(0, 0)}, Metal(bezel, t));
          break;
        case Look::kCircuit: case Look::kLattice: case Look::kZigzag:
          Poly(cv, {along(-1, 0), along(0, -1), along(1, 0), along(0, 1)}, Metal(bezel, t));
          Ball(cv, c, r * .32f, Enamel(Mul(color, 1.3f), t, 0));
          break;
        case Look::kScales: case Look::kSunburst: case Look::kLaurel: case Look::kFireworks: case Look::kNewYear:
          if (i & 1) Ball(cv, c, r * .45f, Metal(bezel, t));
          else StarMedal(cv, c, r * 1.05f, bezel, look == Look::kSunburst ? 8 : look == Look::kFireworks ? 6 : 5);
          break;
        default:  // rivets
          Ball(cv, c, r * .62f, Metal(Mix(bezel, kDark, .15f), t));
          break;
      }
    }
  };
  side({m, m}, {w - m, m});
  side({w - m, m}, {w - m, h - m});
  side({w - m, h - m}, {m, h - m});
  side({m, h - m}, {m, m});
  for (const Pt& c : {Pt{corner, corner}, Pt{w - corner, corner}, Pt{w - corner, h - corner}, Pt{corner, h - corner}})
    Emblem(cv, look, c, corner * .96f, accent, Mix(accent, kWhite, .4f));
  return cv;
}

}  // namespace heavy_weapon::paint
