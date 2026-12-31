// The Guide: install, the dialog's frame, opening and closing, page stacks.

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <cctype>
#include <rexglue_guide/guide.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <deque>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <rex/settings_registry.h>
#include <rex/logging/log_category.h>

#include "voice_settings.h"
#include "uno_cross_game.h"
#include "live_sessions.h"
#include "audio.h"
#include "guide_dialog.h"
#include "HeavyWeaponToastGate.h"
#include "sign_in_friends.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "live.h"

namespace rexglue_guide {

// Private cross-TU helper; no shared/public header or class layout change.
void ClearAppMenuPresentation();

using namespace ui;
using assets::Sound;

namespace {

// The XUID of the gamer card a title asked for (XShowGamerCardUI), until the
// Guide opens on it; 0 for none.
std::atomic<uint64_t> g_gamercard_request{0};
std::atomic<bool> g_review_request{false};
std::atomic<bool> g_signin_request{false};
std::atomic<int> g_achievements_request{-1};
std::atomic<int> g_friends_request{-1};
std::atomic<bool> g_input_held{false};

// Titles' text entry (XamShowKeyboardUI) waiting for the on-screen keyboard.
std::mutex g_title_keyboard_mutex;
std::deque<KeyboardRequest> g_title_keyboards;

std::unique_ptr<GuideDialog> g_dialog;
rex::ScopeGuard g_dialog_guard;
rex::ScopeGuard g_input_guard;
rex::ScopeGuard g_toast_window_guard;
class ToastWindowResetListener final : public rex::ui::IUIEventListener {
 public:
  void OnUIEvent(const rex::ui::UIEvent& event) override {
    using Type=rex::ui::UIEvent::Type;
    // Stock SDK focus arrives via UIEvent, not always as InputEvent. Both
    // gain/loss invalidate old pointer ownership; resize/DPI stale geometry too.
    if (event.GetType()==Type::kFocus || event.GetType()==Type::kResize ||
        event.GetType()==Type::kDPIChanged || event.GetType()==Type::kMinimized ||
        event.GetType()==Type::kClosing) heavy_weapon_toast::Pointer().Reset();
    if (const auto* touch=event.As<rex::ui::TouchEvent>(); touch && !touch->IsHandled()) {
      using Action=rex::ui::TouchEvent::Action;
      auto& gate=heavy_weapon_toast::Pointer();
      if (touch->GetAction()==Action::kDown)
        gate.TouchDown(touch->GetPointerID(),touch->GetX(),touch->GetY(),heavy_weapon_toast::Clock::now());
      else if (touch->GetAction()==Action::kMove)
        gate.TouchMove(touch->GetPointerID(),touch->GetX(),touch->GetY());
      else gate.TouchEnd(touch->GetPointerID(),touch->GetAction()==Action::kCancel);
    }
  }
  void OnInputEvent(rex::InputEvent&) override {}
};
ToastWindowResetListener g_toast_window_listener;
bool g_accept_title_keyboards = false;  // guarded by g_title_keyboard_mutex

class GuideSettings final : public rex::SettingOwner {
 public:
  GuideSettings() : SettingOwner("rexliveless") {}
  REX_SETTING(std::string, guide_key, "Backtick", "Open or close the RexLiveless Guide");
  REX_SETTING(bool, streamer_mode, false, "Hide message, invite and friend pop-ups");
};
GuideSettings g_settings;
}  // namespace

// "Hide Notifications": no message, invite or friend pop-ups. The setting keeps its old name so a saved choice stays.
bool HideNotifications() { return g_settings.streamer_mode.Get(); }

namespace {

// Config::leaderboard_block, for the game's threads (set once, at Install), and
// when the player was last told a score wasn't posted (steady-clock seconds).
std::function<std::string()> g_leaderboard_block;
std::atomic<int64_t> g_leaderboard_told{INT64_MIN};
// Config::build, set once at Install.
std::string g_build;
constexpr int64_t kLeaderboardTellEvery = 30;

}  // namespace

std::mutex g_credits_mutex;

std::vector<Credit>& AppCredits() {
  static std::vector<Credit> credits;
  return credits;
}

GuideDialog::GuideDialog(Config config) : config_(std::move(config)) {
  heavy_weapon_toast::Pointer().Reset();
  sessions::SetLobbyFolder(config_.data_dir);
  if (config_.title_name.empty()) config_.title_name = "This Game";
  LoadPreferences();
  LayoutBlades();
  backend_ = &BackendFor(0);
  textures_.server_gamerpic = [this](int gamerpic) { return backend_->ServerGamerpic(gamerpic); };
}

GuideDialog::~GuideDialog() {
  heavy_weapon_toast::Pointer().Reset();
  SetTitleUi(false);
  achievement_listener_.reset();
  for (const auto& toast : toasts_) sign_in_friends::Shared().Unqueue(&toast);
  FlushSettings(true);
  // No title waits on a keyboard that's gone.
  keyboard_.Cancel();
  std::deque<KeyboardRequest> pending;
  {
    std::lock_guard lock(g_title_keyboard_mutex);
    pending.swap(g_title_keyboards);
  }
  for (KeyboardRequest& r : pending) {
    if (r.done) r.done(std::nullopt);
  }
  for (int user = 0; user < live::kMaxUsers; ++user) live::Attach(user, nullptr);
}

// The runtime tells only its input system about focus, so the window's own event is watched.
std::atomic<bool> g_focus_lost{false};
bool SDLCALL WatchFocus(void*, SDL_Event* event) {
  if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) g_focus_lost = true;
  return true;
}

