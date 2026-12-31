#pragma once
// The game's button prompts change with whatever the player is using: keys or mouse, or the kind of controller.
// The game loads each prompt picture once, as plain ARGB, 21 high (21 or 32 wide), with rows 256 bytes apart, so the port finds them in
// the console's memory and redraws them there.
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>

#include <SDL3/SDL_gamepad.h>
#include <rex/hid/input_system.h>
#include "hw_pointer.h"
#include <rex/logging/log_category.h>

#include "../host/career/hw_skins.h"

namespace heavy_weapon::live_prompts {
using Pictures = std::vector<std::vector<unsigned char>>;
constexpr int kSide = 21, kPitch = 256;

struct State {
  std::map<std::string, Pictures> families;  // "keyboard", "xbox", "playstation", "switch", "steam"
  std::string shown, wanted;
  std::vector<std::uint8_t*> at = std::vector<std::uint8_t*>(7, nullptr);
  std::chrono::steady_clock::time_point searched{};
  bool on = false;
};
inline State state;

// Before the game starts. `loaded` is the family its files were made with; `keyboard` carries the bound keys.
inline void Start(const std::filesystem::path& game, const std::string& loaded, const std::string& keyboard) {
  for (const auto& family : {keyboard, std::string("xbox"), std::string("playstation"), std::string("switch"), std::string("steam")}) {
    const auto pictures = skins::PromptPictures(game, family);
    if (pictures.empty()) return;
    state.families[family.substr(0, family.find('|'))] = pictures;
  }
  state.shown = state.wanted = loaded.substr(0, loaded.find('|'));
  state.on = true;
}

// All are kSide high; the left-and-right one is wider.
inline int Width(const std::vector<unsigned char>& rgba) { return int(rgba.size() / (kSide * 4)); }

// Whether the picture at `at` is the one shown now.
inline bool Is(const std::uint8_t* at, const std::vector<unsigned char>& rgba) {
  const int width = Width(rgba);
  for (int y = 0; y < kSide; ++y)
    for (int x = 0; x < width; ++x) {
      const auto* want = &rgba[std::size_t(y * width + x) * 4];
      const auto* have = at + y * kPitch + x * 4;
      if (have[0] != want[3] || (want[3] && std::memcmp(have + 1, want, 3))) return false;
    }
  return true;
}

// The prompts' places, looked for in the 512 MB of console memory.
inline void Find(std::uint8_t* base) {
  const auto& pictures = state.families[state.shown];
  struct Mark { std::size_t picture; int offset; std::uint8_t bytes[16]; };
  std::vector<Mark> marks;
  for (std::size_t n = 0; n < pictures.size(); ++n) {
    if (state.at[n] || pictures[n].empty()) continue;
    // The most opaque, most varied four pixels of the picture, as they lie in memory.
    int best = -1, place = 0;
    const int width = Width(pictures[n]);
    for (int y = 0; y < kSide; ++y)
      for (int x = 0; x + 4 <= width; ++x) {
        int score = 0;
        for (int i = 0; i < 4; ++i) {
          const auto* p = &pictures[n][std::size_t(y * width + x + i) * 4];
          score += p[3] * 4 + (i && std::memcmp(p, p - 4, 3) ? 1000 : 0);
        }
        if (score > best) best = score, place = y * width + x;
      }
    Mark mark{n, place / width * kPitch + place % width * 4, {}};
    for (int i = 0; i < 4; ++i) {
      const auto* p = &pictures[n][std::size_t(place + i) * 4];
      const std::uint8_t argb[4]{p[3], p[0], p[1], p[2]};
      std::memcpy(mark.bytes + i * 4, argb, 4);
    }
    marks.push_back(mark);
  }
  auto* from = base + 0xA0000000ull;
  auto* const to = base + 0xC0000000ull;
  MEMORY_BASIC_INFORMATION region{};
  while (from < to && !marks.empty() && VirtualQuery(from, &region, sizeof(region))) {
    auto* const end = static_cast<std::uint8_t*>(region.BaseAddress) + region.RegionSize;
    if (region.State == MEM_COMMIT && !(region.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
      // Textures start on a 256 byte line, so a mark sits at a fixed offset into one.
      for (auto* line = from; line + kPitch * kSide <= end && line < to; line += kPitch)
        for (std::size_t m = 0; m < marks.size();) {
          const auto& mark = marks[m];
          if (std::memcmp(line + mark.offset, mark.bytes, 16) == 0 && Is(line, pictures[mark.picture])) {
            state.at[mark.picture] = line;
            marks.erase(marks.begin() + std::ptrdiff_t(m));
          } else {
            ++m;
          }
        }
    }
    from = end;
  }
}

inline void Draw(std::uint8_t* base) {
  if (std::chrono::steady_clock::now() - state.searched > std::chrono::seconds(3)) {
    state.searched = std::chrono::steady_clock::now();
    Find(base);
  }
  const auto& now = state.families[state.shown];
  const auto& next = state.families[state.wanted];
  int drawn = 0;
  for (std::size_t n = 0; n < state.at.size(); ++n) {
    auto* at = state.at[n];
    if (!at || next[n].empty() || !Is(at, now[n])) {
      state.at[n] = nullptr;  // not there (any more); looked for again
      continue;
    }
    const int width = Width(next[n]);
    for (int y = 0; y < kSide; ++y)
      for (int x = 0; x < width; ++x) {
        const auto* p = &next[n][std::size_t(y * width + x) * 4];
        const std::uint8_t argb[4]{p[3], p[0], p[1], p[2]};
        // The same memory appears three times; the graphics cache watches for writes through only one of
        // those views, so write through each.
        for (const std::size_t view : {std::size_t(0), std::size_t(0x20000000), std::size_t(0x3FFFF000)})
          std::memcpy(at + view + y * kPitch + x * 4, argb, 4);
      }
    ++drawn;
  }
  if (drawn) {
    REXSYS_INFO("Heavy Weapon prompts: {} ({} pictures)", state.wanted, drawn);
    state.shown = state.wanted;
  }
}

inline std::string PadFamily(SDL_Gamepad* pad) {
  switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return "playstation";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "switch";
    default: return SDL_GetGamepadVendor(pad) == 0x28DE ? "steam" : "xbox";
  }
}

// The controller the game reads has something held. Some controllers reach the game without SDL
// (XInput), so this is noted as well as what SDL shows. The keyboard also appears as a controller, so a
// key held down counts as the keyboard.
inline bool pad_read = false;
inline void Pad(bool held) { pad_read = held; }

// Once per controller or key read.
inline void Follow(std::uint8_t* base, rex::hid::IInputSystem* input) {
  if (!state.on || !input) return;
  static float x = -1, y = -1;
  const auto pointer = input->GetPointer();
  const bool moved = pointer.has_position && x >= 0 && (pointer.x != x || pointer.y != y);
  if (pointer.has_position) x = pointer.x, y = pointer.y;
  const bool typing = input->IsAnyKeyDown() || input->IsAnyButtonDown();
  static std::chrono::steady_clock::time_point typed{};
  if (typing) typed = std::chrono::steady_clock::now();
  // A controller being plugged in (or there at the start) shows its own buttons at once, without
  // waiting for a press; keys and mouse take over while they are the ones in use.
  static std::string connected = "?";
  std::string now_connected;
  int count = 0;
  if (auto* ids = SDL_GetGamepads(&count)) {
    for (int i = 0; i < count; ++i) {
      auto* pad = SDL_GetGamepadFromID(ids[i]);
      if (!pad) continue;
      if (now_connected.empty()) now_connected = PadFamily(pad);
      bool used = false;
      for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && !used; ++b) used = SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
      for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT && !used; ++a) used = std::abs(int(SDL_GetGamepadAxis(pad, SDL_GamepadAxis(a)))) > 16000;
      if (used) state.wanted = PadFamily(pad);
    }
    SDL_free(ids);
  }
  if (now_connected != connected) {
    connected = now_connected;
    state.wanted = connected.empty() ? "keyboard" : connected;
  }
  if (moved || typing) state.wanted = "keyboard";
  if (pad_read && std::chrono::steady_clock::now() - typed > std::chrono::milliseconds(500) && state.wanted == "keyboard")
    state.wanted = "xbox";
  if (state.wanted != state.shown) Draw(base);
}
// True once a controller was the last thing used; false for keys and mouse, and when prompts are fixed.
inline bool UsingPad() { return state.on && !state.wanted.empty() && state.wanted != "keyboard"; }
}  // namespace heavy_weapon::live_prompts
