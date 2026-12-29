#pragma once
// What the running game is doing, read from its own memory. Read only.
#include <cstdint>
#include <optional>
#include <cstdlib>
#include <rex/kernel/memory_view.h>

namespace heavy_weapon::signals {
// A big-endian word of the running game, nothing when the address isn't readable.
inline std::optional<std::uint32_t> Word(std::uint32_t address) {
  const auto* p = rex::kernel::detail::TryGuestPointer<const std::uint32_t>(address);
  if (!p) return {};
  return _byteswap_ulong(*p);
}
struct State {
  bool known = false;    // false: the game's board was not found
  bool menu = false;     // the main menu is up
  bool lobby = false;    // a mode's waiting screen, with the tank squares
  bool playing = false;  // a mission or survival is on screen
  std::int64_t score = 0;
  int lives = 0, mode = 0, players = 0;
  int mission = 0;       // mission mode: how many missions come before this one
};
State Read();
// The game's own sound numbers. It counts a number down for a moment after playing one.
enum class Sound : std::uint32_t { kTankDestroyed = 10, kLevelComplete = 58, kDanger = 61, kAirRaid = 69 };
bool Heard(Sound sound);
}
