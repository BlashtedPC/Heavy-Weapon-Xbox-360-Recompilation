#pragma once

namespace rexglue_guide {

// The kind of controller in use, for its button icons.
enum class PadFamily { kXbox, kPlayStation, kSwitch, kSteamDeck };
struct PadStyle {
  PadFamily family = PadFamily::kXbox;
  int type = 0;             // SDL_GamepadType
  int face_labels[4] = {};  // SDL_GamepadButtonLabel of south, east, west, north
};

struct PromptInput {
  bool keyboard = false;
  PadStyle style;
};

// Called on the UI thread so the prompts follow the player's input.
PromptInput TitlePromptInput();
// The window gained or lost focus (told every frame by the Guide).
void NoteWindowFocus(bool focused);

// The pads together as one: buttons held (SDL_GamepadButton indices), the
// left stick (y down) and the triggers (0..1).
struct PadState {
  bool buttons[32] = {};
  float lx = 0.0f, ly = 0.0f, lt = 0.0f, rt = 0.0f;
};

// One frame of menu input from the pad and the keyboard. Directions repeat
// while held; everything else fires once per press.
struct NavInput {
  bool up = false, down = false, left = false, right = false;
  bool accept = false;  // A / Enter
  bool back = false;    // B / Escape
  bool x = false;       // X
  bool y = false;       // Y
  bool lb = false, rb = false;
  bool lt = false;  // pressed this frame
  bool start = false;
  bool ls = false;            // left stick click
  // The controller whose Guide button was pressed this frame: its user index
  // as the title reads it (0-3), kGuideFromSdl for the Guide's own SDL pad
  // (when the title's reads don't carry the button), or -1.
  int guide_from = -1;
  bool lb_held = false, rb_held = false;
  bool pad_used = false;      // the pad was the last device touched
  bool pad_held = false;      // any pad button or direction is down
  // As held, for the on-screen keyboard's own presses and repeats.
  PadState pad;
  PadStyle pad_style;  // the Guide's own SDL pad's; Xbox when there's none
};

constexpr int kGuideFromSdl = 4;
constexpr int kGuideFromKeyboard = 5;  // the app's keyboard pad (SetKeyboardPad)

// For the Guide's header: the battery of the controller in use, in percent;
// kPadNoLevel for one that reports none (wired, GameCube); kNoPad without one.
constexpr int kNoPad = -1;
constexpr int kPadNoLevel = -2;
int PadBattery();

class Input {
 public:
  // text_entry: the keyboard is typing, so letter keys aren't navigation.
  // controller: the one driving the Guide (as in NavInput::guide_from), whose
  // pad alone navigates; -1 or kGuideFromSdl: every pad.
  NavInput Poll(float dt, bool text_entry, int controller = -1);
  // The player the app's keyboard pad is for, or -1 when there is none.
  static int KeyboardPlayer();

 private:
  struct Pad {
    bool buttons[32] = {};
    float lx = 0.0f, ly = 0.0f, lt = 0.0f, rt = 0.0f;
    PadStyle style;  // the SDL pad's
  };
  static Pad Sample();
  // The title's last read of one controller (-1: all of them together);
  // *fresh: it read that controller lately.
  static Pad GamePad(int controller, bool* fresh = nullptr);
  static Pad KeyboardPad(bool* attached = nullptr);
  static Pad Merge(const Pad& a, const Pad& b);
  int GuideFrom(const Pad& sdl);

  struct Repeat {
    float held = -1.0f;
    float next = 0.0f;
    bool Tick(bool down, float dt);
  };
  bool prev_[32] = {};
  bool prev_guide_[4] = {};  // each controller's Guide button, as the title read it
  bool prev_sdl_guide_ = false;
  bool prev_keyboard_guide_ = false;
  double last_game_guide_ = -1.0;  // seconds (Poll's clock) of a title-read Guide press
  double last_sdl_guide_ = -1.0;  // only SDL presses accepted as toggles
  double clock_ = 0.0;
  float prev_lt_ = 0.0f;
  Repeat up_, down_, left_, right_;
  bool pad_used_ = false;
  double key_seen_ = 0;  // clock_ when a keyboard key was last down
};

}  // namespace rexglue_guide
