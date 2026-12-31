#include "hw_skins.h"

#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <algorithm>
#include <vector>
#include <span>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <rex/string/text.h>
#include "key_icons.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image.h>
#include <stb/stb_image_write.h>

namespace heavy_weapon::skins {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

std::uint32_t Big(const Bytes& d, std::size_t at) {
  return std::uint32_t(d[at]) << 24 | std::uint32_t(d[at + 1]) << 16 | std::uint32_t(d[at + 2]) << 8 | d[at + 3];
}
void Put(Bytes& d, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) d[at + i] = static_cast<unsigned char>(v >> (24 - 8 * i));
}

bool Encode(const unsigned char* pixels, int w, int h, Bytes& out) {
  out.clear();
  return stbi_write_png_to_func(
      [](void* context, void* data, int count) {
        auto* to = static_cast<Bytes*>(context);
        to->insert(to->end(), static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + count);
      },
      &out, w, h, 4, pixels, w * 4) != 0;
}

// Lower case with forward slashes, the way mod files and resource names are matched.
std::string Key(std::string name) {
  for (char& c : name) c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
  return name;
}
using Mods = std::map<std::string, fs::path>;  // name in the game -> the mod's file

std::vector<ModFile> mod_report;

// Everything a mod can replace: the game's own files and the entries of its resource file.
std::set<std::string> Replaceable(const fs::path& game) {
  std::set<std::string> names;
  for (fs::recursive_directory_iterator it(game), end; it != end; ++it)
    if (it->is_regular_file()) names.insert(Key(rex::string::PathToUTF8(fs::relative(it->path(), game))));
  std::ifstream in(game / "resources" / "resources.xpr", std::ios::binary);
  const Bytes d{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  if (d.size() < 16 || std::memcmp(d.data(), "XPR2", 4)) return names;
  for (std::uint32_t i = 0, count = Big(d, 12); i < count && 32 + std::size_t(i) * 16 <= d.size(); ++i) {
    const std::size_t at = 12 + std::size_t(Big(d, 16 + std::size_t(i) * 16 + 12));
    if (at >= d.size()) break;
    const char* text = reinterpret_cast<const char*>(d.data() + at);
    names.insert(Key(std::string(text, strnlen(text, d.size() - at))));
  }
  return names;
}

// The game file a mod's file stands for: its path without any number of leading folders, or its name alone when only
// one game file is called that.
std::string Target(const std::string& path, const std::set<std::string>& names) {
  for (std::size_t at = 0;;) {
    if (names.contains(path.substr(at))) return path.substr(at);
    const auto slash = path.find_first_of("/\\", at);
    if (slash == path.npos) break;
    at = slash + 1;
  }
  const auto leaf = [](const std::string& p) { return p.substr(p.find_last_of("/\\") + 1); };
  std::string found;
  for (const auto& name : names)
    if (leaf(name) == leaf(path)) {
      if (!found.empty()) return {};
      found = name;
    }
  return found;
}

// Finds the mods, loose in the folder or in folders of any depth, and says why the rest can't be used.
Mods FindMods(const fs::path& folder, const fs::path& game, std::string& signature) {
  Mods found;
  mod_report.clear();
  std::error_code ec;
  std::vector<fs::path> files;
  for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end && files.size() < 2000; it.increment(ec)) {
    if (it->is_symlink(ec)) {
      it.disable_recursion_pending();
    } else if (it->path().filename().native()[0] == L'_') {
      mod_report.push_back({rex::string::PathToUTF8(fs::relative(it->path(), folder, ec)), "Turned off (name starts with _)", false});
      it.disable_recursion_pending();
    } else if (it->is_regular_file(ec)) {
      files.push_back(it->path());
    }
  }
  if (files.empty()) return found;
  std::sort(files.begin(), files.end());
  const auto names = Replaceable(game);
  std::map<std::string, std::size_t> used;  // target -> its line in the report
  for (const auto& file : files) {
    const auto shown = rex::string::PathToUTF8(fs::relative(file, folder, ec));
    const auto path = Key(shown);
    const auto is = [&](std::initializer_list<std::string_view> ends) {
      return std::ranges::any_of(ends, [&](auto e) { return path.ends_with(e); });
    };
    const auto refuse = [&](const char* why) { mod_report.push_back({shown, why, false}); };
    if (is({".zip", ".7z", ".rar"})) { refuse("Unpack this archive first"); continue; }
    if (is({".xex", ".xexp", ".dll", ".exe", ".asi"})) { refuse("Programs and code patches can't be loaded"); continue; }
    if (fs::file_size(file, ec) > 64u * 1024 * 1024 && !is({".xpr"})) { refuse("Larger than 64 MB"); continue; }
    const auto target = Target(path, names);
    if (target.empty()) { refuse("Heavy Weapon has no file with this name"); continue; }
    char magic[4]{};
    std::ifstream(file, std::ios::binary).read(magic, 4);
    if (target.ends_with(".png") && std::memcmp(magic, "\x89PNG", 4)) { refuse("Not a PNG picture"); continue; }
    if (target.ends_with(".it") && std::memcmp(magic, "IMPM", 4)) { refuse("Not an Impulse Tracker (.it) module"); continue; }
    if (target.ends_with(".xpr") && std::memcmp(magic, "XPR2", 4)) { refuse("Not an Xbox 360 resource file"); continue; }
    if (const auto before = used.find(target); before != used.end()) {
      mod_report[before->second].note = "Replaced by " + shown;
      mod_report[before->second].loaded = false;
    }
    used[target] = mod_report.size();
    mod_report.push_back({shown, "Loaded", true});
    found[target] = file;
  }
  for (const auto& [name, file] : found)
    signature += name + ':' + std::to_string(fs::file_size(file, ec)) + ':' +
                 std::to_string(fs::last_write_time(file, ec).time_since_epoch().count()) + ';';
  return found;
}

