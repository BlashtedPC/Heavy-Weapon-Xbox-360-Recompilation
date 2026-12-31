#pragma once
#include "hw_key_layout.h"
#include <SDL3/SDL_video.h>
#include "guide/guide-source/lang/guide_fonts.h"
// Heavy Weapon's Game Settings page, laid out like UNO 2.0.1's (same category
// tabs, same Save / Discard / Restore Defaults). Rows whose setting the SDK does
// not register are left out. UNO's removed settings do not apply here.
#include "HeavyWeaponControlsMenu.h"
#include "HeavyWeaponControllerMenu.h"
#include <rex/app/app.h>
#include <rex/settings_registry.h>
#include <rexglue_guide/guide.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace heavy_weapon {
class GuideSettings {
  using Menu = rexglue_guide::Menu;
  struct Row { const char* group; const char* label; const char* key; };
  static constexpr Row rows_[]{
      {"Display", "Language", "heavy_weapon_display.language"},
      {"Display", "Window Mode", "ui.fullscreen"},
      {"Display", "Monitor", "ui.monitor"},
      {"Display", "Skip Intro Videos", "heavy_weapon.skip_intro_videos"},
      {"Display", "Show FPS", "heavy_weapon.show_fps"},
      {"Display", "Show Cosmetics", "heavy_weapon.show_cosmetics"},
      {"Display", "Main menu extras", "heavy_weapon.menu_extras"},
      {"Display", "Show Clock", "heavy_weapon.show_clock"},
      {"Display", "Show Heavy Weapon Daily", "heavy_weapon.show_ticker"},
      {"Display", "Show Challenges", "heavy_weapon.show_challenges"},
      {"Display", "Show Active Matches", "heavy_weapon.show_active_matches"},
      {"Display", "Show Welcome and Credits", "heavy_weapon.show_credits"},
      {"Display", "Show Unlock Notifications", "heavy_weapon.show_unlock_notices"},
      {"Display", "VSync", "gpu.vsync"},
      {"Display", "Graphics API", "gpu.driver"},
      {"Display", "Render Resolution", "heavy_weapon_display.render_resolution"},
      {"Display", "Anti-aliasing", "gpu.xenos.swap_post_effect"},
      {"VR", "VR virtual screen", "heavy_weapon_display.vr_enabled"},
      {"VR", "VR pointer", "heavy_weapon_display.vr_input_mode"},
      {"VR", "Gaze select time (ms)", "heavy_weapon_display.vr_gaze_dwell_ms"},
      {"Privacy", "OBS overlay", "heavy_weapon.obs_public_status"},
      {"Display", "Color-Vision Support", "gpu.d3d12.color_vision"},
      {"Display", "High-Contrast Mode", "gpu.d3d12.high_contrast"},
      {"Display", "High-Contrast Clock", "heavy_weapon.high_contrast"},
      {"Audio", "Mono Audio", "apu.sdl.mono"},
      {"Audio", "Mute audio", "apu.mute"},
      {"Controls", "Controller vibration", "hid.vibration"},
      {"Controls", "Button prompts", "heavy_weapon_display.button_prompts"},
      {"Controls", "Triggers and light bar", "heavy_weapon.controller_effects"},
      {"Controls", "Controller left-stick deadzone", "hid.left_stick_deadzone"},
      {"Controls", "Guide button", "hid.guide_button"},
      {"Keyboard & Mouse", "Large Aiming Crosshair", "heavy_weapon.aim_crosshair"},
      {"Keyboard & Mouse", "RexLiveless Guide", "rexliveless.guide_key"},
      {"Privacy", "Discord Rich Presence", "heavy_weapon.discord_rich_presence"},
      {"Privacy", "Streamer Mode", "rexliveless.streamer_mode"}};

  static bool Editable(const rex::SettingBase& f) {
    return !f.IsFrozen() && f.GetLayer() != rex::SettingLayer::kEnvironment &&
           f.GetLayer() != rex::SettingLayer::kCommandLine;
  }