void GuideDialog::OnInputEvent(rex::InputEvent& event) {
  using Type = rex::InputEvent::Type;
  if (event.type == Type::kFocusLost) {
    consumed_guide_key_ = rex::VirtualKey::kNone;
    toggle_requested_ = false;
    heavy_weapon_toast::Pointer().Reset();
    achievement_toast_hover_=false;
    achievement_toast_bounds_valid_=false;
    return;
  }
  if (event.type == Type::kResize) {
    heavy_weapon_toast::Pointer().ClearPresentation();
    heavy_weapon_toast::Pointer().CancelPending();
    achievement_toast_bounds_valid_=false;
  }
  // The stock SDK dispatches mouse button-down to guest input despite the
  // handled flag. Its kNone is the actual no-button sentinel; reserve and
  // consume both edges before ImGui or guest mouse-as-controller receives them.
  if (event.button == rex::MouseButton::kLeft) {
    auto& gate=heavy_weapon_toast::Pointer();
    if (event.type==Type::kButtonUp && gate.Release()) {
      event.handled=true; event.button=rex::MouseButton::kNone; return;
    }
    if (event.type==Type::kButtonDown && gate.Held()) {
      event.handled=true; event.button=rex::MouseButton::kNone; return;
    }
    if (event.type==Type::kButtonDown && !event.handled && !toasts_.empty()) {
      const auto& t=toasts_.front();
      const bool privacy=config_.streamer_privacy_active && config_.streamer_privacy_active();
      const bool allowed=!privacy && popups_ && !busy_ && !keyboard_.active() &&
          !external_keyboard_open_ && screen_!=Screen::kSignIn &&
          achievement_toast_bounds_valid_ && t.achievement_epoch==achievement_epoch_.load(std::memory_order_acquire) &&
          (!achievement_signed_in_ || achievement_owner_);
      if (gate.Press({t.achievement_id,t.achievement_epoch},event.x,event.y,allowed,
                     heavy_weapon_toast::Clock::now())) {
        event.handled=true; event.button=rex::MouseButton::kNone; return;
      }
    }
  }
  if (consumed_guide_key_ != rex::VirtualKey::kNone && event.key == consumed_guide_key_) {
    if (event.type == Type::kKeyUp) {
      consumed_guide_key_ = rex::VirtualKey::kNone;
      event.handled = true;
      return;
    }
    if (event.type == Type::kKeyDown) {
      event.handled = true;
      return;
    }
  }
  if (event.handled || event.type != Type::kKeyDown || event.repeat || keyboard_.active() ||
      external_keyboard_open_) return;
  const auto chord = rex::ParseKeyChord(g_settings.guide_key.Get());
  if (!chord || chord->key == rex::VirtualKey::kNone || event.key != chord->key ||
      !rex::ChordModifiersMatch(*chord, event.modifiers)) return;
  consumed_guide_key_ = event.key;
  event.handled = true;
  toggle_requested_ = true;
}

