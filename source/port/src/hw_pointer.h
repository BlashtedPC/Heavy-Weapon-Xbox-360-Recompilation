#pragma once
// What point and click in the game's menus needs from the program around the game.
#include <atomic>
#include <chrono>

namespace rex::hid {
class IInputSystem;
}

namespace heavy_weapon::pointer {
inline std::atomic<rex::hid::IInputSystem*> input{nullptr};  // set once the game has started
inline std::atomic<bool> usable{false};  // the window is in front and the Guide is closed
// When the mouse last had the battlefield to aim at; the crosshair shows only while this is fresh.
inline std::atomic<long long> aimed_at{0};
inline std::atomic<bool> pad{false};  // a controller is in use: no crosshair
inline long long Now() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace heavy_weapon::pointer