 public:
  void Draw(Menu& menu) {
    static const std::vector<std::string> groups{"Display", "Online", "Audio", "Controls",
                                                 "Keyboard & Mouse", "Privacy", "VR"};
    menu.Tabs("Settings Categories", &group_, groups);
    const std::string_view group =
        group_ >= 0 && size_t(group_) < groups.size() ? std::string_view(groups[group_]) : "";
    for (const auto& r : rows_)
      if (group == r.group) DrawRow(menu, r);
    if (group == "Display") {
      menu.Text("The Guide uses this language. The game's own text uses it where the game has it.", Menu::Tone::kDim);
    } else if (group == "Online") {
      menu.Button("Show Other Players' Avatars", {.detail = "Unsupported", .disabled = true});
      menu.Text("This game does not support Xbox 360 avatars.", Menu::Tone::kDim);
    } else if (group == "Audio") {
      menu.Button("Voice Chat", {.detail = "Disabled", .disabled = true});
      menu.Text("RexLiveless does not currently support voice chat capabilities at this time.",
                Menu::Tone::kDim);
    } else if (group == "Controls") {
      menu.Page("Controller remapping",
                [](Menu& page) { controller_remap::DrawControllerMap(page); });
    } else if (group == "Keyboard & Mouse") {
      controls::DrawControls(menu, controls_status_);
    } else if (group == "VR") {
      menu.Text("Connect an OpenXR headset (Meta Quest Link, SteamVR and others) before starting Heavy Weapon.",
                Menu::Tone::kDim);
    } else if (group == "Privacy") {
      menu.Text("OBS overlay: add http://127.0.0.1:19464/ as a Browser source. It only shows whether you are in a "
                "menu or playing.", Menu::Tone::kDim);
      menu.Text("Discord shows whether you are in the menus, on a mission or in Survival. Streamer Mode "
                "hides it.", Menu::Tone::kDim);
    }
    menu.Text("Changes marked restart required take effect after reopening Heavy Weapon.",
              Menu::Tone::kDim);
    if (!status_.empty())
      menu.Text(status_, failed_ ? Menu::Tone::kError : Menu::Tone::kDim);
    if (menu.Button("Save Settings", {.disabled = draft_.empty()})) Save();
    if (menu.Button("Discard Changes and Reload")) {
      draft_.clear();
      status_.clear();
      failed_ = false;
    }
    if (menu.Button("Restore Defaults")) {
      for (const auto& r : rows_) {
        const auto f = REX_SETTINGS().Find(r.key);
        if (!f || !Editable(*f.value())) continue;
        draft_[r.key] = f.value()->GetDefaultText();
      }
      status_ = "Defaults selected. Save Settings to keep them.";
      failed_ = false;
    }
  }