void GuideDialog::CaptureMouse() {
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(display_);
  ImGui::SetNextWindowFocus();
  ImGui::Begin("##rexglue_guide", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav);
  ImGui::End();
}

void GuideDialog::PumpTitleKeyboards() {
  if (keyboard_.active() || external_keyboard_open_) return;
  KeyboardRequest next;
  {
    std::lock_guard lock(g_title_keyboard_mutex);
    if (g_title_keyboards.empty()) return;
    next = std::move(g_title_keyboards.front());
    g_title_keyboards.pop_front();
  }
  keyboard_.Open(std::move(next));
}

void GuideDialog::OnDraw(ImGuiIO& io) {
  // Voice chat's talk key (voice.h).
  bool talk = false;
  if (voice::settings.voice_chat.Get() && screen_ == Screen::kClosed && !keyboard_.active() &&
      !external_keyboard_open_ && !io.WantTextInput) {
    const auto same = [](std::string_view a, std::string_view b) {
      return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
      });
    };
    const auto wanted = voice::settings.push_to_talk_key.Get();
    for (int k = ImGuiKey_Tab; k < ImGuiKey_GamepadStart && !talk; ++k)
      talk = ImGui::IsKeyDown(ImGuiKey(k)) && same(ImGui::GetKeyName(ImGuiKey(k)), wanted);
  }
  voice::SamplePtt(talk);
  // Publish the UI thread's capture state to the guest input hooks.
  struct InputCaptureScope {
    const GuideDialog& dialog;
    ~InputCaptureScope() { g_input_held = dialog.input_held(); }
  } input_capture{*this};
  NoteWindowFocus(SDL_GetKeyboardFocus() != nullptr);

  // Use the ImGui context supplied by the SDK's UI thread.
  struct ContextScope {
    ImGuiContext* previous = ImGui::GetCurrentContext();
    explicit ContextScope(ImGuiContext* ctx) { ImGui::SetCurrentContext(ctx); }
    ~ContextScope() { ImGui::SetCurrentContext(previous); }
  } context_scope(io.Ctx);

  const float dt = std::min(io.DeltaTime, 0.1f);
  time_ += dt;
  display_ = io.DisplaySize;
  SetScale(std::clamp(std::min(display_.y / 1080.0f, display_.x / 1920.0f), 0.2f, 4.0f));
  bool signin_changed = false;
  for (int user = 0; user < live::kMaxUsers; ++user) {
    Backend* b = backends_[user].get();
    if (!b) continue;
    b->Update(time_);
    if (b->signed_in() != was_signed_in_[user]) {
      was_signed_in_[user] = b->signed_in();
      signin_changed = true;
    }
  }
  live::Pump();
  if (signin_changed) live::NotifySigninChanged();
  UpdateAchievementOwner();
  WatchAchievements();
  ReportTitle();
  PumpExternalKeyboard();
  PumpPhotoPicks();
  PumpThemeImagePicks();
  FollowSelectedTheme();
  // Privacy must gate queued app-menu opens before they can play menu sounds
  // or publish a now-hidden menu as shown. Preserve the normal order otherwise.
  const bool privacy = config_.streamer_privacy_active && config_.streamer_privacy_active();
  if (!privacy) PumpMenus();
  // A designer left some other way than Back (a page stack reset) has nothing
  // to show for.
  if (draft_ && !DesignerOpen()) draft_.reset();
  ApplyShownTheme();
  FlushSettings();

  NavInput in = input_.Poll(dt, keyboard_.active(), screen_ == Screen::kClosed ? -1 : controller_);
  pad_ = in.pad_used;
  if (screen_ != Screen::kClosed && !keyboard_.active() && back_hint_.z > back_hint_.x &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      ImGui::IsMouseHoveringRect({back_hint_.x, back_hint_.y}, {back_hint_.z, back_hint_.w}, false)) {
    in.back = true;
  }
  back_hint_ = {};  // set again when it is drawn
  legend_pad_style_ = in.pad_style;
  Startup();

  // This title has no external host keyboard. In Streamer Mode do not render
  // or accept interactions in any private Guide screen, text input, detached
  // window, toast or title-requested gamer card. Keep the background account,
  // achievement tracking and title updates above intact.
  if (privacy) {
    const bool held_ui = screen_ != Screen::kClosed || keyboard_.active() ||
                         window_holds_input_ || !windows_.empty();
    const bool open_requested = toggle_requested_.exchange(false) || in.guide_from >= 0;
    const bool was_draining = drain_;
    g_gamercard_request.exchange(0);
    g_signin_request.exchange(false);
    g_achievements_request.exchange(-1);
    g_friends_request.exchange(-1);
    if (keyboard_.active()) keyboard_.Cancel();
    std::deque<KeyboardRequest> pending;
    {
      std::lock_guard lock(g_title_keyboard_mutex);
      pending.swap(g_title_keyboards);
    }
    // Complete, but never accept, title text requests while privacy is active.
    for (auto& request : pending) if (request.done) request.done(std::nullopt);
    screen_ = Screen::kClosed;
    closing_ = false;
    open_t_ = 0.0f;
    SetTitleUi(false);
    window_holds_input_ = false;
    windows_.clear();
    // Menu callbacks post edits for the next frame. A privacy-close must not
    // replay an uncommitted toggle or typed input when the user later reopens.
    menu_events_.clear();
    menu_search_.clear();
    ClearAppMenuPresentation();
    message_.reset();
    busy_.reset();
    achievement_toast_hover_ = false;
    achievement_toast_bounds_valid_ = false;
    heavy_weapon_toast::Pointer().ClearPresentation();
    heavy_weapon_toast::Pointer().CancelPending();
    (void)heavy_weapon_toast::Pointer().ConsumeTouchFallback();
    for (const auto& toast : toasts_) sign_in_friends::Shared().Unqueue(&toast);
    toasts_.clear();
    // Do not leak the press which closed a private Guide into the guest.
    drain_ = (was_draining || held_ui || open_requested) &&
             (in.pad_held || ImGui::IsAnyMouseDown());
    // Keep a nonidentifying debug warning for a mock/custom backend, rather
    // than revealing its private endpoint or account details in a stream.
    if (!backend_->unofficial_server().empty()) {
      Text(ImGui::GetForegroundDrawList(), Semibold(), Px(16),
           ImVec2(Px(12), Px(12)), color::kWhite, "DEBUG: not the RexLiveless server");
    }
    textures_.EndFrame();
    return;
  }

  // The app's keyboard is up for the Guide: it has the screen and the input.
  if (external_keyboard_open_) {
    toggle_requested_ = false;
    window_holds_input_ = false;
    DrawServerWarning(ImGui::GetForegroundDrawList());
    DrawToasts(ImGui::GetForegroundDrawList(), dt);
    return;
  }

  // The on-screen keyboard has the input, over the Guide when that's up (its
  // own text entry) or over the game (the title's).
  PumpTitleKeyboards();
  if (keyboard_.active()) {
    toggle_requested_ = false;
    window_holds_input_ = false;
    CaptureMouse();
    // Typing on the physical keyboard: the drawer only turns the window's text
    // input on (SDL's, without which typed characters never arrive, while keys
    // like Backspace do) for an ImGui text field, which this keyboard isn't. So
    // tell ImGui one wants text this frame; it's off again once the keyboard
    // closes.
    ImGui::GetCurrentContext()->PlatformImeData.WantTextInput = true;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    if (screen_ != Screen::kClosed) {
      Draw(fg);
    } else {
      // Over the game: blurred and darkened behind it, as the Guide is.
      blurred_ = DrawBlurredGame(fg, 1.0f);
      fg->AddRectFilled(ImVec2(0, 0), display_, WithAlpha(color::kBackdrop, blurred_ ? 0.65f : 1.0f));
    }
    keyboard_.Update(in, display_, dt);
    // The theme's picture across its top, as on the open blade.
    keyboard_.Draw(fg, textures_, display_, screen_ != Screen::kClosed,
                   [this](ImDrawList* dl, ImVec2 p0, ImVec2 p1) { DrawThemeBackground(dl, p0, p1, 0.0f, 1.0f); });
    if (!keyboard_.active()) drain_ = true;  // until the closing press is let go
    DrawServerWarning(ImGui::GetForegroundDrawList());
    DrawToasts(ImGui::GetForegroundDrawList(), dt);
    textures_.EndFrame();
    return;
  }

  bool opened_mail = false;
  auto& pointer=heavy_weapon_toast::Pointer();
  if (!toasts_.empty()) {
    const auto& t=toasts_.front();
    const auto identity=ToastIdentity(t);
    bool pressed=pointer.Take(identity,
        !t.achievement_id || t.achievement_epoch==achievement_epoch_.load(std::memory_order_acquire),
        heavy_weapon_toast::Clock::now());
    // When an overlay already owns the pointer, the SDK may not dispatch the
    // physical button event to this listener. Route that ImGui click against
    // the same previous rendered snapshot before the underlying Guide row.
    pressed = pressed || (!pointer.SawRawTouch() &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left,false) &&
        pointer.Hit(identity,io.MousePos.x,io.MousePos.y,heavy_weapon_toast::Clock::now()));
    if (pressed) {
      const bool achievement = t.achievement_id != 0;
      opened_mail=OpenToast(0,-1,0.0f);
      if (!opened_mail && !achievement && screen_==Screen::kClosed) {  // nothing of its own: the Guide
        sign_in_friends::Shared().Unqueue(&toasts_.front());toasts_.pop_front();
        achievement_toast_hover_=false;achievement_toast_bounds_valid_=false;
        OpenFor(0,-1);opened_mail=true;
      }
    }
  } else pointer.CancelPending();
  if (opened_mail) {
    // Never also activate the underlying menu row or another Guide shortcut.
    toggle_requested_.exchange(false);
    drain_=true;
  } else if (toggle_requested_.exchange(false)) {
    // The keyboard's Guide key belongs to player 1.
    if ((opened_mail = OpenToast(0, -1, dt))) {
      drain_ = true;
    } else if (screen_ != Screen::kClosed && !closing_) Close();
    else if (screen_ == Screen::kClosed) OpenFor(0, -1);
  } else if (in.guide_from >= 0) {
    const int player = PlayerFor(in.guide_from);
    if (player < 0) {
      // A controller that's no player: nothing to open.
    } else if ((opened_mail = OpenToast(player, in.guide_from, dt))) {
      drain_ = true;
    } else if (screen_ == Screen::kClosed) {
      OpenFor(player, in.guide_from);
    } else if (!closing_ && player == user_) {
      Close();
    } else if (!closing_ && !busy_ && !keyboard_.active()) {
      OpenFor(player, in.guide_from);  // another player's Guide button: theirs now
    }
  }
  const uint64_t requested_gamercard = g_gamercard_request.exchange(0);
  if (requested_gamercard) ShowTitleGamercard(requested_gamercard);
  if (g_review_request.exchange(false)) {
    if (screen_ == Screen::kClosed) OpenFor(0, -1);
    NotSupported("Send Feedback", "RexLiveless does not currently support sending player feedback.");
  }
  const bool opened_gamercard = requested_gamercard && screen_ == Screen::kGuide;
  if (g_signin_request.exchange(false)) ShowTitleSignIn();
  if (screen_ != Screen::kSignIn) {
    const auto open_title_page = [&](int user, int blade, PageKind kind, const std::string& title) {
      user_ = user;
      controller_ = user;
      backend_ = &BackendFor(user);
      message_.reset();
      OpenGuide();
      blade_ = BladeOf(blade);
      Stack() = {Page{kind, title}};  // the game opened it, so Back closes the Guide
      drain_ = true;
      SetTitleUi(true);
    };
    if (const int user = g_achievements_request.exchange(-1); user >= 0) {
      open_title_page(user, kGamesBlade, PageKind::kAchievements, config_.title_name);
    } else if (const int user = g_friends_request.exchange(-1); user >= 0) {
      open_title_page(user, kSocialBlade, PageKind::kFriends, "Friends");
    }
  }

  // Alt+Tab or the Windows key: the game pauses as it does for system UI, and its pause menu stays up (an online
  // match carries on behind it). "Closed" follows half a second later: sent together, the game never sees it open.
  if (g_focus_lost.exchange(false) && screen_ == Screen::kClosed && !title_ui_) {
    SetTitleUi(true);
    focus_pause_end_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    REXSYS_INFO("RexLiveless: the window lost focus, pausing the game");
  }
  if (focus_pause_end_ != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() >= focus_pause_end_) {
    focus_pause_end_ = {};
    if (screen_ == Screen::kClosed) SetTitleUi(false);
  }

  if (screen_ != Screen::kClosed) {
    open_t_ = closing_ ? std::max(0.0f, open_t_ - dt / 0.14f) : std::min(1.0f, open_t_ + dt / 0.18f);
    if (closing_ && open_t_ <= 0.0f) {
      screen_ = Screen::kClosed;
      closing_ = false;
      drain_ = true;
      SetTitleUi(false);
    }
  }
  if (screen_ != Screen::kClosed) {
    // The title is told the system UI is up however the Guide was opened, so a game in progress pauses as it
    // did on the console (an online match shows its pause menu and carries on).
    if (!closing_) SetTitleUi(true);
    window_holds_input_ = false;
    CaptureMouse();
    if (!closing_ && !opened_gamercard && !opened_mail) HandleInput(in, dt);
    Draw(ImGui::GetForegroundDrawList());
  } else {
    if (drain_ && !in.pad_held && !ImGui::IsAnyMouseDown()) drain_ = false;
    // Detached menus show over the game, under the toasts.
    DrawMenuWindows(ImGui::GetForegroundDrawList(), drain_ ? NavInput{} : in, dt);
  }
  DrawServerWarning(ImGui::GetForegroundDrawList());
  DrawToasts(ImGui::GetForegroundDrawList(), dt);
  textures_.EndFrame();
  CrossGameInvite();
}

