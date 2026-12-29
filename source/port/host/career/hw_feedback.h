#pragma once
// Controller extras through SDL: Wii Remote and GameCube support, red light bar when
// hit, impulse and adaptive triggers while firing.
#include <SDL3/SDL.h>
#include <chrono>
#include <cstdlib>

namespace heavy_weapon::feedback {
inline bool& Enabled() {
  static bool on = true;
  return on;
}
// Before the input driver starts: SDL leaves these families off unless asked.
inline void EnableControllerFamilies() {
  for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI_WII, SDL_HINT_JOYSTICK_HIDAPI_GAMECUBE,
                           SDL_HINT_JOYSTICK_HIDAPI_STEAM, SDL_HINT_JOYSTICK_ENHANCED_REPORTS})
    SDL_SetHint(hint, "1");
}

inline void AdaptiveTriggers(SDL_Gamepad* pad, bool on) {
  if (SDL_GetGamepadType(pad) != SDL_GAMEPAD_TYPE_PS5) return;
  Uint8 report[47]{};
  report[0] = 0x04 | 0x08;  // set both trigger effects
  for (int offset : {10, 21}) {
    report[offset] = on ? 0x01 : 0x05;  // steady resistance, or off
    report[offset + 1] = 60;
    report[offset + 2] = 90;
  }
  SDL_SendGamepadEffect(pad, report, sizeof report);
}

// Once a frame on the UI thread. `playing`: a mission or survival is running; `hit`: a tank was just lost.
// `raid`: the air raid siren or a boss warning has just sounded.
inline void Update(bool playing, bool hit, bool raid) {
  using clock = std::chrono::steady_clock;
  static clock::time_point red_until{}, next{};
  static bool was_playing = false, was_red = false, was_yellow = false;
  if (!Enabled() && !was_playing) return;
  const bool active = playing && Enabled();
  const auto now = clock::now();
  if (hit && active) red_until = now + std::chrono::seconds(2);
  const bool red = now < red_until;
  const bool changed = active != was_playing || red != was_red || (active && raid) != was_yellow;
  if (!changed && now < next) return;
  next = now + std::chrono::milliseconds(100);
  was_playing = active;
  was_red = red;
  was_yellow = active && raid;
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  for (int i = 0; ids && i < count; ++i) {
    SDL_Gamepad* pad = SDL_GetGamepadFromID(ids[i]);
    if (!pad) continue;
    if (changed) {
      if (red)
        SDL_SetGamepadLED(pad, 255, 0, 0);
      else if (was_yellow)
        SDL_SetGamepadLED(pad, 255, 160, 0);
      else
        SDL_SetGamepadLED(pad, 0, 64, 0);
      AdaptiveTriggers(pad, active);
      if (red && hit) SDL_RumbleGamepad(pad, 0xC000, 0x8000, 350);
    }
    const bool firing = active && (std::abs(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX)) > 12000 ||
                                   std::abs(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)) > 12000 ||
                                   SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000);
    if (firing) SDL_RumbleGamepadTriggers(pad, 0, 0x2800, 150);
  }
  SDL_free(ids);
}
}
