#include "input.h"
#include "deck_glyphs.h"

#include <algorithm>
#include <atomic>
#if defined(_WIN32)
#include <windows.h>
#endif
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include <chrono>
#include <mutex>

#include <rex/hid/input_system.h>
#include <rex/ppc/recompiled_code.h>

#include <rexglue_guide/guide.h>

#include "guest.h"
#include "imgui.h"

namespace rexglue_guide {
namespace {

constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.09f;
constexpr float kStick = 0.5f;

// The last XINPUT_GAMEPAD the game read for each user.
struct GameRead {
  uint16_t buttons = 0;
  uint8_t lt = 0, rt = 0;
  int16_t lx = 0, ly = 0;
  std::chrono::steady_clock::time_point read_at;
};
std::mutex g_game_pads_mutex;
GameRead g_game_pads[4];
PadStyle g_prompt_pad;
uint64_t g_prompt_pad_revision = 0;

// The app's keyboard pad (SetKeyboardPad), under g_game_pads_mutex.
struct KeyboardRead {
  int player = -1;  // -1: none
  uint16_t buttons = 0;
  float lx = 0.0f, ly = 0.0f;  // y up
};
KeyboardRead g_keyboard_pad;

// XINPUT_GAMEPAD buttons as the Guide's SDL button indices.
constexpr std::pair<uint16_t, SDL_GamepadButton> kXInputButtons[] = {
    {0x1000, SDL_GAMEPAD_BUTTON_SOUTH},          {0x2000, SDL_GAMEPAD_BUTTON_EAST},
    {0x4000, SDL_GAMEPAD_BUTTON_WEST},           {0x8000, SDL_GAMEPAD_BUTTON_NORTH},
    {0x0020, SDL_GAMEPAD_BUTTON_BACK},           {0x0400, SDL_GAMEPAD_BUTTON_GUIDE},
    {0x0010, SDL_GAMEPAD_BUTTON_START},          {0x0040, SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {0x0080, SDL_GAMEPAD_BUTTON_RIGHT_STICK},    {0x0100, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {0x0200, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, {0x0001, SDL_GAMEPAD_BUTTON_DPAD_UP},
    {0x0002, SDL_GAMEPAD_BUTTON_DPAD_DOWN},      {0x0004, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {0x0008, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
};

// The host's own SDL may be a separate copy (a static SDL in the exe), whose
// gamepads nothing else opens; polling them here works either way. Events
// stay off since nobody drains this copy's queue. Called on one thread only
// (the UI thread when the app has one, see Input::Latest).
uint64_t MeaningfulPadInput(SDL_Gamepad* pad) {
  uint64_t state = 0;
  for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT && button < 32; ++button) {
    if (SDL_GetGamepadButton(pad, SDL_GamepadButton(button))) state |= uint64_t{1} << button;
  }
  constexpr int threshold = 18000;
  for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis) {
    const auto value = SDL_GetGamepadAxis(pad, SDL_GamepadAxis(axis));
    if (value > threshold) state |= uint64_t{1} << (32 + 2 * axis);
    if (value < -threshold) state |= uint64_t{1} << (33 + 2 * axis);
  }
  return state;
}

SDL_Gamepad* ActivePad(uint64_t* revision = nullptr) {
  static uint64_t activity_revision = 0;
  static const bool started = [] {
    if (SDL_WasInit(SDL_INIT_GAMEPAD)) return true;
    return SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  }();
  if (!started) return nullptr;
  SDL_UpdateGamepads();

  struct ConnectedPad {
    SDL_Gamepad* handle;
    uint64_t previous = 0;
  };
  static std::vector<ConnectedPad> open;
  static SDL_Gamepad* active = nullptr;
  for (auto it = open.begin(); it != open.end();) {
    if (SDL_GamepadConnected(it->handle)) {
      ++it;
      continue;
    }
    if (it->handle == active) {
      active = nullptr;
      ++activity_revision;
    }
    SDL_CloseGamepad(it->handle);
    it = open.erase(it);
  }
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  for (int i = 0; ids && i < count; ++i) {
    const bool known = std::any_of(open.begin(), open.end(),
                                   [&](const ConnectedPad& pad) { return SDL_GetGamepadID(pad.handle) == ids[i]; });
    if (!known) {
      if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) open.push_back({g});
    }
  }
  SDL_free(ids);
  for (auto& pad : open) {
    const auto now = MeaningfulPadInput(pad.handle);
    if (now & ~pad.previous) {
      active = pad.handle;
      ++activity_revision;
    }
    pad.previous = now;
  }
  if (!active && !open.empty()) active = open.front().handle;
  if (revision) *revision = activity_revision;
  return active;
}

// What kind of pad it is: its family, and the labels on its face buttons
// (positional, so a Switch's bottom button says B).
PadStyle StyleOf(SDL_Gamepad* pad) {
  PadStyle style;
  const SDL_GamepadType type = SDL_GetGamepadType(pad);
  style.type = int(type);
  switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: style.family = PadFamily::kPlayStation; break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: style.family = PadFamily::kSwitch; break;
    default: style.family = PadFamily::kXbox; break;
  }
  const auto safe_view = [](const char* s) { return s ? std::string_view(s) : std::string_view{}; };
  // A machine-level SteamDeck flag cannot identify which connected pad was used.
  // A known PlayStation/Nintendo type remains authoritative.
  if (style.family == PadFamily::kXbox &&
      deck_glyphs::IsDeck(SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad),
                        safe_view(SDL_GetGamepadName(pad)), safe_view(SDL_GetGamepadPath(pad)),
                        safe_view(SDL_getenv("REXLIVELESS_DECK_GLYPH_DEVICE")))) {
    style.family = PadFamily::kSteamDeck;
    return style;  // Deck face labels are positional A/B/X/Y, regardless of SDL remapping.
  }
  const SDL_GamepadButton faces[4] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
                                      SDL_GAMEPAD_BUTTON_NORTH};
  for (int i = 0; i < 4; ++i) style.face_labels[i] = int(SDL_GetGamepadButtonLabelForType(type, faces[i]));
  return style;
}

}  // namespace