 private:
  void DrawRow(Menu& menu, const Row& r) {
    const auto found = REX_SETTINGS().Find(r.key);
    if (!found) return;
    const auto& f = *found.value();
    const std::string_view key(r.key);
    const auto& c = f.GetConstraints();
    const auto type = f.GetType();
    std::string name = r.label;
    if (c.mode == rex::SettingMode::kRequiresRestart) name += " (restart required)";
    auto value = f.GetText();
    if (auto it = draft_.find(r.key); it != draft_.end()) value = it->second;
    if (!Editable(f)) {
      // Fixed by a launch option: show the choice's name, not the stored value.
      std::string shown = keys::IsKeySetting(key) ? keys::ToLayout(value) : value;
      if (key == "heavy_weapon_display.language") {
        shown = "System language";
        for (const auto code : guide_lang::kCodes)
          if (value == code) shown = guide_lang::LanguageName(code);
      } else if (key == "ui.fullscreen") {
        const auto exclusive = REX_SETTINGS().Find("ui.fullscreen_exclusive");
        shown = value != "true" ? "Windowed"
                : exclusive && exclusive.value()->GetText() == "true" ? "Fullscreen" : "Borderless";
      } else if (key == "ui.monitor") {
        if (value == "0") shown = "Default";
      } else if (type == rex::SettingType::kBool) {
        shown = value == "true" || value == "1" ? "On" : "Off";
      }
      menu.Button(name, {.detail = shown, .disabled = true, .hint = "Set at startup"});
      return;
    }
    auto set = [&](std::string v) {
      if (v == f.GetText()) draft_.erase(r.key);
      else draft_[r.key] = std::move(v);
    };
    if (key == "ui.fullscreen") {
      // Borderless covers the screen; exclusive takes the display over.
      const auto exclusive = REX_SETTINGS().Find("ui.fullscreen_exclusive");
      if (!exclusive) return;
      auto x = exclusive.value()->GetText();
      if (auto it = draft_.find("ui.fullscreen_exclusive"); it != draft_.end()) x = it->second;
      static const std::vector<std::string> modes{"Fullscreen", "Borderless", "Windowed"};
      int i = value != "true" ? 2 : x == "true" ? 0 : 1;
      if (menu.Choice(name, &i, modes) && i >= 0 && i < 3) {
        set(i == 2 ? "false" : "true");
        const std::string wanted = i == 0 ? "true" : "false";
        if (wanted == exclusive.value()->GetText()) draft_.erase("ui.fullscreen_exclusive");
        else draft_["ui.fullscreen_exclusive"] = wanted;
      }
      return;
    }
    if (type == rex::SettingType::kBool) {
      bool b = value == "true" || value == "1";
      if (menu.Toggle(name, &b)) set(b ? "true" : "false");
      return;
    }
    if (key == "heavy_weapon_display.render_resolution") {
      static const char* const values[]{"auto", "720p", "1080p", "1440p", "4k", "5k", "8k"};
      const std::vector<std::string> labels{"Desktop", "720p", "1080p", "1440p", "4K", "5K", "8K"};
      int i = 0;
      for (int n = 0; n < 7; ++n)
        if (value == values[n]) i = n;
      if (menu.Choice(name, &i, labels) && i >= 0 && i < 7) set(values[i]);
      return;
    }
    if (key == "heavy_weapon_display.language") {
      // The system's, then every language in the table. A change applies after a restart.
      std::vector<std::string> labels{"System language"};
      for (const auto code : guide_lang::kCodes) labels.emplace_back(guide_lang::LanguageName(code));
      int i = 0;
      for (std::size_t n = 0; n < guide_lang::kCodes.size(); ++n)
        if (value == guide_lang::kCodes[n]) i = int(n) + 1;
      if (menu.Choice(name, &i, labels) && i >= 0 && i <= int(guide_lang::kCodes.size()))
        set(i ? std::string(guide_lang::kCodes[std::size_t(i - 1)]).c_str() : "system");
      return;
    }
    if (key == "ui.monitor") {
      int count = 0;
      SDL_free(SDL_GetDisplays(&count));
      std::vector<std::string> labels{"Default"};
      for (int n = 1; n <= count; ++n) labels.push_back(std::to_string(n));
      int i = int(std::strtol(value.c_str(), nullptr, 10));
      if (i < 0 || i >= int(labels.size())) i = 0;
      if (menu.Choice(name, &i, labels) && i >= 0 && size_t(i) < labels.size()) set(std::to_string(i));
      return;
    }
    if (key == "gpu.xenos.swap_post_effect") {
      // Off or standard FXAA only; the runtime's "fxaa_extreme" is not offered.
      static const std::vector<std::string> labels{"Off", "Standard"};
      int i = value == "none" || value.empty() ? 0 : 1;
      if (menu.Choice(name, &i, labels)) set(i ? "fxaa" : "none");
      return;
    }
    if (key == "heavy_weapon_display.button_prompts") {
      static const char* const values[]{"auto", "xbox", "playstation", "switch", "steam", "keyboard"};
      const std::vector<std::string> labels{"Match my controller", "Xbox", "PlayStation", "Nintendo Switch",
                                            "Steam", "Keyboard"};
      int i = 0;
      for (int n = 0; n < 6; ++n)
        if (value == values[n]) i = n;
      if (menu.Choice(name, &i, labels) && i >= 0 && i < 6) set(values[i]);
      return;
    }
    if (key == "heavy_weapon_display.vr_input_mode") {
      static const char* const values[]{"controller", "hands", "gaze"};
      const std::vector<std::string> labels{"Controllers", "Hand pinch", "Gaze"};
      int i = value == "hands" ? 1 : value == "gaze" ? 2 : 0;
      if (menu.Choice(name, &i, labels) && i >= 0 && i < 3) set(values[i]);
      return;
    }
    if (key == "heavy_weapon_display.vr_gaze_dwell_ms") {
      int v = int(std::strtol(value.c_str(), nullptr, 10));
      if (menu.Number(name, &v, 750, 5000, 250)) set(std::to_string(v));
      return;
    }
    if (key == "gpu.d3d12.color_vision") {
      const std::vector<std::string> modes{"Off", "Deuteranopia", "Protanopia", "Tritanopia"};
      int i = std::clamp(int(std::strtol(value.c_str(), nullptr, 10)), 0, 3);
      if (menu.Choice(name, &i, modes)) set(std::to_string(i));
      return;
    }
    const auto& allowed = c.allowed;
    if (!allowed.empty()) {
      const auto it = std::find(allowed.begin(), allowed.end(), value);
      int i = it == allowed.end() ? 0 : int(it - allowed.begin());
      if (menu.Choice(name, &i, allowed) && i >= 0 && size_t(i) < allowed.size()) set(allowed[i]);
      return;
    }
    if (c.min && c.max && *c.max > *c.min) {
      if (type == rex::SettingType::kF64) {
        float v = float(std::strtod(value.c_str(), nullptr));
        if (menu.Slider(name, &v, float(*c.min), float(*c.max))) set(std::to_string(v));
      } else {
        int v = int(std::strtol(value.c_str(), nullptr, 10));
        if (menu.Number(name, &v, int(*c.min), int(*c.max))) set(std::to_string(v));
      }
      return;
    }
    const bool keyed = keys::IsKeySetting(key);
    if (keyed) value = keys::ToLayout(value);
    if (type == rex::SettingType::kString && menu.TextField(name, &value, 96))
      set(keyed ? keys::FromLayout(value) : std::move(value));
  }