// The picture that takes the place of one of the game's button prompts, or nothing.
std::span<const std::uint8_t> Prompt(std::string_view name, std::string_view family) {
  static constexpr std::string_view kStart = "Images\\X360\\", kEnd = ".png";
  if (family == "xbox" || !name.starts_with(kStart) || !name.ends_with(kEnd)) return {};
  const auto button = name.substr(kStart.size(), name.size() - kStart.size() - kEnd.size());
  struct Row { std::string_view button, playstation, nintendo, steam, keyboard; };
  // By position, as the controllers are read: A is the bottom button.
  static constexpr Row kRows[]{
      {"A", "playstation_button_color_cross", "switch_button_b", "steamdeck_button_a", "keyboard_enter"},
      {"B", "playstation_button_color_circle", "switch_button_a", "steamdeck_button_b", "keyboard_escape"},
      {"X", "playstation_button_color_square", "switch_button_y", "steamdeck_button_x", ""},
      {"Y", "playstation_button_color_triangle", "switch_button_x", "steamdeck_button_y", ""},
      {"LT", "playstation_trigger_l2", "switch_button_zl", "steamdeck_button_l2", ""},
      {"RT", "playstation_trigger_r2", "switch_button_zr", "steamdeck_button_r2", ""}};
  for (const auto& row : kRows)
    if (row.button == button)
      return rexglue_guide::assets::KeyIconPng(family == "playstation" ? row.playstation
          : family == "switch" ? row.nintendo : family == "steam" ? row.steam : row.keyboard);
  return {};
}

// A key cap with `label` on it, for the prompts that have no picture of a keyboard key: whatever key the
// player has bound, in capitals and digits.
bool KeyCap(std::string_view label, Bytes& out) {
  static constexpr unsigned char kFont[36][7]{
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F},
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x13,0x11,0x0F},
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11},
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11},
    {0x11,0x11,0x19,0x15,0x13,0x11,0x11},
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D},
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E},
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A},
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04},
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}};
  std::string text;
  for (const char c : label.substr(0, 5))
    if (std::isalnum(static_cast<unsigned char>(c))) text += char(std::toupper(static_cast<unsigned char>(c)));
  if (text.empty()) return false;
  constexpr int kSide = 96;
  Bytes pixels(kSide * kSide * 4, 0);
  const auto put = [&](int x, int y, unsigned char shade) {
    auto* p = &pixels[std::size_t(y * kSide + x) * 4];
    p[0] = p[1] = p[2] = shade;
    p[3] = 255;
  };
  const auto inside = [](int x, int y, int inset) {  // a square with rounded corners
    constexpr int kRound = 14;
    const int low = inset + kRound, high = kSide - 1 - inset - kRound;
    if (x < inset || y < inset || x >= kSide - inset || y >= kSide - inset) return false;
    const int dx = x < low ? low - x : x > high ? x - high : 0, dy = y < low ? low - y : y > high ? y - high : 0;
    return dx * dx + dy * dy <= kRound * kRound;
  };
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < kSide; ++x)
      if (inside(x, y, 4)) put(x, y, inside(x, y, 10) ? 236 : 70);
  const int wide = int(text.size()) * 6 - 1, cell = std::min(8, 68 / wide);
  const int left = (kSide - wide * cell) / 2, top = (kSide - 7 * cell) / 2;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const auto& glyph = kFont[std::isdigit(static_cast<unsigned char>(text[i])) ? 26 + text[i] - '0' : text[i] - 'A'];
    for (int row = 0; row < 7 * cell; ++row)
      for (int col = 0; col < 5 * cell; ++col)
        if (glyph[row / cell] & (16 >> (col / cell))) put(left + int(i) * 6 * cell + col, top + row, 30);
  }
  return Encode(pixels.data(), kSide, kSide, out);
}