static std::atomic<bool> g_window_focused{true};
static std::atomic<long long> g_focus_back_ms{-1000};
static std::atomic<bool> g_focus_seen{false};
static long long SteadyMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void NoteWindowFocus(bool focused) {
  if (!focused) {
    if (g_focus_seen) g_window_focused = false;
  } else {
    g_focus_seen = true;
    if (!g_window_focused.exchange(true)) g_focus_back_ms = SteadyMs();
  }
}

// Alt+Tab and the Windows key, and whatever arrives as the window comes back, are not the player
// picking a device.
static bool PromptSettling() {
  const ImGuiIO& io = ImGui::GetIO();
  return !g_window_focused || SteadyMs() - g_focus_back_ms < 500 || io.KeyAlt || io.KeySuper;
}

PromptInput TitlePromptInput() {
  auto* input = REX_INPUT();
  const bool keyboard_as_pad = input && input->GetSettings().mnk_mode.Get();
  static PromptInput prompt{.keyboard = keyboard_as_pad};
  static uint64_t previous_revision = 0;
  if (PromptSettling()) {
    std::lock_guard lock(g_game_pads_mutex);
    previous_revision = g_prompt_pad_revision;
    return prompt;
  }
  {
    std::lock_guard lock(g_game_pads_mutex);
    if (g_prompt_pad_revision != previous_revision) {
      prompt = {.keyboard = false, .style = g_prompt_pad};
      previous_revision = g_prompt_pad_revision;
    }
  }

  const ImGuiIO& io = ImGui::GetIO();
  bool keyboard = io.MouseDelta.x * io.MouseDelta.x + io.MouseDelta.y * io.MouseDelta.y > 9.0f ||
                  ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                  ImGui::IsMouseClicked(ImGuiMouseButton_Right);
  if (keyboard_as_pad) {
    for (int key = ImGuiKey_Tab; key < ImGuiKey_GamepadStart && !keyboard; ++key) {
      keyboard = ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false);
    }
  }
  if (keyboard) prompt.keyboard = true;
  return prompt;
}
static std::atomic<int> g_pad_battery{kNoPad};
int PadBattery() { return std::getenv("GUIDE_BATTERY") ? 60 : int(g_pad_battery); }

