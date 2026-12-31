#include "guide/guide-source/lang/guide_text.h"
#include "guide/guide-source/lang/guide_fonts.h"
#include "HeavyWeaponHud.h"
#include "HeavyWeaponPlaytime.h"
#include "hw_career.h"
#include "hw_discord.h"
#include "hw_feedback.h"
#include "hw_menu_overlay.h"
#include "hw_music.h"
#include "hw_obs_server.h"
#include "hw_signals.h"
#include "../src/hw_pointer.h"
#include <SDL3/SDL_mouse.h>
#include <rex/hid/input_system.h>

#include <vector>
#include <utility>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>

#include <imgui.h>
#include <rex/gpu/graphics_system.h>
#include <rex/kernel/title_runtime.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "heavy_weapon_hud_font.inc"
#include "guide/guide-source/src/ui.h"

namespace heavy_weapon {
namespace {

constexpr char kHudName[] = "heavy_weapon_hud";
constexpr unsigned kTitleId = 0x58410810;

class HudSettings final : public rex::SettingOwner {
 public:
  HudSettings() : SettingOwner("heavy_weapon") {}
  REX_SETTING(bool, discord_rich_presence, true, "Show what you are doing in Heavy Weapon on Discord; Streamer Mode hides it");
  REX_SETTING(bool, show_fps, true, "Show FPS next to the local clock");
  REX_SETTING(bool, show_cosmetics, true, "Show nameplates, lobby frames and flags");
  REX_SETTING(bool, menu_extras, true, "Show the challenges, information panel and ticker on the main menu");
  REX_SETTING(bool, show_clock, true, "Show the local clock");
  REX_SETTING(bool, show_ticker, true, "Show Heavy Weapon Daily on the main menu");
  REX_SETTING(bool, show_challenges, true, "Show the challenge cards on the main menu");
  REX_SETTING(bool, show_active_matches, true, "Show the Active Matches count on the main menu");
  REX_SETTING(bool, show_credits, true, "Show the welcome message and credits on the main menu");
  REX_SETTING(bool, show_unlock_notices, true, "Notify about levels, challenges and unlocks");
  REX_SETTING(bool, skip_intro_videos, false, "Skip the logos shown when the game starts", rex::kRequiresRestart);
  REX_SETTING(bool, aim_crosshair, true, "Show a large crosshair in place of the mouse pointer while aiming");
  REX_SETTING(bool, controller_effects, true, "Impulse and adaptive triggers, red light bar when hit");
  REX_SETTING(bool, high_contrast, false, "Use a high-contrast clock and FPS display");
  REX_SETTING(bool, obs_public_status, false, "Serve a menu or playing status to OBS on this PC");
};
HudSettings hud_settings;
std::unique_ptr<playtime::Tracker> local_playtime;
ImFont* hud_font = nullptr;
bool main_menu_loaded = false;

// Clock and panel presentation come from the UNO HUD, carried forward by the
// shared 0.15 compatibility port. The ticker belongs to the individual title.
std::string FormatClock(std::time_t now) {
  std::tm local{};
  bool use_24_hour = true;
#if defined(_WIN32)
  if (localtime_s(&local, &now) != 0) return {};
  DWORD mode = 0;
  if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME | LOCALE_RETURN_NUMBER,
                      reinterpret_cast<wchar_t*>(&mode), sizeof(mode) / sizeof(wchar_t))) {
    use_24_hour = mode != 0;
  }
#else
  if (!localtime_r(&now, &local)) return {};
#endif
  char text[16]{};
  const int hour = local.tm_hour;
  if (use_24_hour) {
    std::snprintf(text, sizeof(text), "%02d:%02d", hour, local.tm_min);
  } else {
    std::snprintf(text, sizeof(text), "%d:%02d%s", (hour + 11) % 12 + 1, local.tm_min,
                  hour < 12 ? "am" : "pm");
  }
  return text;
}