void GuideDialog::CrossGameInvite() {
  if (cross_game_done_ || !backend_ || !backend_->signed_in() || !config_.ready_for_sign_in || !config_.ready_for_sign_in()) return;
  const auto account = live::Snapshot();
  if (!account.signed_in || !account.connected) return;
  cross_game_done_ = true;
  cross_game::RecordThisGame(sessions::OwnTitleId(), "Heavy Weapon");
  sessions::ResumeCrossGameInvite();
}

void GuideDialog::Startup() {
  if (started_) return;
  if (time_ < 1.0f || display_.x <= 0) return;
  if (config_.ready_for_sign_in && !config_.ready_for_sign_in()) return;
  started_ = true;
  // Player 1, from any controller.
  user_ = 0;
  controller_ = -1;
  backend_ = &BackendFor(0);
  if (!backend_->remembered_gamertag().empty()) {
    backend_->SignInRemembered([this](const Result& r) {
      if (r.ok) SignedInToast(0);
      else if (user_ == 0) OpenSignIn();
    });
  } else if (!config_.sign_in_at_startup || config_.sign_in_at_startup()) {
    OpenSignIn();
  }
}

Backend& GuideDialog::BackendFor(int user) {
  if (!backends_[user]) {
    const std::filesystem::path dir =
        user == 0 ? config_.data_dir : config_.data_dir / ("player" + std::to_string(user + 1));
    const char* mock = std::getenv("REXLIVELESS_MOCK");
    backends_[user] = mock && *mock == '1' ? CreateMockBackend(dir) : CreateServerBackend(dir);
    backends_[user]->on_notification = [this, user](const Notification& n) { OnNotification(user, n); };
    live::Attach(user, backends_[user].get());
  }
  return *backends_[user];
}

