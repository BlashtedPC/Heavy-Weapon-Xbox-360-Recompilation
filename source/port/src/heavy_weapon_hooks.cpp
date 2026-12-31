// heavy_weapon - ReXGlue Recompiled Project
//
// Point and click in the game's own menus. The game has no mouse support, so each time it reads the
// first controller the button under the pointer is given focus through the game's own focus function.

#include "generated/default/heavy_weapon_funcs.h"
#include "hw_pointer.h"
#include "hw_live_prompts.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <deque>
#include <cmath>
#include <cstdlib>

#include <rex/hid/input_system.h>
#include "../host/guide/guide-source/include/rexglue_guide/guide.h"

namespace rexglue_guide::stats { void ClickBoardRow(int row); }
namespace heavy_weapon { bool SkipIntro(); }

namespace {
constexpr std::uint32_t kApp = 0x827A5640;  // pointer to the running game
constexpr std::uint32_t kAppWidgets = 744;  // its widget manager
constexpr std::uint32_t kFocus = 68;        // the manager's focused widget
constexpr std::uint32_t kRect = 8;          // x, y, width, height in the menu's 640x480 layout
constexpr std::uint32_t kParent = 36;
constexpr std::uint32_t kPrevious = 64, kNext = 68;  // where up and down lead
constexpr std::uint32_t kName = 80, kPictureShown = 244;
constexpr std::uint32_t kChildren = 44;            // the manager's list of widgets
constexpr std::uint32_t kDialogButton = 0x82010D00;  // GO, MAIN, YES, NO and the like

std::uint32_t Word(const std::uint8_t* base, std::uint32_t address) {
  // Only the game's heaps and image hold what is read here.
  if (address < 0x40000000 || address >= 0x90000000 || (address & 3)) return 0;
  return _byteswap_ulong(*reinterpret_cast<const std::uint32_t*>(base + address));
}

// Where a widget sits in the menu layout; false when it is not on the manager's screen.
bool Place(const std::uint8_t* base, std::uint32_t widget, std::uint32_t manager, std::int32_t& x, std::int32_t& y) {
  x = y = 0;
  for (int depth = 0; widget && depth < 8; ++depth, widget = Word(base, widget + kParent)) {
    if (widget == manager) return true;
    x += std::int32_t(Word(base, widget + kRect));
    y += std::int32_t(Word(base, widget + kRect + 4));
  }
  return false;
}

// Calls the game's function at a guest address (a virtual method read from an object).
void Call(PPCContext& ctx, std::uint8_t* base, std::uint32_t function) { REX_CALL_INDIRECT_FUNC(function); }

// The mouse's button presses. The game's menus listen for key presses (XamInputGetKeystroke) and a few screens
// read the controller's state, so a press goes to both. Only the game's main thread gets here.
constexpr std::uint16_t kKeyA = 0x5800, kKeyB = 0x5801, kKeyX = 0x5802, kKeyY = 0x5803, kKeyLT = 0x5806, kKeyRT = 0x5807, kKeyUp = 0x5810, kKeyDown = 0x5811, kKeyLeft = 0x5812, kKeyRight = 0x5813;
std::deque<std::pair<std::uint16_t, std::uint16_t>> keys;  // virtual key, 1 = down, 2 = up
std::uint16_t held = 0;                                    // XINPUT_GAMEPAD buttons
int held_trigger = 0;                                      // where in the state the pulled trigger is
std::chrono::steady_clock::time_point held_until{};
void Press(std::uint16_t key) {
  keys.push_back({key, 1});
  keys.push_back({key, 2});
}
// Holds the pressed button in the controller's state as its key press is handed to the game.
void Hold(std::uint16_t key) {
  switch (key) {  // the XINPUT_GAMEPAD button; the triggers are handled where the state is written
    case kKeyA: held = 0x1000; break;
    case kKeyB: held = 0x2000; break;
    case kKeyX: held = 0x4000; break;
    case kKeyY: held = 0x8000; break;
    case kKeyUp: case kKeyDown: case kKeyLeft: case kKeyRight: held = std::uint16_t(1 << (key - kKeyUp)); break;
    default: held = 0;
  }
  held_trigger = key == kKeyLT ? 6 : key == kKeyRT ? 7 : 0;
  held_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(60);
}

// The game's sliders (Music, Sound) and check boxes (Enable Hints, "Do not show this screen at startup") take no
// d-pad focus, so the mouse works them through their own setters. True while the mouse is on one.
constexpr std::uint32_t kSlider = 0x820442a8;   // value double +80, listener +72, id +88
constexpr std::uint32_t kCheckBox = 0x82044200;  // ticked byte +80
bool Controls(PPCContext& ctx, std::uint8_t* base, std::uint32_t manager, double px, double py, bool pressed, bool down) {
  static std::uint32_t dragging = 0;
  std::uint32_t over = 0;
  // Depth first in drawing order, so what lies on top is seen last. The controls are inside a dialog.
  const auto walk = [&](const auto& self, std::uint32_t parent, int depth) -> void {
    const auto head = Word(base, parent + kChildren);
    for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
      const auto widget = Word(base, node + 8);
      const auto type = Word(base, widget);
      const auto x = std::int32_t(Word(base, widget + kRect)), y = std::int32_t(Word(base, widget + kRect + 4));
      const auto w = std::int32_t(Word(base, widget + kRect + 8)), h = std::int32_t(Word(base, widget + kRect + 12));
      if (w >= 640 && h >= 480) over = 0;  // a whole screen lies over what came before
      if ((type == kSlider || type == kCheckBox) && px >= x && px < x + w && py >= y && py < y + h) over = widget;
      if (depth < 4) self(self, widget, depth + 1);
    }
  };
  walk(walk, manager, 0);
  const auto value = [&](std::uint32_t slider) {
    const auto x = std::int32_t(Word(base, slider + kRect)), w = std::int32_t(Word(base, slider + kRect + 8));
    return std::clamp((px - x) / std::max(w, 1), 0.0, 1.0);
  };
  // The slider's listener is told the new value the way the game's own left and right presses tell it.
  const auto tell = [&](std::uint32_t slider, double v) {
    const auto listener = Word(base, slider + 72);
    const auto method = listener ? Word(base, Word(base, listener)) : 0;
    if (!method) return;
    PPCContext call = ctx;
    call.r3.u64 = listener;
    call.r4.u64 = Word(base, slider + 88);
    call.f1.f64 = v;
    Call(call, base, method);
  };
  if (dragging && (!down || Word(base, dragging) != kSlider)) dragging = 0;
  if (pressed && over && Word(base, over) == kSlider) dragging = over;
  if (dragging) {
    const auto v = value(dragging);
    const auto bits = std::bit_cast<std::uint64_t>(v);
    *reinterpret_cast<std::uint64_t*>(base + dragging + 80) = _byteswap_uint64(bits);
    tell(dragging, v);
  } else if (pressed && over && Word(base, over) == kCheckBox) {
    PPCContext call = ctx;
    call.r3.u64 = over;
    call.r4.u64 = base[over + 80] ? 0 : 1;
    call.r5.u64 = 1;  // tell the game, which saves the choice
    sub_8229BEB0(call, base);
  }
  return dragging || over;
}