// Turns what the game is doing into progression and controller effects.
class Follow {
 public:
  signals::State Tick(bool running) {
    const double now = ImGui::GetTime();
    // Sounds are only marked for a moment, so look every frame.
    if (running) {
      complete_ |= signals::Heard(signals::Sound::kLevelComplete);
      if (signals::Heard(signals::Sound::kAirRaid) || signals::Heard(signals::Sound::kDanger)) raid_until_ = now + 3;
    }
    if (now >= next_) {
      next_ = now + 0.25;
      const auto s = running ? signals::Read() : signals::State{};
      const auto today = career::Now();
      bool hit = false;
      std::int64_t points = 0;
      int missions = 0, games = 0;
      if (s.playing && state_.playing) {
        if (s.score > state_.score) points = s.score - state_.score;
        hit = s.lives < state_.lives;
      }
      // A finished mission is followed by the next one; the last one only has the game's own call.
      const bool next_mission = s.playing && s.mode == 1 && mission_ >= 0 && s.mission == mission_ + 1;
      if (s.playing && s.mode == 1) mission_ = s.mission;
      if ((next_mission || complete_) && now >= counted_until_) {
        missions = 1;
        counted_until_ = now + 45;
      }
      complete_ = false;
      // A game is finished when the player is back at the main menu after scoring.
      if (s.playing && s.score > 0) scored_ = true;
      if (s.menu) {
        games = scored_ ? 1 : 0;
        scored_ = false;
        mission_ = -1;
      }
      career::Store().Add(today, points, missions, games, s.score);
      const auto r = career::Store().Snapshot();
      rexglue_guide::net::SetPlayerCard({.level = std::uint8_t(r.level),
          .prestige = std::uint8_t(r.master ? career::kMaxPrestige + 1 : r.prestige),
          .nameplate = career::IndexOf(r.equipped[1]), .frame = career::IndexOf(r.equipped[2]),
          .flag = std::uint8_t(r.flag)});
      const bool cosmetics = hud_settings.show_cosmetics.Get();
      const bool notices = hud_settings.show_unlock_notices.Get();
      // Cosmetic unlocks wait for the main menu, a few seconds after the Guide's sign-in screen has closed, so
      // that signing in and its notifications come first.
      if (!s.menu || rexglue_guide::IsOpen()) menu_since_ = -1;
      else if (menu_since_ < 0) menu_since_ = now;
      const bool settled = menu_since_ >= 0 && now - menu_since_ >= 4;
      for (auto& n : career::Store().TakeNews()) {
        if (!notices || (n.cosmetic && !cosmetics)) continue;
        if (n.cosmetic) held_.emplace_back(std::move(n.title), std::move(n.detail));
        else rexglue_guide::Notify(std::move(n.title), std::move(n.detail));
      }
      if (settled) {
        for (auto& [title, detail] : held_) rexglue_guide::Notify(std::move(title), std::move(detail));
        held_.clear();
      }
      if (today.day != day_) {
        day_ = today.day;
        career::Store().Visit(today);
      }
      // The game reports its menu while it is still coming in (over the PopCap intro),
      // so nothing of ours shows until it has been up a moment.
      if (!s.menu) menu_up_ = -1;
      else if (menu_up_ < 0) menu_up_ = now;
      loaded_ |= menu_up_ >= 0 && now - menu_up_ >= kMenuSettle;
      state_ = s;
      feedback::Enabled() = hud_settings.controller_effects.Get();
      feedback::Update(s.playing, hit, now < raid_until_);
    }
    return state_;
  }
  bool loaded() const { return loaded_; }  // the main menu has finished loading, once since the game started

 private:
  static constexpr double kMenuSettle = 1.5;  // seconds
  double menu_up_ = -1;
  bool loaded_ = false;
  signals::State state_;
  double next_ = 0, raid_until_ = 0, counted_until_ = 0;
  bool complete_ = false, scored_ = false;
  double menu_since_ = -1;  // when the main menu came up with the Guide closed
  std::vector<std::pair<std::string, std::string>> held_;  // unlock notices waiting for it
  int mission_ = -1;  // of the mission being played, none at the menu
  std::int64_t day_ = 0;
};

class HudDialog final : public rex::ui::DialogBase {
 public:
  explicit HudDialog(rex::ui::IUISystem& ui) : ui_(ui) {}