int GuideDialog::PlayerFor(int controller) const {
  if (controller == kGuideFromSdl) return 0;
  if (controller == kGuideFromKeyboard) return std::max(0, Input::KeyboardPlayer());
  const int player = config_.player_for_controller ? config_.player_for_controller(controller) : controller;
  return player >= 0 && player < live::kMaxUsers ? player : -1;
}

void GuideDialog::OpenFor(int user, int controller) {
  user_ = user;
  controller_ = controller;
  backend_ = &BackendFor(user);
  message_.reset();
  if (backend_->signed_in()) {
    OpenGuide();
  } else {
    OpenSignIn();
  }
}

std::string GuideDialog::PlayerLabel() const {
  return user_ == 0 ? std::string() : "Player " + std::to_string(user_ + 1);
}

void GuideDialog::OpenGuide() {
  screen_ = Screen::kGuide;
  closing_ = false;
  open_t_ = 0.0f;
  if (draft_) {
    // Closed mid-design: back where they were.
    blade_ = BladeOf(kSettingsBlade);
  } else {
    LayoutBlades();  // with any menus added since
    ResetStacks();
    blade_ = BladeOf(kHomeBlade);
  }
  slide_ = 0.0f;
  audio::Play(Sound::kOpen);
}

void GuideDialog::OpenSignIn() {
  screen_ = Screen::kSignIn;
  closing_ = false;
  open_t_ = 0.0f;
  signin_stack_ = {Page{PageKind::kSignInHome, user_ == 0 ? "Sign In" : "Sign In - " + PlayerLabel()}};
  audio::Play(Sound::kOpen);
}