// The key bound to one of the prompts with no keyboard picture, from "keyboard|X|Y|LT|RT"; empty for others.
std::string_view BoundKey(std::string_view name, std::string_view prompts) {
  if (!prompts.starts_with("keyboard|")) return {};
  static constexpr std::string_view kNames[]{"Images\\X360\\X.png", "Images\\X360\\Y.png",
                                             "Images\\X360\\LT.png", "Images\\X360\\RT.png"};
  auto rest = prompts.substr(9);
  for (const auto wanted : kNames) {
    const auto bar = rest.find('|');
    if (name == wanted) return rest.substr(0, bar);
    rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
  }
  return {};
}

// `png` drawn at the size of `slot`, so the game lays its text out as before.
bool Fit(std::span<const std::uint8_t> png, const unsigned char* slot, int slot_size, Bytes& out) {
  int w = 0, h = 0, n = 0, to_w = 0, to_h = 0;
  if (!stbi_info_from_memory(slot, slot_size, &to_w, &to_h, &n)) return false;
  auto* from = stbi_load_from_memory(png.data(), int(png.size()), &w, &h, &n, 4);
  if (!from) return false;
  Bytes to(std::size_t(to_w) * to_h * 4);
  for (int y = 0; y < to_h; ++y)
    for (int x = 0; x < to_w; ++x) {
      float sum[4]{};
      const int x0 = x * w / to_w, x1 = std::max(x0 + 1, (x + 1) * w / to_w);
      const int y0 = y * h / to_h, y1 = std::max(y0 + 1, (y + 1) * h / to_h);
      for (int sy = y0; sy < y1; ++sy)
        for (int sx = x0; sx < x1; ++sx) {
          const auto* p = from + (std::size_t(sy) * w + sx) * 4;
          for (int c = 0; c < 3; ++c) sum[c] += p[c] * p[3] / 255.f;
          sum[3] += p[3];
        }
      auto* p = &to[(std::size_t(y) * to_w + x) * 4];
      const float cells = float((x1 - x0) * (y1 - y0));
      for (int c = 0; c < 3; ++c) p[c] = static_cast<unsigned char>(sum[3] > 0 ? std::min(255.f, sum[c] * 255.f / sum[3]) : 0);
      p[3] = static_cast<unsigned char>(sum[3] / cells);
    }
  stbi_image_free(from);
  return Encode(to.data(), to_w, to_h, out);
}

// The lobby's empty slots name the Xbox 360 controller; players have all kinds. Changed in place, keeping
// every size: what is left over goes after the closing tag, between the language file's elements.
bool NameAnyController(Bytes& d) {
  struct Text { std::string_view game, shown; };
  static constexpr Text kTexts[]{
      {"Insert\\nXbox 360\\nController</String>", "Connect a\\nController</String>"},
      {"Ins\xC3\xA9rer\\nmanette\\nXbox 360</String>", "Brancher\\nune manette</String>"},
      {"Xbox 360 \\nController \\nanschlie\xC3\x9F" "en</String>", "Controller \\nanschlie\xC3\x9F" "en</String>"},
      {"Inserisci il\\nController\\nXbox 360</String>", "Collega un\\nController</String>"},
      {"Conecta el\\nmando\\nXBOX 360</String>", "Conecta un\\nmando</String>"},
      {"Xbox 360\\n\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x88\xE3\x83\xAD\xE3\x83\xBC\xE3\x83\xA9\xE3\x83\xBC\\n\xE3\x81\xAE\xE6\x8C\xBF\xE5\x85\xA5</String>", "\xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x88\xE3\x83\xAD\xE3\x83\xBC\xE3\x83\xA9\xE3\x83\xBC\\n\xE3\x82\x92\xE6\x8E\xA5\xE7\xB6\x9A</String>"},
      {"Xbox 360\\n\xEC\xBB\xA8\xED\x8A\xB8\xEB\xA1\xA4\xEB\x9F\xAC\\n\xEC\x82\xBD\xEC\x9E\x85</String>", "\xEC\xBB\xA8\xED\x8A\xB8\xEB\xA1\xA4\xEB\x9F\xAC\\n\xEC\x97\xB0\xEA\xB2\xB0</String>"}};
  bool changed = false;
  for (const auto& text : kTexts) {
    for (auto at = d.begin();;) {
      at = std::search(at, d.end(), text.game.begin(), text.game.end(),
                       [](unsigned char a, char b) { return a == static_cast<unsigned char>(b); });
      if (at == d.end()) break;
      std::fill_n(at, text.game.size(), static_cast<unsigned char>(' '));
      std::copy(text.shown.begin(), text.shown.end(), at);
      at += text.game.size();
      changed = true;
    }
  }
  return changed;
}

