#pragma once
// What point and click in the game's menus needs from the program around the game.
#include <atomic>

namespace rex::hid {
class IInputSystem;
}

namespace heavy_weapon::pointer {
inline std::atomic<rex::hid::IInputSystem*> input{nullptr};  // set once the game has started
inline std::atomic<bool> usable{false};  // the window is in front and the Guide is closed
}  // namespace heavy_weapon::pointer