void GuideDialog::Close() {
  if (screen_ == Screen::kClosed) return;
  closing_ = true;
  audio::Play(Sound::kClose);
}

void GuideDialog::LayoutBlades() {
  std::vector<BladeSlot> left, right;
  for (const auto& menu : AppMenus()) {
    if (menu->place == MenuPlace::kLeftBlade) left.insert(left.begin(), {.menu = menu->id});
    if (menu->place == MenuPlace::kRightBlade) right.push_back({.menu = menu->id});
  }
  blades_ = std::move(left);
  for (int b = 0; b < kBladeCount; ++b) blades_.push_back({.builtin = b});
  blades_.insert(blades_.end(), right.begin(), right.end());
  stacks_.resize(blades_.size());
  for (size_t b = 0; b < stacks_.size(); ++b) {
    if (stacks_[b].empty()) stacks_[b] = {RootPage(int(b))};
  }
  blade_ = std::clamp(blade_, 0, int(blades_.size()) - 1);
}

int GuideDialog::BladeOf(int builtin) const {
  for (size_t b = 0; b < blades_.size(); ++b) {
    if (blades_[b].builtin == builtin) return int(b);
  }
  return 0;
}

Page GuideDialog::RootPage(int blade) const {
  const BladeSlot& slot = blades_[size_t(blade)];
  if (!slot.menu.empty()) {
    const auto menu = FindAppMenu(slot.menu);
    return {PageKind::kMenu, menu ? menu->title : "", slot.menu};
  }
  switch (slot.builtin) {
    case kSocialBlade: return {PageKind::kSocial, "Social"};
    case kGamesBlade: return {PageKind::kGames, "Games & Apps"};
    case kSettingsBlade: return {PageKind::kSettings, "Settings"};
    default: return {PageKind::kHome, ""};
  }
}