#if defined(__ANDROID__)
// SDL's Android driver reports no level; Android 12 and later does, per device.
static int SystemPadBattery(SDL_Gamepad*) {
  static uint64_t next = 0;
  static int level = -1;
  const uint64_t now = SDL_GetTicks();
  if (now < next) return level;
  next = now + 5000;
  level = -1;
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (SDL_GetAndroidSDKVersion() < 31 || !env || env->PushLocalFrame(16)) return level;
  jclass device = env->FindClass("android/view/InputDevice");
  jclass state = device ? env->FindClass("android/hardware/BatteryState") : nullptr;
  if (state) {
    jmethodID ids_of = env->GetStaticMethodID(device, "getDeviceIds", "()[I");
    jmethodID get = env->GetStaticMethodID(device, "getDevice", "(I)Landroid/view/InputDevice;");
    jmethodID sources = env->GetMethodID(device, "getSources", "()I");
    jmethodID battery = env->GetMethodID(device, "getBatteryState", "()Landroid/hardware/BatteryState;");
    jmethodID present = env->GetMethodID(state, "isPresent", "()Z");
    jmethodID capacity = env->GetMethodID(state, "getCapacity", "()F");
    auto ids = static_cast<jintArray>(env->CallStaticObjectMethod(device, ids_of));
    const jsize count = ids ? env->GetArrayLength(ids) : 0;
    for (jsize i = 0; i < count && level < 0; ++i) {
      jint id = 0;
      env->GetIntArrayRegion(ids, i, 1, &id);
      jobject pad = env->CallStaticObjectMethod(device, get, id);
      if (!pad) continue;
      const jint kind = env->CallIntMethod(pad, sources);
      if ((kind & 0x401) == 0x401 || (kind & 0x1000010) == 0x1000010) {  // gamepad or joystick
        jobject report = env->CallObjectMethod(pad, battery);
        if (report && env->CallBooleanMethod(report, present)) {
          const float part = env->CallFloatMethod(report, capacity);
          if (part >= 0.0f) level = int(part * 100.0f + 0.5f);
        }
        if (report) env->DeleteLocalRef(report);
      }
      env->DeleteLocalRef(pad);
    }
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->PopLocalFrame(nullptr);
  return level;
}
#elif defined(_WIN32)
// Xbox pads SDL reads through XInput report no level to it; XInput has four.
static int SystemPadBattery(SDL_Gamepad* pad) {
  const auto type = SDL_GetGamepadType(pad);
  if (type != SDL_GAMEPAD_TYPE_XBOX360 && type != SDL_GAMEPAD_TYPE_XBOXONE) return -1;
  struct Information {
    unsigned char type, level;
  };
  using Query = unsigned long(__stdcall*)(unsigned long, unsigned char, Information*);
  static const Query query = [] {
    const HMODULE module = LoadLibraryW(L"xinput1_4.dll");
    return module ? reinterpret_cast<Query>(GetProcAddress(module, "XInputGetBatteryInformation")) : nullptr;
  }();
  const int slot = SDL_GetGamepadPlayerIndex(pad);
  Information info{};
  if (!query || slot < 0 || slot > 3 || query(static_cast<unsigned long>(slot), 0, &info) != 0) return -1;
  // 2 and 3 are the battery types; wired and unknown have no level to show.
  static constexpr int kLevels[] = {5, 25, 60, 100};
  return (info.type == 2 || info.type == 3) && info.level < 4 ? kLevels[info.level] : -1;
}
#else
static int SystemPadBattery(SDL_Gamepad*) { return -1; }  // SDL reads Linux's own
#endif

static int BatteryOf(SDL_Gamepad* pad) {
  if (!pad) return kNoPad;
  int percent = -1;
  const SDL_PowerState power = SDL_GetGamepadPowerInfo(pad, &percent);
  if ((power == SDL_POWERSTATE_ON_BATTERY || power == SDL_POWERSTATE_CHARGING || power == SDL_POWERSTATE_CHARGED) &&
      percent >= 0)
    return percent;
  const int level = SystemPadBattery(pad);
  return level >= 0 ? level : kPadNoLevel;
}

Input::Pad Input::Sample() {
  Pad p;
  uint64_t revision = 0;
  SDL_Gamepad* pad = ActivePad(&revision);
  g_pad_battery = BatteryOf(pad);
  if (!pad) {
    std::lock_guard lock(g_game_pads_mutex);
    g_prompt_pad = {};
    g_prompt_pad_revision = revision;
    return p;
  }
  for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && b < 32; ++b) {
    p.buttons[b] = SDL_GetGamepadButton(pad, SDL_GamepadButton(b));
  }
  p.lx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
  p.ly = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
  p.lt = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) / 32767.0f;
  p.rt = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) / 32767.0f;
  p.style = StyleOf(pad);
  {
    std::lock_guard lock(g_game_pads_mutex);
    g_prompt_pad = p.style;
    g_prompt_pad_revision = revision;
  }
  return p;
}