// In a match the mouse aims: the left button fires from the tank towards the pointer (the game's right stick) and the
// right button drops a nuke (the right trigger). Driving stays on the keys.
void Aim(std::uint8_t* base, std::uint32_t state) {
  constexpr std::uint32_t kBoard = 0x82009f38, kTank = 0x8200BE80;
  constexpr std::uint32_t kAppBoard = 2628, kBoardTanks = 132, kTankX = 220;
  namespace pointer = heavy_weapon::pointer;
  auto* input = pointer::input.load();
  if (!input || !pointer::usable.load() || !state) return;
  const auto app = Word(base, kApp);
  const auto manager = app ? Word(base, app + kAppWidgets) : 0;
  const auto focus = manager ? Word(base, manager + kFocus) : 0;
  const auto board = app ? Word(base, app + kAppBoard) : 0;
  // Only while the battlefield itself has the focus: a pause menu is pointed at like any other.
  if (!focus || focus != board || Word(base, board) != kBoard) return;
  const auto at = input->GetPointer();
  if (!at.has_position || !at.window_width || !at.window_height) return;
  pointer::aimed_at = pointer::Now();  // in play: the system pointer is hidden
  pointer::pad = heavy_weapon::live_prompts::UsingPad();
  if (input->IsButtonDown(rex::MouseButton::kRight)) base[state + 7] = 0xFF;
  if (!input->IsButtonDown(rex::MouseButton::kLeft)) return;
  const auto tank = Word(base, Word(base, board + kBoardTanks));
  if (Word(base, tank) != kTank) return;
  const double scale = std::min(at.window_width / 1280.0, at.window_height / 720.0);
  const double sx = (at.x - (at.window_width - 1280 * scale) / 2) / scale;
  const double sy = (at.y - (at.window_height - 720 * scale) / 2) / scale;
  // The gun's pivot in the 1280x720 picture.
  const double dx = sx - (66 + 1.35 * std::int32_t(Word(base, tank + kTankX))), dy = std::max(610 - sy, 0.0);
  const double length = std::hypot(dx, dy);
  if (length < 1) return;
  const auto stick = [&](std::uint32_t at_byte, double value) {
    const auto v = std::uint16_t(std::int16_t(std::lround(value / length * 32767)));
    base[state + at_byte] = std::uint8_t(v >> 8);
    base[state + at_byte + 1] = std::uint8_t(v);
  };
  stick(12, dx);
  stick(14, dy);
}