void GuideDialog::ResetStacks() {
  for (size_t b = 0; b < stacks_.size(); ++b) stacks_[b] = {RootPage(int(b))};
}

void GuideDialog::Push(Page page) {
  Stack().push_back(std::move(page));
  slide_ = 1.0f;
}

void GuideDialog::Pop() {
  if (Current().kind == PageKind::kThemeDesigner && !LeaveDesigner([this] { Pop(); })) return;
  if (Stack().size() > 1) {
    Stack().pop_back();
    slide_ = -1.0f;
    audio::Play(Sound::kBack);
    // Backed out of choosing a gamerpic for a profile already made.
    if (Stack().size() == 1) FinishSignUp();
  } else if (screen_ == Screen::kGuide) {
    Close();
  } else {
    Close();  // leaving the sign-in screen plays offline
  }
}

void GuideDialog::SwitchBlade(int delta) {
  const int next = std::clamp(blade_ + delta, 0, int(blades_.size()) - 1);
  if (next == blade_) return;
  blade_ = next;
  // The settings blade keeps a theme being designed.
  if (!(draft_ && blade_ == BladeOf(kSettingsBlade))) stacks_[size_t(blade_)] = {RootPage(blade_)};
  slide_ = float(delta);
  audio::Play(delta < 0 ? Sound::kPageLeft : Sound::kPageRight);
}