// The Guide's own SDL pad (whichever was touched last). Off the UI thread:
// the pad as last read there, with the next read queued (one at a time); a
// frame late at most.
// A controller as the game last read it (XamInputGetState below), or all of
// them together (-1), from the last quarter second. Whatever controller the
// game can use, the Guide can too, even when the Guide's own SDL copy can't
// see it (a DualSense over Bluetooth in reNut). The Guide button only comes
// through with the runtime's guide_button cvar on.
Input::Pad Input::GamePad(int controller, bool* fresh) {
  constexpr auto kFresh = std::chrono::milliseconds(250);
  Pad p;
  if (fresh) *fresh = false;
  const auto now = std::chrono::steady_clock::now();
  std::lock_guard lock(g_game_pads_mutex);
  for (int c = 0; c < 4; ++c) {
    const GameRead& g = g_game_pads[c];
    if ((controller >= 0 && c != controller) || now - g.read_at > kFresh) continue;
    if (fresh) *fresh = true;
    for (const auto& [bit, button] : kXInputButtons) p.buttons[button] |= (g.buttons & bit) != 0;
    // XInput's Y axis points up, SDL's down.
    const float lx = g.lx / 32767.0f, ly = -g.ly / 32767.0f;
    if (std::abs(lx) > std::abs(p.lx)) p.lx = lx;
    if (std::abs(ly) > std::abs(p.ly)) p.ly = ly;
    p.lt = std::max(p.lt, g.lt / 255.0f);
    p.rt = std::max(p.rt, g.rt / 255.0f);
  }
  return p;
}

// The app's keyboard pad; *attached: there is one.
Input::Pad Input::KeyboardPad(bool* attached) {
  Pad p;
  std::lock_guard lock(g_game_pads_mutex);
  if (attached) *attached = g_keyboard_pad.player >= 0;
  if (g_keyboard_pad.player < 0) return p;
  for (const auto& [bit, button] : kXInputButtons) p.buttons[button] = (g_keyboard_pad.buttons & bit) != 0;
  p.lx = g_keyboard_pad.lx;
  p.ly = -g_keyboard_pad.ly;  // SDL's y points down
  return p;
}

int Input::KeyboardPlayer() {
  std::lock_guard lock(g_game_pads_mutex);
  return g_keyboard_pad.player;
}

Input::Pad Input::Merge(const Pad& a, const Pad& b) {
  Pad p = a;
  for (int i = 0; i < 32; ++i) p.buttons[i] |= b.buttons[i];
  if (std::abs(b.lx) > std::abs(p.lx)) p.lx = b.lx;
  if (std::abs(b.ly) > std::abs(p.ly)) p.ly = b.ly;
  p.lt = std::max(p.lt, b.lt);
  p.rt = std::max(p.rt, b.rt);
  return p;
}