// Two key caps, A and D, side by side: the Change Mode picture (left and right) while on a keyboard.
bool MoveKeys(int w, int h, std::string_view prompts, Bytes& out) {
  // "keyboard|X|Y|LT|RT|left|right": the last two are the move keys as this keyboard names them.
  std::string keys[2]{"A", "D"};
  if (const auto last = prompts.rfind('|'); last != std::string_view::npos) {
    const auto before = prompts.rfind('|', last - 1);
    if (before != std::string_view::npos && std::count(prompts.begin(), prompts.end(), '|') >= 6) {
      keys[0] = std::string(prompts.substr(before + 1, last - before - 1));
      keys[1] = std::string(prompts.substr(last + 1));
    }
  }
  Bytes to(std::size_t(w) * h * 4, 0);
  const int side = std::min(w / 2, h);
  for (int n = 0; n < 2; ++n) {
    Bytes png;
    int cw = 0, ch = 0, c = 0;
    if (!KeyCap(keys[n], png)) return false;
    auto* cap = stbi_load_from_memory(png.data(), int(png.size()), &cw, &ch, &c, 4);
    if (!cap) return false;
    const int left = n ? w - side : 0, top = (h - side) / 2;
    for (int y = 0; y < side; ++y)
      for (int x = 0; x < side; ++x) {
        float sum[4]{};
        const int x0 = x * cw / side, x1 = (x + 1) * cw / side, y0 = y * ch / side, y1 = (y + 1) * ch / side;
        for (int sy = y0; sy < y1; ++sy)
          for (int sx = x0; sx < x1; ++sx) {
            const auto* p = cap + (std::size_t(sy) * cw + sx) * 4;
            for (int i = 0; i < 3; ++i) sum[i] += p[i] * p[3] / 255.f;
            sum[3] += p[3];
          }
        auto* p = &to[(std::size_t(top + y) * w + left + x) * 4];
        for (int i = 0; i < 3; ++i) p[i] = static_cast<unsigned char>(sum[3] > 0 ? std::min(255.f, sum[i] * 255.f / sum[3]) : 0);
        p[3] = static_cast<unsigned char>(sum[3] / float((x1 - x0) * (y1 - y0)));
      }
    stbi_image_free(cap);
  }
  return Encode(to.data(), w, h, out);
}

constexpr std::string_view kLeftRight = "Images\\X360\\dpad_left_right.png";
constexpr std::string_view kPadCross = "Images\\X360\\dpad.png";

// The four arrow keys, as they sit on a keyboard: the d-pad picture ("navigate menus") while on one.
bool ArrowKeys(int w, int h, Bytes& out) {
  Bytes to(std::size_t(w) * h * 4, 0);
  const int key = std::min(w / 3, h / 2), left = (w - 3 * key) / 2, top = (h - 2 * key) / 2;
  const std::pair<int, int> places[]{{1, 0}, {0, 1}, {1, 1}, {2, 1}};
  for (const auto& [column, row] : places)
    for (int y = 0; y < key - 1; ++y)
      for (int x = 0; x < key - 1; ++x) {
        auto* p = &to[(std::size_t(top + row * key + y) * w + left + column * key + x) * 4];
        p[0] = p[1] = p[2] = 236;
        p[3] = 255;
      }
  return Encode(to.data(), w, h, out);
}