// A prompt over a lobby ("Host game?") opens without taking the focus, which stays on the lobby's BACK behind it,
// so a controller cannot reach its buttons. Its first button is given the focus.
void FocusPrompt(PPCContext& ctx, std::uint8_t* base) {
  const auto app = Word(base, kApp);
  const auto manager = app ? Word(base, app + kAppWidgets) : 0;
  const auto focus = manager ? Word(base, manager + kFocus) : 0;
  if (!focus) return;
  const auto head = Word(base, manager + kChildren);
  bool lobby = false;
  std::uint32_t prompt = 0, first = 0;
  const auto rect = [&](std::uint32_t w, int i) { return std::int32_t(Word(base, w + kRect + 4 * i)); };
  const auto inside = [&](std::uint32_t w) {
    return rect(w, 0) >= rect(prompt, 0) && rect(w, 1) >= rect(prompt, 1) &&
           rect(w, 0) < rect(prompt, 0) + rect(prompt, 2) && rect(w, 1) < rect(prompt, 1) + rect(prompt, 3);
  };
  for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
    const auto widget = Word(base, node + 8);
    lobby |= Word(base, widget) == 0x82004b78;
    const auto w = rect(widget, 2), h = rect(widget, 3);
    if (w >= 250 && w < 640 && h >= 150 && h < 480) prompt = widget, first = 0;
    else if (prompt && !first && Word(base, widget) == kDialogButton && inside(widget)) first = widget;
  }
  if (!lobby || !first || focus == prompt || inside(focus) || Word(base, focus + kParent) == prompt) return;
  PPCContext call = ctx;
  call.r3.u64 = manager;
  call.r4.u64 = first;
  sub_8228D960(call, base);
}