  bool Draw(ImGuiIO&) override {
    const auto* title = REX_RUNTIME();
    const bool running = title && title->IsRunning() && title->GetTitleID() == kTitleId;
    const bool exclusive = ui_.IsExclusiveInputActive();
    if (local_playtime) local_playtime->Observe(running && ui_.IsFocused(),playtime::Now());
    const auto doing = follow_.Tick(running);
    // OBS browser source: only "menu" or "playing", and nothing while the Guide is open.
    const auto token = obs_state_.Configure(hud_settings.obs_public_status.Get());
    if (obs_state_.Enabled() != obs_.Listening()) obs_state_.Enabled() ? (void)obs_.Start() : obs_.Stop();
    if (obs_state_.Enabled())
      (void)obs_state_.Publish(token, !running || exclusive || !doing.known ? streamer_obs::PublicPhase::kUnknown
          : doing.playing ? streamer_obs::PublicPhase::kPlaying : streamer_obs::PublicPhase::kMainMenu);
    music::Pause(!ui_.IsFocused());
    presence_.Tick(running && hud_settings.discord_rich_presence.Get() &&
                       !discord::SettingOn("rexliveless.streamer_mode", false), doing);
    pointer::usable = running && !exclusive && ui_.IsFocused();
    Crosshair(pointer::usable);
    if (!running || exclusive) return true;
    const auto* viewport = ImGui::GetMainViewport();
    if (!viewport || viewport->WorkSize.x <= 0 || viewport->WorkSize.y <= 0) return true;
    const auto time = std::time(nullptr);
    if (time != std::time_t{-1} && time / 60 != minute_) {
      minute_ = time / 60;
      clock_ = FormatClock(time);
    }
    // Nothing over the startup logos and intro.
    if (clock_.empty() || !follow_.loaded()) return true;
    main_menu_loaded = true;
    // Read every frame: the extras must change screens with the game, not a quarter second later.
    const auto screen = running ? signals::Read() : signals::State{};

    const bool show_fps = hud_settings.show_fps.Get();
    if (show_fps) {
      const double now = ImGui::GetTime();
      if (now >= sample_after_) {
        sample_after_ = now + 0.25;
        const auto* graphics = REX_GRAPHICS();
        const auto stats = graphics ? graphics->GetFrameStats() : rex::gpu::FrameStats{};
        if (stats.frame_count >= 2 && std::isfinite(stats.fps) && stats.fps > 0) {
          std::snprintf(fps_, sizeof fps_, "%ld FPS", std::lround(std::min(stats.fps, 9999.0)));
        } else {
          std::snprintf(fps_, sizeof fps_, "-- FPS");
        }
      }
    }

    char line[48]{};
    const char* label = clock_.c_str();
    const bool show_clock = hud_settings.show_clock.Get();
    if (show_fps && show_clock) {
      std::snprintf(line, sizeof line, "%s  |  %s", clock_.c_str(), fps_);
      label = line;
    } else if (!show_clock) {
      label = show_fps ? fps_ : "";
    }
    auto* font = hud_font ? hud_font : ImGui::GetFont();
    const auto picture = menu_overlay::Picture();
    const float scale = 0.85f * std::clamp(picture.size.y / 540.0f, 0.3f, 4.0f);  // the ticker matches
    const bool high_contrast = hud_settings.high_contrast.Get();
    const float size = (high_contrast ? 16 : 13) * scale;
    const ImVec2 edge{picture.pos.x + picture.size.x - 16 * scale,
                      picture.pos.y + 10 * scale};
    const float width = *label ? font->CalcTextSizeA(size, FLT_MAX, 0, label).x + 18 * scale : 0;
    if (width + 32 * scale > picture.size.x) return true;
    if (screen.front && hud_settings.menu_extras.Get()) {
      menu_overlay::Draw(font, width, {.ticker = hud_settings.show_ticker.Get(),
          .challenges = hud_settings.show_challenges.Get(), .matches = hud_settings.show_active_matches.Get(),
          .credits = hud_settings.show_credits.Get(), .back_bar = screen.back_bar});
    } else if (screen.known && !screen.front && !screen.playing)
      menu_overlay::DrawLobby(font, hud_settings.show_cosmetics.Get(), screen.seats);
    if (!*label) return true;
    const ImVec2 start{edge.x - width, edge.y};
    const ImVec2 end{edge.x, edge.y + size + 8 * scale};
    auto* draw = ImGui::GetBackgroundDrawList();
    const auto background = high_contrast ? IM_COL32(0, 0, 0, 255) : IM_COL32(36, 12, 20, 245);
    const auto border = high_contrast ? IM_COL32(255, 255, 255, 255) : IM_COL32(209, 154, 79, 132);
    const auto text = high_contrast ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 217, 133, 255);
    draw->AddRectFilled(start, end, background, 5 * scale);
    draw->AddRect(start, end, border, 5 * scale);
    guide_lang::AddText(*draw, font, size, {start.x + 9 * scale, start.y + 4 * scale}, text, label);
    return true;
  }

 private:
  // The system pointer is small and white, hard to follow over explosions: draw our own while it aims.
  void Crosshair(bool usable) {
    auto* input = pointer::input.load();
    // With the crosshair turned off the system pointer stays for the mouse to aim with.
    const bool aiming = usable && input && pointer::Now() - pointer::aimed_at.load() < 150 &&
                        (pointer::pad.load() || hud_settings.aim_crosshair.Get());
    if (aiming != cursor_hidden_) {
      aiming ? SDL_HideCursor() : SDL_ShowCursor();
      cursor_hidden_ = aiming;
    }
    if (!aiming || pointer::pad.load()) return;
    const auto at = input->GetPointer();
    const auto& io = ImGui::GetIO();
    if (!at.has_position || !at.window_width || !at.window_height || io.DisplaySize.x <= 0) return;
    const ImVec2 c{at.x * io.DisplaySize.x / at.window_width, at.y * io.DisplaySize.y / at.window_height};
    const float r = std::min(io.DisplaySize.y, io.DisplaySize.x * 9 / 16) * 0.028f;  // of the 16:9 picture
    auto* draw = ImGui::GetForegroundDrawList();
    const ImU32 dark = IM_COL32(0, 0, 0, 230), bright = IM_COL32(70, 255, 90, 255);
    for (const auto& [color, grow] : {std::pair{dark, r * 0.14f}, std::pair{bright, 0.0f}}) {
      const float width = r * 0.13f + grow;
      draw->AddCircle(c, r, color, 48, width);
      for (const ImVec2 d : {ImVec2{1, 0}, ImVec2{-1, 0}, ImVec2{0, 1}, ImVec2{0, -1}})
        draw->AddLine({c.x + d.x * r * 0.55f, c.y + d.y * r * 0.55f}, {c.x + d.x * r * 1.5f, c.y + d.y * r * 1.5f},
                      color, width);
      draw->AddCircleFilled(c, r * 0.1f + grow * 0.5f, color);
    }
  }
  bool cursor_hidden_ = false;
  rex::ui::IUISystem& ui_;
  std::time_t minute_ = -1;
  std::string clock_;
  double sample_after_ = 0;
  streamer_obs::State obs_state_;
  streamer_obs::BrowserSource obs_{obs_state_};
  Follow follow_;
  discord::Presence presence_;
  char fps_[16] = "-- FPS";
};