  void Save() {
    bool restart = false;
    std::vector<std::pair<std::string, std::string>> changed;
    const auto undo = [&] {
      for (auto it = changed.rbegin(); it != changed.rend(); ++it)
        (void)REX_SETTINGS().SetText(it->first, it->second);
    };
    for (const auto& [key, value] : draft_) {
      const auto f = REX_SETTINGS().Find(key);
      const auto old = f ? f.value()->GetText() : std::string{};
      if (!f || !Editable(*f.value()) || !REX_SETTINGS().SetText(key, value)) {
        undo();
        status_ = "Could not apply " + key + ". Review your settings.";
        failed_ = true;
        return;
      }
      changed.emplace_back(key, old);
      restart |= f.value()->GetConstraints().mode == rex::SettingMode::kRequiresRestart;
    }
    if (!rex::app::SaveSettings()) {
      undo();
      status_ = "Could not save settings. Try again.";
      failed_ = true;
      return;
    }
    draft_.clear();
    status_ = restart ? "Saved. Restart Heavy Weapon to apply the marked settings."
                      : "Settings saved.";
    failed_ = false;
  }

  int group_{};
  std::map<std::string, std::string> draft_;
  std::string status_, controls_status_;
  bool failed_{};
};
}  // namespace heavy_weapon