// The leaderboards screen is one widget that only listens for buttons. X moves through its three filters, so the
// filter showing is followed from the X presses the game reads, to know how many a click on a tab needs.
constexpr std::uint32_t kLeaderboards = 0x82011fe8;
std::uint32_t board_screen = 0;
int board_filter = 0;  // Overall, Friends, My Score
void Leaderboards(double sx, double sy) {
  const auto inside = [&](double left, double right, double middle) {
    return sx >= left && sx < right && std::abs(sy - middle) <= 17;
  };
  if (inside(320, 420, 111)) Press(kKeyLT);
  if (inside(860, 960, 111)) Press(kKeyRT);
  if (inside(212, 1070, 148))
    for (int i = (std::min(int((sx - 212) / 286), 2) - board_filter + 3) % 3; i > 0; --i) Press(kKeyX);
  if (inside(245, 515, 651)) Press(kKeyY);
  if (inside(935, 1040, 651)) Press(kKeyB);
  // A player's line: ten to a page, 40.5 apart from 199 down. Y asks for the selected player's card, which
  // is swapped for the clicked one.
  if (sx >= 212 && sx < 1070 && sy >= 199 && sy < 604) {
    rexglue_guide::stats::ClickBoardRow(int((sy - 199) / 40.5));
    Press(kKeyY);
  }
}

// The custom match screen is one widget that only listens for buttons; its prompts are clickable.
constexpr std::uint32_t kCustomMatch = 0x82005bb0;
void CustomMatch(double sx, double sy, std::int32_t selected) {
  const auto inside = [&](double left, double right, double middle) {
    return sx >= left && sx < right && std::abs(sy - middle) <= 17;
  };
  if (inside(228, 450, 605)) Press(kKeyY);  // search again
  if (inside(228, 440, 651)) Press(kKeyX);  // create game
  if (inside(528, 765, 631)) Press(sx < 578 ? kKeyLeft : kKeyRight);  // change mode
  if (inside(870, 975, 651)) Press(kKeyB);
  if (inside(870, 1045, 605)) Press(kKeyA);  // join game
  // The games are 27 apart from 204 down. A click selects one (the list stops at its last game), and a click on
  // the selected one joins it.
  if (sx >= 212 && sx < 1070 && sy >= 204 && sy < 582 && selected >= 0 && selected < 64) {
    const int row = int((sy - 204) / 27);
    if (row == selected) Press(kKeyA);
    for (int i = row - selected; i > 0; --i) Press(kKeyDown);
    for (int i = selected - row; i > 0; --i) Press(kKeyUp);
  }
}

// The game lobby: four player slots and the map and mode rows take focus, but the d-pad skips the rows, so the
// mouse focuses them itself. True when the click was on one of them.
constexpr std::uint32_t kLobby = 0x82004b78, kPanelWidget = 0x82017c70;
bool Lobby(PPCContext& ctx, std::uint8_t* base, std::uint32_t manager, double sx, double sy) {
  bool lobby = false;
  std::array<std::uint32_t, 8> panels{};
  std::size_t count = 0;
  const auto head = Word(base, manager + kChildren);
  for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
    const auto widget = Word(base, node + 8);
    const auto w = Word(base, widget + kRect + 8), h = Word(base, widget + kRect + 12);
    if (w >= 250 && w < 640 && h >= 150 && h < 480) return false;  // a dialog covers the rows
    lobby |= Word(base, widget) == kLobby;
    if (Word(base, widget) == kPanelWidget && count < panels.size()) panels[count++] = widget;
  }
  if (!lobby) return false;
  std::uint32_t target = 0;
  std::uint16_t key = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const auto x = std::int32_t(Word(base, panels[i] + kRect)), y = std::int32_t(Word(base, panels[i] + kRect + 4));
    const double left = 208 + 1.35 * x;
    if (y == 37 && sx >= left && sx < left + 200 && sy >= 105 && sy < 305) target = panels[i], key = kKeyA;
    if (y == 199 && sy >= 322 && sy < 392 && (std::abs(sx - 393) <= 32 || std::abs(sx - 888) <= 32))
      target = panels[i], key = sx < 640 ? kKeyLeft : kKeyRight;
    if (y == 265 && sy >= 418 && sy < 468 && sx >= 365 && sx < 918) target = panels[i], key = sx < 640 ? kKeyLeft : kKeyRight;
  }
  if (!target) return false;
  PPCContext call = ctx;
  call.r3.u64 = manager;
  call.r4.u64 = target;
  sub_8228D960(call, base);
  Press(key);
  return true;
}