// The controller that pressed the Guide button this frame. The game's reads
// say which controller it was; the SDL pad's press only counts when they
// don't carry the button (no guide_button), as the same press shows up in
// both, a frame apart.
int Input::GuideFrom(const Pad& sdl) {
  constexpr double kSamePress = 0.3;
  int from = -1;
  bool game_held = false;
  for (int c = 0; c < 4; ++c) {
    bool fresh = false;
    const bool down = GamePad(c, &fresh).buttons[SDL_GAMEPAD_BUTTON_GUIDE] && fresh;
    if (down && !prev_guide_[c] && from < 0) from = c;
    game_held |= down;
    prev_guide_[c] = down;
  }
  const bool sdl_down = sdl.buttons[SDL_GAMEPAD_BUTTON_GUIDE];
  if (from >= 0) {
    last_game_guide_ = clock_;
    // SDL can report the press first during a match. A later game-read edge
    // from that same press must not immediately close the Guide.
    const bool duplicate_sdl = last_sdl_guide_ >= 0.0 &&
        ((sdl_down && prev_sdl_guide_) || clock_ - last_sdl_guide_ < kSamePress);
    if (duplicate_sdl) from = -1;
    else last_sdl_guide_ = -1.0;
  }
  const bool recent = last_game_guide_ >= 0.0 && clock_ - last_game_guide_ < kSamePress;
  if (from < 0 && sdl_down && !prev_sdl_guide_ && !game_held && !recent) {
    from = kGuideFromSdl;
    last_sdl_guide_ = clock_;
  }
  prev_sdl_guide_ = sdl_down;
  const bool keyboard_down = KeyboardPad().buttons[SDL_GAMEPAD_BUTTON_GUIDE];
  if (from < 0 && keyboard_down && !prev_keyboard_guide_) from = kGuideFromKeyboard;
  prev_keyboard_guide_ = keyboard_down;
  return from;
}

bool Input::Repeat::Tick(bool down, float dt) {
  if (!down) {
    held = -1.0f;
    return false;
  }
  if (held < 0.0f) {
    held = 0.0f;
    next = kRepeatDelay;
    return true;
  }
  held += dt;
  if (held >= next) {
    next += kRepeatRate;
    return true;
  }
  return false;
}