std::unique_ptr<rex::ui::IDialog> CreateHud(rex::ui::IUISystem& ui) {
  return std::make_unique<HudDialog>(ui);
}
}  // namespace

bool MainMenuLoaded() { return main_menu_loaded; }
bool SkipIntro() { return hud_settings.skip_intro_videos.Get(); }
void StartPlaytime(const std::filesystem::path& user_root) {
  local_playtime.reset();
  if (!user_root.empty() && user_root.is_absolute())
    local_playtime=std::make_unique<playtime::Tracker>(user_root.lexically_normal());
}
void StopPlaytime() { local_playtime.reset(); }
void ResetPlaytimeInterval() { if(local_playtime) local_playtime->ResetInterval(); }
LocalPlaytimeStatus ReadLocalPlaytime() {
  if(!local_playtime)return {};
  const auto status=local_playtime->Snapshot();
  return {status.available?playtime::Format(status.elapsed):std::string{},status.available,status.write_pending};
}

rex::Result<void> RegisterHudSettings(rex::SettingsRegistry& settings) {
  return settings.Register(hud_settings);
}

rex::Result<void> AttachHud(rex::ui::IUISystem& ui, const std::filesystem::path&) {
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;
  guide_lang::LoadLanguageFont();  // this overlay attaches before the Guide does
  config.GlyphExcludeRanges = guide_lang::kShapedRange;
  hud_font = ui.GetFonts().AddFontFromMemoryTTF(
      const_cast<unsigned char*>(kHeavyWeaponHudFont), sizeof(kHeavyWeaponHudFont), 18.0f, &config);
  guide_lang::MergeLanguageFont(&ui.GetFonts(), 18.0f);
  const rex::ui::OverlayConfig overlays[] = {{kHudName, {}, CreateHud}};
  REX_TRY_VOID(ui.AddOverlays(overlays));
  ui.ShowOverlay(kHudName, true);
  return rex::Ok();
}

}  // namespace heavy_weapon