// XPR2: magic, header size, data size, count, then {type, offset, size, name offset}; offsets are from byte 12.
// The port's own credits, ahead of the game's in every language: the same words as on the main menu.
bool AddCredits(Bytes& xml) {
  static constexpr std::string_view kOurs =
      "<h>Xbox 360 Recompilation of Heavy Weapon</h>\r\n"
      "<l>Created By: Blashted &lt;3</l>\r\n<b></b>\r\n"
      "<l>Special thanks to the ReXGlue &amp;</l>\r\n<l>RexLiveless projects and the</l>\r\n"
      "<l>RecompLauncher team.</l>\r\n<b></b>\r\n<b></b>\r\n\r\n";
  const auto at = std::string_view(reinterpret_cast<const char*>(xml.data()), xml.size()).find("<h>");
  if (at == std::string_view::npos) return false;
  xml.insert(xml.begin() + std::ptrdiff_t(at), kOurs.begin(), kOurs.end());
  return true;
}

bool Rebuild(Bytes& d, bool mute, const Mods& mods, std::string_view prompts) {
  if (d.size() < 16 || std::memcmp(d.data(), "XPR2", 4) || Big(d, 8) != 0) return false;
  const std::uint32_t count = Big(d, 12);
  if (count > 100000 || 16 + std::size_t(count) * 16 > d.size()) return false;
  bool changed = NameAnyController(d);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::size_t entry = 16 + std::size_t(i) * 16;
    const std::size_t at = 12 + std::size_t(Big(d, entry + 4)), size = Big(d, entry + 8);
    const std::size_t name_at = 12 + std::size_t(Big(d, entry + 12));
    if (at + size > d.size() || name_at >= d.size()) return false;
    const char* text = reinterpret_cast<const char*>(d.data() + name_at);
    const std::string_view name(text, strnlen(text, d.size() - name_at));
    // New contents go at the end; the table points at them.
    const auto replace = [&](const Bytes& with) {
      while (d.size() % 4) d.push_back(0);
      const std::size_t moved = d.size();
      d.insert(d.end(), with.begin(), with.end());
      Put(d, entry + 4, std::uint32_t(moved - 12));
      Put(d, entry + 8, std::uint32_t(with.size()));
      changed = true;
    };
    if (const auto mod = mods.find(Key(std::string(name))); mod != mods.end()) {
      std::ifstream in(mod->second, std::ios::binary);
      replace(Bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    } else if (name.ends_with("\\credits.xml")) {
      Bytes xml(d.data() + at, d.data() + at + size);
      if (AddCredits(xml)) replace(xml);
    } else if (mute && name.starts_with("Music\\") && name.ends_with(".it") && size > 0x32 &&
        !std::memcmp(d.data() + at, "IMPM", 4)) {
      d[at + 0x30] = 0;  // Impulse Tracker global volume
      d[at + 0x31] = 0;  // and mix volume
      changed = true;
    } else if (name == kLeftRight && prompts.starts_with("keyboard")) {
      Bytes png;
      int w = 0, h = 0, c = 0;
      if (stbi_info_from_memory(d.data() + at, int(size), &w, &h, &c) && MoveKeys(w, h, prompts, png)) replace(png);
    } else if (name == kPadCross && prompts.starts_with("keyboard")) {
      Bytes png;
      int w = 0, h = 0, c = 0;
      if (stbi_info_from_memory(d.data() + at, int(size), &w, &h, &c) && ArrowKeys(w, h, png)) replace(png);
    } else if (const auto bound = BoundKey(name, prompts); !bound.empty()) {
      Bytes cap, png;
      if (KeyCap(bound, cap) && Fit(cap, d.data() + at, int(size), png)) replace(png);
    } else if (const auto prompt = Prompt(name, prompts.substr(0, prompts.find('|'))); !prompt.empty()) {
      Bytes png;
      if (Fit(prompt, d.data() + at, int(size), png)) replace(png);
    }
  }
  if (changed) Put(d, 4, std::uint32_t(d.size() - 12));
  return changed;
}

bool Copy(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
  return !ec;
}
}  // namespace