NavInput Input::Poll(float dt, bool text_entry, int controller) {
  NavInput in;
  clock_ += dt;
  const Pad sdl = Sample();
  in.guide_from = GuideFrom(sdl);
  // The driving controller's pad alone, while the game reads it; otherwise
  // every pad.
  bool fresh = false;
  const Pad own = controller >= 0 && controller < 4 ? GamePad(controller, &fresh) : Pad{};
  // That read is blank while the Guide is one the game asked for (the runtime keeps input from
  // the game then), so a blank one falls back to what the Guide reads itself.
  const auto idle = [](const Pad& p) {
    return p.lx == 0 && p.ly == 0 && p.lt == 0 && p.rt == 0 &&
           std::none_of(std::begin(p.buttons), std::end(p.buttons), [](bool held) { return held; });
  };
  // Only when every player's read is blank, so another local player's buttons don't drive this Guide.
  bool blank = idle(own);
  for (int other = 0; blank && other < 4; ++other) {
    bool read = false;
    const Pad theirs = GamePad(other, &read);
    blank = !read || idle(theirs);
  }
  const Pad pads = fresh && !blank ? own : Merge(sdl, GamePad(-1));
  // The app's keyboard pad joins in unless another controller drives the
  // Guide, and never while typing (its keys are letters then). It counts as
  // the keyboard, not a pad, for the hints shown.
  bool keyboard_attached = false;
  const Pad keys = KeyboardPad(&keyboard_attached);
  const Pad pad = !fresh && !text_entry ? Merge(pads, keys) : pads;
  const bool* now = pad.buttons;
  const float lx = pad.lx, ly = pad.ly, lt = pad.lt;
  auto pressed = [&](SDL_GamepadButton b) { return now[b] && !prev_[b]; };

  in.accept = pressed(SDL_GAMEPAD_BUTTON_SOUTH);
  in.back = pressed(SDL_GAMEPAD_BUTTON_EAST);
  in.x = pressed(SDL_GAMEPAD_BUTTON_WEST);
  in.y = pressed(SDL_GAMEPAD_BUTTON_NORTH);
  in.lb = pressed(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
  in.rb = pressed(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
  in.lb_held = now[SDL_GAMEPAD_BUTTON_LEFT_SHOULDER];
  in.rb_held = now[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER];
  in.start = pressed(SDL_GAMEPAD_BUTTON_START);
  in.ls = pressed(SDL_GAMEPAD_BUTTON_LEFT_STICK);
  in.lt = lt > 0.5f && prev_lt_ <= 0.5f;

  bool pad_dir[4] = {now[SDL_GAMEPAD_BUTTON_DPAD_UP] || ly < -kStick,
                     now[SDL_GAMEPAD_BUTTON_DPAD_DOWN] || ly > kStick,
                     now[SDL_GAMEPAD_BUTTON_DPAD_LEFT] || lx < -kStick,
                     now[SDL_GAMEPAD_BUTTON_DPAD_RIGHT] || lx > kStick};
  // A real pad touched: buttons or stick (not the keyboard pad's).
  bool pad_any = std::abs(pads.lx) > kStick || std::abs(pads.ly) > kStick;
  for (int b = 0; b < 32 && !pad_any; ++b) pad_any = pads.buttons[b];
  bool keys_any = std::abs(keys.lx) > kStick || std::abs(keys.ly) > kStick;
  for (int b = 0; b < 32 && !keys_any; ++b) keys_any = keys.buttons[b];

  // Keyboard. Letters only navigate when nothing is being typed.
  auto key = [](ImGuiKey k) { return ImGui::IsKeyDown(k); };
  auto key_pressed = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
  const bool kb_dir[4] = {
      key(ImGuiKey_UpArrow) || (!text_entry && key(ImGuiKey_W)),
      key(ImGuiKey_DownArrow) || (!text_entry && key(ImGuiKey_S)),
      key(ImGuiKey_LeftArrow) || (!text_entry && key(ImGuiKey_A)),
      key(ImGuiKey_RightArrow) || (!text_entry && key(ImGuiKey_D))};
  const bool kb_direction = std::any_of(std::begin(kb_dir), std::end(kb_dir), [](bool b) { return b; });
  if (key_pressed(ImGuiKey_Escape)) in.back = true;
  if (!text_entry) {
    if (key_pressed(ImGuiKey_Space) || key_pressed(ImGuiKey_Enter) ||
        key_pressed(ImGuiKey_KeypadEnter)) {
      in.accept = true;
    }
    if (key_pressed(ImGuiKey_Backspace)) in.back = true;
    if (key_pressed(ImGuiKey_PageUp)) in.lb = true;
    if (key_pressed(ImGuiKey_PageDown)) in.rb = true;
    // The app's key binds may use these letters (its keyboard pad has the
    // buttons then).
    if (!keyboard_attached) {
      if (key_pressed(ImGuiKey_Q)) in.lb = true;
      if (key_pressed(ImGuiKey_E)) in.rb = true;
      if (key_pressed(ImGuiKey_X)) in.x = true;
      if (key_pressed(ImGuiKey_Y)) in.y = true;
    }
  }
  const bool kb_any = kb_direction ||
                      keys_any || in.accept || in.back || ImGui::GetIO().InputQueueCharacters.Size > 0;
  // Where the runtime turns keys into a controller for the game, that read holds them too: a
  // key held (or just let go) means those presses are the keyboard's, not a pad's.
  for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_GamepadStart; ++k)
    if (ImGui::IsKeyDown(ImGuiKey(k))) key_seen_ = clock_;
  if (key_seen_ > 0 && clock_ - key_seen_ < 0.5) pad_any = false;
  if (!PromptSettling()) {
    if (pad_any) pad_used_ = true;
    if (kb_any && !pad_any) pad_used_ = false;
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) pad_used_ = false;
  }

  in.up = up_.Tick(pad_dir[0] || kb_dir[0], dt);
  in.down = down_.Tick(pad_dir[1] || kb_dir[1], dt);
  in.left = left_.Tick(pad_dir[2] || kb_dir[2], dt);
  in.right = right_.Tick(pad_dir[3] || kb_dir[3], dt);
  in.pad_used = pad_used_;
  // Held keys keep the game's input held too, so a key that closed the Guide
  // doesn't reach the game.
  in.pad_held = pad_any || keys_any || kb_direction || lt > 0.3f || pad.rt > 0.3f ||
                (!text_entry && key(ImGuiKey_Space));
  std::copy(now, now + 32, std::begin(in.pad.buttons));
  in.pad.lx = lx;
  in.pad.ly = ly;
  in.pad.lt = lt;
  in.pad.rt = pad.rt;
  in.pad_style = sdl.style;

  std::copy(now, now + 32, std::begin(prev_));
  prev_lt_ = lt;
  return in;
}