// The Armory between missions: three weapons a side around the description, MAIN and GO below. A weapon's
// picture is not where its rectangle is, so each is matched to its place on the screen by column and row. The
// blue arrows beside its number are A (more power) and B (less).
constexpr std::uint32_t kArmory = 0x82014C68, kWeapon = 0x820187C0;
std::chrono::steady_clock::time_point armory_seen{}, armory_typed{};  // on screen; a key below was last down
// The keyboard in the Armory: W or Up is more power, S or Down less, A/D or Left/Right the weapon before or
// after. The sticks those keys also stand for are kept from the game, or it would move at the same time.
std::uint32_t armory_weapon = 0;  // the last one chosen: the game moves to GO when the points run out
void ArmoryKeys(PPCContext& ctx, std::uint8_t* base, std::uint32_t manager, std::uint32_t state) {
  auto* input = heavy_weapon::pointer::input.load();
  if (!input || !heavy_weapon::pointer::usable.load()) return;
  using Key = rex::VirtualKey;
  const bool now[4]{input->IsKeyDown(Key::kW) || input->IsKeyDown(Key::kUp),
                    input->IsKeyDown(Key::kS) || input->IsKeyDown(Key::kDown),
                    input->IsKeyDown(Key::kA) || input->IsKeyDown(Key::kLeft),
                    input->IsKeyDown(Key::kD) || input->IsKeyDown(Key::kRight)};
  static bool was[4]{};
  constexpr std::uint16_t kPress[4]{kKeyA, kKeyB, kKeyUp, kKeyDown};
  const bool shift = input->IsKeyDown(Key::kLShift) || input->IsKeyDown(Key::kRShift);  // Shift+arrows: the d-pad
  bool any = false;
  for (int i = 0; i < 4; ++i) {
    any |= now[i];
    if (now[i] && !was[i] && !shift) {
      // More or less power goes to that weapon, wherever the game has moved to since.
      if (i < 2 && armory_weapon && Word(base, manager + kFocus) != armory_weapon) {
        PPCContext call = ctx;
        call.r3.u64 = manager;
        call.r4.u64 = armory_weapon;
        sub_8228D960(call, base);
      }
      Press(kPress[i]);
    }
    was[i] = now[i];
  }
  if (!any || shift) return;
  armory_typed = std::chrono::steady_clock::now();
  if (state) std::fill_n(base + state + 8, 8, std::uint8_t(0));
}
bool Armory(PPCContext& ctx, std::uint8_t* base, std::uint32_t manager, double sx, double sy, bool act,
            bool pressed) {
  const auto head = Word(base, manager + kChildren);
  bool armory = false;
  std::array<std::uint32_t, 16> parts{};
  std::size_t count = 0;
  for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
    const auto widget = Word(base, node + 8);
    const auto type = Word(base, widget);
    armory |= type == kArmory;
    const auto w = std::int32_t(Word(base, widget + kRect + 8)), h = std::int32_t(Word(base, widget + kRect + 12));
    if (w >= 250 && w < 640 && h >= 150 && h < 480) return false;  // a dialog is up
    if ((type == kWeapon || type == kDialogButton) && count < parts.size()) parts[count++] = widget;
  }
  if (!armory) return false;
  armory_seen = std::chrono::steady_clock::now();
  const auto focus = Word(base, manager + kFocus);
  if (focus && Word(base, focus) == kWeapon) armory_weapon = focus;
  else if (std::find(parts.begin(), parts.begin() + count, armory_weapon) == parts.begin() + count) armory_weapon = 0;
  const auto choose = [&](std::uint32_t widget) {
    if (widget == focus) return;
    PPCContext call = ctx;
    call.r3.u64 = manager;
    call.r4.u64 = widget;
    sub_8228D960(call, base);
  };
  for (std::size_t i = 0; i < count; ++i) {
    const auto part = parts[i];
    const auto x = std::int32_t(Word(base, part + kRect)), y = std::int32_t(Word(base, part + kRect + 4));
    if (Word(base, part) == kDialogButton) {
      const double left = 208 + 1.35 * x, top = 36 + 1.35 * y;
      if (act && sx >= left && sx < left + 165 && sy >= top && sy < top + 65) {
        choose(part);
        if (pressed) Press(kKeyA);
      }
      continue;
    }
    const bool right = x > 250;
    const int row = std::clamp((y - 61 + 54) / 108, 0, 2);
    const double middle = right ? (row == 1 ? 960 : 970) : (row == 1 ? 320 : 310), height = 172 + 145.5 * row;
    if (!act || std::abs(sx - middle) > 105 || std::abs(sy - height) > 66) continue;
    choose(part);
    const double arrows = middle + (right ? 52 : -50);  // beside the number, on the outer side
    if (pressed && std::abs(sx - arrows) <= 30 && std::abs(sy - height) >= 20)
      Press(sy < height ? kKeyA : kKeyB);
  }
  return true;  // nothing else here takes the pointer: a click on empty space presses nothing
}
void Point(PPCContext& ctx, std::uint8_t* base, std::uint32_t state) {
  namespace pointer = heavy_weapon::pointer;
  auto* input = pointer::input.load();
  if (!input || !pointer::usable.load()) return;
  const auto at = input->GetPointer();
  if (!at.has_position || !at.window_width || !at.window_height) return;
  const bool down = input->IsButtonDown(rex::MouseButton::kLeft);
  static float last_x = -1, last_y = -1;
  static bool was_down = false;
  const bool pressed = down && !was_down;
  const bool released = was_down && !down;
  const bool act = at.x != last_x || at.y != last_y || pressed;
  last_x = at.x;
  last_y = at.y;
  was_down = down;
  static bool was_right = false;
  const bool right = input->IsButtonDown(rex::MouseButton::kRight);
  const bool back = right && !was_right;
  was_right = right;
  if (!act && !down && !released && !back) return;

  const auto app = Word(base, kApp);
  const auto manager = app ? Word(base, app + kAppWidgets) : 0;
  const auto focus = manager ? Word(base, manager + kFocus) : 0;
  if (focus && Word(base, focus) == 0x82009f38) return;  // a match: the buttons shoot (Aim), they press nothing
  if (back) Press(kKeyB);

  // Where the pointer is in the game's 1280x720 picture, which keeps 16:9 in the window. The menus
  // are drawn there at 1.35 times their layout, starting at 208,36.
  const double scale = std::min(at.window_width / 1280.0, at.window_height / 720.0);
  const double sx = (at.x - (at.window_width - 1280 * scale) / 2) / scale;
  const double sy = (at.y - (at.window_height - 720 * scale) / 2) / scale;
  const double px = (sx - 208) / 1.35, py = (sy - 36) / 1.35;
  if (focus && Word(base, focus) == kLeaderboards) {
    if (focus != board_screen) board_screen = focus, board_filter = 0;
    if (pressed) Leaderboards(sx, sy);
    return;
  }
  board_screen = 0;
  if (focus && Word(base, focus) == kCustomMatch) {
    if (pressed) CustomMatch(sx, sy, std::int32_t(Word(base, focus + 0x54)));
    return;
  }
  if (manager && Armory(ctx, base, manager, sx, sy, act, pressed)) return;
  if (pressed && manager && Lobby(ctx, base, manager, sx, sy)) return;
  if (manager && Controls(ctx, base, manager, px, py, pressed, down)) return;
  if (manager && focus && Word(base, focus) == kPanelWidget) {
    // Leave the panel for the first dialog button, so BACK and GO answer the pointer again.
    const auto head = Word(base, manager + kChildren);
    for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
      const auto other = Word(base, node + 8);
      if (Word(base, other) != kDialogButton) continue;
      const auto left = 208 + 1.35 * std::int32_t(Word(base, other + kRect));
      const auto top = 36 + 1.35 * std::int32_t(Word(base, other + kRect + 4));
      if (sx >= left && sx < left + 190 && sy >= top && sy < top + 60) {
        PPCContext call = ctx;
        call.r3.u64 = manager;
        call.r4.u64 = other;
        sub_8228D960(call, base);
        if (pressed) Press(kKeyA);
        return;
      }
    }
    return;
  }
  std::int32_t x = 0, y = 0;
  if (!focus || !Place(base, focus, manager, x, y)) {
    if (pressed) Press(kKeyA);  // "press A" screens
    return;
  }
  const auto parent = Word(base, focus + kParent);  // the screen or dialog holding the menu

  // Every button the controller can reach from the focused one.
  std::array<std::uint32_t, 48> buttons{focus};
  std::size_t count = 1;
  for (std::size_t i = 0; i < count; ++i)
    for (const auto link : {kPrevious, kNext}) {
      const auto other = Word(base, buttons[i] + link);
      if (!other || Word(base, other + kParent) != parent || count == buttons.size()) continue;
      if (std::find(buttons.begin(), buttons.begin() + count, other) == buttons.begin() + count)
        buttons[count++] = other;
    }
  // The game lobby's GO and MAIN lead nowhere from each other, so take them from the screen's list.
  const bool alone = count == 1 && Word(base, focus) == kDialogButton;
  if (alone) {
    const auto head = Word(base, manager + kChildren);
    for (auto node = Word(base, head), n = 0u; node && node != head && n < 64; node = Word(base, node), ++n) {
      const auto other = Word(base, node + 8);
      if (other != focus && Word(base, other) == kDialogButton && count < buttons.size()) buttons[count++] = other;
    }
  }
  if (count < 2) {  // no menu to point at: a click is A
    if (pressed) Press(kKeyA);
    return;
  }

  std::uint32_t over = 0;
  for (std::size_t i = 0; i < count && !over; ++i) {
    const auto b = buttons[i];
    // One button of the main menu is never drawn.
    if (!(Word(base, b + kName) >> 24) && !(Word(base, b + kPictureShown) >> 24)) continue;
    if (!Place(base, b, manager, x, y)) continue;
    const auto w = std::int32_t(Word(base, b + kRect + 8)), h = std::int32_t(Word(base, b + kRect + 12));
    // The button pictures reach a little past their rectangles.
    if (px >= x && px < x + w * 1.18 && py >= y && py < y + h * 1.15) over = b;
  }
  if (over && act && over != focus) {
    PPCContext call = ctx;
    call.r3.u64 = manager;
    call.r4.u64 = over;
    sub_8228D960(call, base);
  }
  if (over && pressed) Press(kKeyA);  // a click on nothing presses nothing
}
// The wheel steps through the game's menus and lists; in play it does nothing.
void Wheel() {
  auto* input = heavy_weapon::pointer::input.load();
  if (!input || !heavy_weapon::pointer::usable.load()) return;
  const auto turns = input->TakeWheel();
  if (!turns || heavy_weapon::pointer::Now() - heavy_weapon::pointer::aimed_at.load() < 150) return;
  Press(turns > 0 ? kKeyUp : kKeyDown);
}
}  // namespace