void ConfigureFonts(ImFontAtlas* atlas) {
  ui::ConfigureFonts(atlas);
}

void AddCredit(std::string who, std::string what) {
  std::lock_guard lock(g_credits_mutex);
  AppCredits().push_back({std::move(who), std::move(what)});
}

rex::Result<void> RegisterSettings(rex::SettingsRegistry& registry) {
  if (auto voice_settings = registry.Register(voice::settings); !voice_settings) return voice_settings;
  return registry.Register(g_settings);
}

rex::Result<void> Install(rex::ui::IUISystem& ui, Config config) {
  if (!ui.IsUIThread() || g_dialog || !config.data_dir.is_absolute()) {
    return rex::Err(rex::ErrorCategory::kValidation,
                    "Install the Guide once on the UI thread with an absolute profile path");
  }
  g_leaderboard_block = config.leaderboard_block;
  g_build = config.build;
  rexglue_guide::ConfigureFonts(&ui.GetFonts());
  g_dialog = std::make_unique<GuideDialog>(std::move(config));
  g_dialog_guard = ui.AddDialog(*g_dialog);
  g_input_guard = ui.AddEventListener(*g_dialog);
  SDL_AddEventWatch(WatchFocus, nullptr);
  g_toast_window_guard = ui.AddEventListener(g_toast_window_listener);
  {
    std::lock_guard lock(g_title_keyboard_mutex);
    g_accept_title_keyboards = true;
  }
  return rex::Ok();
}

void Shutdown() {
  {
    std::lock_guard lock(g_title_keyboard_mutex);
    g_accept_title_keyboards = false;
  }
  sessions::RemoveHostedLobby();
  g_toast_window_guard.Reset();
  g_input_guard.Reset();
  g_dialog_guard.Reset();
  g_dialog.reset();
  ClearAppMenuPresentation();
  g_gamercard_request = 0;
  g_signin_request = false;
  g_achievements_request = -1;
  g_friends_request = -1;
  g_input_held = false;
  audio::Shutdown();
}

bool ShowTitleKeyboard(KeyboardRequest request) {
  std::lock_guard lock(g_title_keyboard_mutex);
  if (!g_accept_title_keyboards) return false;
  g_title_keyboards.push_back(std::move(request));
  return true;
}

bool IsOpen() {
  return g_input_held.load();
}

bool SignedIn(int user) {
  return live::Snapshot(user).signed_in;
}

void live::RequestPlayerReview() {
  g_review_request = true;
}

void live::RequestGamercard(uint64_t xuid) {
  g_gamercard_request = xuid;
}

void live::RequestSignIn() {
  g_signin_request = true;
}

void live::RequestAchievements(int user) {
  g_achievements_request = user;
}

void live::RequestFriends(int user) {
  g_friends_request = user;
}

const std::string& live::Build() {
  return g_build;
}

std::string live::LeaderboardBlockReason() {
  return g_leaderboard_block ? g_leaderboard_block() : std::string();
}

std::string live::LeaderboardBlocked() {
  std::string why = LeaderboardBlockReason();
  if (why.empty()) return why;
  const int64_t now =
      std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  int64_t told = g_leaderboard_told.load();
  if ((told == INT64_MIN || now - told >= kLeaderboardTellEvery) && g_leaderboard_told.compare_exchange_strong(told, now)) {
    live::Post([why](Backend& b) {
      if (b.on_notification) b.on_notification({.text = "Not posted to the leaderboard: " + why + "."});
    });
  }
  return why;
}

}  // namespace rexglue_guide