fs::path Prepare(const fs::path& game, const fs::path& cache, bool mute, const fs::path& mod_folder,
                 std::string_view prompts) {
  try {
    std::string signature;
    const auto mods = FindMods(mod_folder, game, signature);
    const auto whole = std::ranges::find_if(mods, [](const auto& m) { return m.first.ends_with("resources.xpr"); });
    const auto source = whole != mods.end() ? whole->second : game / "resources" / "resources.xpr";
    const std::string key = std::string(mute ? "music-" : "-") + std::string(prompts) + "-plain3 " +
                            std::to_string(fs::file_size(source)) + " " + std::to_string(std::hash<std::string>{}(signature));
    const auto folder = cache / "overlay";
    const auto stamp = cache / "overlay-made-for.txt";
    std::string made;
    std::getline(std::ifstream(stamp), made);
    if (made == key && fs::is_directory(folder)) return folder;

    fs::remove(stamp);
    fs::remove_all(folder);
    fs::create_directories(folder);
    // Mod files that replace whole game files.
    for (const auto& [name, file] : mods)
      if (fs::exists(game / rex::string::to_path(name)) && !Copy(file, folder / rex::string::to_path(name))) return {};
    std::ifstream in(source, std::ios::binary);
    Bytes data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (Rebuild(data, mute, mods, prompts)) {
      fs::create_directories(folder / "resources");
      std::ofstream out(folder / "resources" / "resources.xpr", std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
      out.close();
      if (!out) {
        fs::remove_all(folder);  // a full disk must not leave half a file over the game
        return {};
      }
    }
    std::ofstream(stamp) << key;
    return folder;
  } catch (const std::exception&) {
    return {};
  }
}

const std::vector<ModFile>& ModReport() { return mod_report; }

std::vector<std::vector<unsigned char>> PromptPictures(const fs::path& game, std::string_view prompts) {
  static constexpr std::string_view kNames[]{"A", "B", "X", "Y", "LT", "RT", "dpad_left_right", "dpad"};
  std::ifstream in(game / "resources" / "resources.xpr", std::ios::binary);
  const Bytes d{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  std::vector<std::vector<unsigned char>> pictures(std::size(kNames));
  if (d.size() < 16 || std::memcmp(d.data(), "XPR2", 4)) return {};
  for (std::uint32_t i = 0; i < Big(d, 12) && 32 + std::size_t(i) * 16 <= d.size(); ++i) {
    const std::size_t entry = 16 + std::size_t(i) * 16;
    const std::size_t at = 12 + std::size_t(Big(d, entry + 4)), size = Big(d, entry + 8);
    const std::size_t name_at = 12 + std::size_t(Big(d, entry + 12));
    if (at + size > d.size() || name_at >= d.size()) return {};
    const char* text = reinterpret_cast<const char*>(d.data() + name_at);
    const std::string_view name(text, strnlen(text, d.size() - name_at));
    for (std::size_t n = 0; n < std::size(kNames); ++n) {
      if (name != "Images\\X360\\" + std::string(kNames[n]) + ".png") continue;
      Bytes png(d.begin() + std::ptrdiff_t(at), d.begin() + std::ptrdiff_t(at + size)), cap, fitted;
      if (name == kLeftRight && prompts.starts_with("keyboard")) {
        if (MoveKeys(32, 21, prompts, fitted)) png = fitted;
      } else if (name == kPadCross && prompts.starts_with("keyboard")) {
        if (ArrowKeys(21, 21, fitted)) png = fitted;
      } else if (const auto bound = BoundKey(name, prompts); !bound.empty()) {
        if (KeyCap(bound, cap) && Fit(cap, png.data(), int(png.size()), fitted)) png = fitted;
      } else if (const auto own = Prompt(name, prompts.substr(0, prompts.find('|'))); !own.empty()) {
        if (Fit(own, png.data(), int(png.size()), fitted)) png = fitted;
      }
      int w = 0, h = 0, c = 0;
      if (auto* pixels = stbi_load_from_memory(png.data(), int(png.size()), &w, &h, &c, 4)) {
        if (w == (name == kLeftRight ? 32 : 21) && h == 21) pictures[n].assign(pixels, pixels + std::size_t(w) * h * 4);
        stbi_image_free(pixels);
      }
    }
  }
  return pictures;
}

std::string ConnectedPrompts() {
  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return "xbox";
  std::string family = "keyboard";
  int count = 0;
  if (auto* ids = SDL_GetGamepads(&count)) {
    if (count > 0) {
      const auto vendor = SDL_GetGamepadVendorForID(ids[0]);
      switch (SDL_GetGamepadTypeForID(ids[0])) {
        case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: family = "playstation"; break;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
          family = "switch"; break;
        default: family = vendor == 0x28DE ? "steam" : "xbox";
      }
    }
    SDL_free(ids);
  }
  SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  return family;
}
}  // namespace heavy_weapon::skins