// The game's controller read (XamInputGetState for user r3 into r4).
extern "C" REX_FUNC(sub_824EC930) {
  const auto user = ctx.r3.u32, state = ctx.r4.u32;
  __imp__sub_824EC930(ctx, base);
  if (user != 0) return;
  // Before the mouse's own presses are added below.
  if (state && !ctx.r3.u32) heavy_weapon::live_prompts::Pad((base[state + 4] << 8 | base[state + 5]) != 0 || base[state + 6] > 64 || base[state + 7] > 64);
  FocusPrompt(ctx, base);
  Point(ctx, base, state);
  Aim(base, state);
  Wheel();
  if (heavy_weapon::pointer::usable.load()) heavy_weapon::live_prompts::Follow(base, heavy_weapon::pointer::input.load());
  const auto app = Word(base, kApp);
  const auto manager = app ? Word(base, app + kAppWidgets) : 0;
  if (manager && Armory(ctx, base, manager, -1, -1, false, false)) ArmoryKeys(ctx, base, manager, state);
  if (state && std::chrono::steady_clock::now() < held_until) {
    base[state + 4] |= std::uint8_t(held >> 8);
    base[state + 5] |= std::uint8_t(held);
    if (held_trigger) base[state + held_trigger] = 0xFF;
  }
}