void SetKeyboardPad(int player, uint16_t buttons, float lx, float ly) {
  std::lock_guard lock(g_game_pads_mutex);
  g_keyboard_pad = {player >= 0 && player < 4 ? player : 0, buttons, lx, ly};
}

void ClearKeyboardPad() {
  std::lock_guard lock(g_game_pads_mutex);
  g_keyboard_pad = {};
}

}  // namespace rexglue_guide

// XamInputGetState(user, flags, XINPUT_STATE*): the runtime's, with what each
// user's pad read kept for the Guide (Input::RuntimePad). XINPUT_STATE:
// packet number, then XINPUT_GAMEPAD (buttons, triggers, sticks, big-endian).
extern "C" REX_FUNC(__imp__XamInputGetState) {
  using namespace rexglue_guide::guest;
  const uint32_t user = ctx.r3.u32;
  const uint32_t state_ptr = ctx.r5.u32;
  CallOriginal("__imp__XamInputGetState", ctx, base);
  if (ctx.r3.u32 != 0) return;
  auto* buffer = REX_GUEST_PTR((std::array<uint8_t, 16>), state_ptr);
  if (!buffer) return;
  auto* state = buffer->data();
  if (user < 4) {
    std::lock_guard lock(rexglue_guide::g_game_pads_mutex);
    auto& pad = rexglue_guide::g_game_pads[user];
    pad.buttons = Load16(state + 4);
    pad.lt = state[6];
    pad.rt = state[7];
    pad.lx = int16_t(Load16(state + 8));
    pad.ly = int16_t(Load16(state + 10));
    pad.read_at = std::chrono::steady_clock::now();
  }
  if (rexglue_guide::IsOpen()) {
    // Keep the packet number and connection status. Clear XINPUT_GAMEPAD
    // after recording the real pad state for the Guide.
    std::memset(state + 4, 0, 12);
  }
}

extern "C" REX_FUNC(__imp__XamInputGetKeystrokeEx) {
  using namespace rexglue_guide::guest;
  auto* buffer = REX_GUEST_PTR((std::array<uint8_t, 4>), ctx.r3.u32);
  auto* user = rexglue_guide::IsOpen() && buffer ? buffer->data() : nullptr;
  const auto previous_user = user ? Load32(user) : 0;
  CallOriginal("__imp__XamInputGetKeystrokeEx", ctx, base);
  if (user && ctx.r3.u32 == 0) {
    // Drain the queued keystroke so closing the Guide can't replay it in the title.
    Store32(user, previous_user);
    Return(ctx, rex::kernel::X_ERROR_EMPTY);
  }
}