// The game's key press read (XamInputGetKeystroke for user r3, XINPUT_KEYSTROKE at r5).
extern "C" REX_FUNC(sub_824EC940) {
  const auto user = ctx.r3.u32, out = ctx.r5.u32;
  // The title screen reads only this, so the prompts follow the player from here too.
  if (heavy_weapon::pointer::usable.load()) heavy_weapon::live_prompts::Follow(base, heavy_weapon::pointer::input.load());
  // The game misses a second press that follows at once, so each waits a moment after the last.
  static std::chrono::steady_clock::time_point next_press{};
  const auto now = std::chrono::steady_clock::now();
  const bool waiting = !keys.empty() && keys.front().second == 1 && now < next_press;
  if (keys.empty() || waiting || !out || (user != 0 && (user & 0xFF) != 0xFF)) {
    __imp__sub_824EC940(ctx, base);
    // In the Armory the keyboard's stick presses are answered by ArmoryKeys instead.
    const auto since = [](auto when) { return std::chrono::steady_clock::now() - when < std::chrono::milliseconds(300); };
    if (!ctx.r3.u32 && out && since(armory_seen) && since(armory_typed) && base[out] == 0x58 && (base[out + 1] & 0xE0) == 0x20)
      ctx.r3.u64 = 0x10D2;  // ERROR_EMPTY
    // A controller's or the keyboard's own X moves the leaderboard filter too.
    if (!ctx.r3.u32 && out && board_screen && base[out] == 0x58 && base[out + 1] == 0x02 && (base[out + 5] & 1))
      board_filter = (board_filter + 1) % 3;
    return;
  }
  const auto [key, flags] = keys.front();
  keys.pop_front();
  if (flags == 1) Hold(key);
  if (flags == 2) next_press = now + std::chrono::milliseconds(300);
  if (board_screen && key == kKeyX && flags == 1) board_filter = (board_filter + 1) % 3;
  const std::uint8_t stroke[8]{std::uint8_t(key >> 8), std::uint8_t(key), 0, 0, 0, std::uint8_t(flags), 0, 0};
  std::copy_n(stroke, 8, base + out);
  ctx.r3.u64 = 0;
}

// A screen change ends by calling an object the game holds at app+2684, and reads it without checking
// that it exists. It did not on one start (crash reading address 0x70). Stand in an empty one, which
// makes the game skip the call as it does when there is nothing to call.
extern "C" REX_FUNC(sub_820CA570) {
  const auto app = Word(base, ctx.r3.u32 + 72);
  const auto store = [base](std::uint32_t address, std::uint32_t value) {
    *reinterpret_cast<std::uint32_t*>(base + address) = _byteswap_ulong(value);
  };
  // Skip Intro Videos: the logo screen counts down two fades before moving on. Only once the game
  // is ready for what follows.
  if (app && Word(base, app + 2684) && heavy_weapon::SkipIntro()) {
    store(ctx.r3.u32 + 80, 0);
    store(ctx.r3.u32 + 84, 0);
  }
  if (!app || Word(base, app + 2684)) return __imp__sub_820CA570(ctx, base);
  ctx.r1.u64 -= 256;  // room above the game's own stack frames
  const std::uint32_t none = ctx.r1.u32 + 16;
  store(none + 112, 0);
  store(app + 2684, none);
  __imp__sub_820CA570(ctx, base);
  if (Word(base, app + 2684) == none) store(app + 2684, 0);
  ctx.r1.u64 += 256;
}

// Download Content asks for the Xbox marketplace; it opens the Guide's Download Content page instead.
extern "C" REX_FUNC(sub_82193400) {
  rexglue_guide::ShowMenu("heavy_weapon.download_content");
  ctx.r3.u64 = 0;  // ERROR_SUCCESS
}
