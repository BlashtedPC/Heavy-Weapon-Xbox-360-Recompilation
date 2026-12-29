#pragma once
// The Guide's Progression, Cosmetics and Custom Music pages.
#include "hw_career.h"
#include "hw_country_flags.h"
#include "hw_music.h"
#include "ui.h"
#include <rexglue_guide/guide.h>
#include <imgui.h>
#include <cmath>
#include <string>
#include <vector>

namespace heavy_weapon::career {
using Menu = rexglue_guide::Menu;

inline ImU32 Rgb(std::uint32_t c) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, 255); }
inline ImU32 TankColor(const Cosmetic& c) {
  float r, g, b;
  ImGui::ColorConvertHSVtoRGB(std::fmod(82 + c.hue + 720, 360.f) / 360, std::min(1.f, 0.75f * c.saturation),
                              std::min(1.f, 0.55f * c.value), r, g, b);
  return ImGui::ColorConvertFloat4ToU32({r, g, b, 1});
}

// A swatch of the cosmetic: a little tank, or the plate and frame colours.
inline Menu::PreviewPainter Swatch(const Cosmetic& c) {
  return [&c](rexglue_guide::ui::Textures&, ImDrawList& draw, float x, float y, float size, bool) {
    if (c.slot == Slot::kTank) {
      const auto paint = TankColor(c);
      draw.AddRectFilled({x + size * .08f, y + size * .62f}, {x + size * .92f, y + size * .82f}, IM_COL32(40, 40, 40, 255), size * .1f);
      draw.AddRectFilled({x + size * .14f, y + size * .44f}, {x + size * .86f, y + size * .66f}, paint, size * .06f);
      draw.AddCircleFilled({x + size * .46f, y + size * .44f}, size * .17f, paint);
      draw.AddLine({x + size * .5f, y + size * .38f}, {x + size * .82f, y + size * .14f}, paint, size * .07f);
      if (const auto* camo = CamoOf(c.id)) {  // the pattern, over hull and turret
        constexpr int kAcross = 18;
        const float cell = size * .72f / kAcross;
        for (int row = 0; row < 10; ++row)
          for (int column = 0; column < kAcross; ++column) {
            const float left = x + size * .14f + column * cell, top = y + size * .29f + row * cell;
            const bool hull = top >= y + size * .44f && top + cell <= y + size * .66f + 1;
            const float dx = left + cell / 2 - (x + size * .46f), dy = top + cell / 2 - (y + size * .44f);
            if (hull || (dy < 0 && dx * dx + dy * dy < size * size * .026f))
              draw.AddRectFilled({left, top}, {left + cell, top + cell}, Rgb(CamoAt(*camo, column * 3.f, row * 3.f)));
          }
      }
    } else {
      draw.AddRectFilled({x + size * .06f, y + size * .22f}, {x + size * .94f, y + size * .78f}, Rgb(c.color), size * .08f);
      draw.AddRect({x + size * .06f, y + size * .22f}, {x + size * .94f, y + size * .78f}, Rgb(c.accent), size * .08f, 0, size * .07f);
    }
  };
}

// Country `flag` (1 is the first of kCountryFlagNames), `width` across.
inline void DrawFlag(ImDrawList* draw, unsigned flag, ImVec2 at, float width) {
  if (!flag || flag > kCountryFlagNames.size()) return;
  static constexpr std::uint8_t kAtlas[]{
#include "hw_country_flag_atlas.inc"
  };
  // Never freed: the window's textures are gone before the program's own objects are.
  static auto& textures = *new rexglue_guide::ui::Textures;
  const auto atlas = textures.Picture("country-flags", kAtlas);
  if (!atlas) return;
  const float x = float((flag - 1) % 16), y = float((flag - 1) / 16);
  rexglue_guide::ui::Image(draw, atlas, at, {at.x + width, at.y + width * 36 / 44}, IM_COL32_WHITE, 0,
                           {(x + .03f) / 16, (y + .03f) / 16}, {(x + .97f) / 16, (y + .97f) / 16});
}

inline std::string Rank(const Record& r) {
  if (r.master) return "Master Prestige";
  return (r.prestige ? "Prestige " + std::to_string(r.prestige) + "  -  " : std::string()) + "Level " + std::to_string(r.level);
}

inline void DrawProgression(Menu& menu) {
  const auto r = Store().Snapshot();
  const auto today = Now();
  menu.Header(Rank(r));
  if (r.level < kMaxLevel)
    menu.Progress("Level " + std::to_string(r.level + 1), float(r.xp) / float(LevelCost(r.level)),
                  std::to_string(r.xp) + " / " + std::to_string(LevelCost(r.level)) + " XP");
  menu.Text("Level 100 starts the next of 10 prestige ranks. Unlocks always stay.", Menu::Tone::kDim);

  const auto& weekend = WeekendGoal(today);
  if (today.weekend_window()) {
    menu.Header("Weekend Challenge");
    const bool current = r.weekend_id == today.weekend_id();
    const Tally done = current ? r.weekend : Tally{};
    menu.Button(weekend.text, {.detail = current && r.weekend_done ? "Complete" : done.Progress(weekend),
                               .sub = "Live now, until midnight",
                               .disabled = true});
  }
  const auto& season = SeasonGoal(today);
  menu.Header("Season Challenge");
  const Tally in_season = r.season_id == today.season_id() ? r.season : Tally{};
  menu.Button(season.text, {.detail = r.season_done && r.season_id == today.season_id() ? "Complete" : in_season.Progress(season),
                            .disabled = true});
  menu.Header("Daily Play Streak");
  menu.Button("Current streak", {.detail = std::to_string(r.streak) + " days", .disabled = true});
  menu.Button("Best streak", {.detail = std::to_string(r.best_streak) + " days", .disabled = true});
  menu.Text("7 days earns a nameplate, 30 days a tank skin.", Menu::Tone::kDim);
  const auto achievements = rexglue_guide::GetAchievementProgress();
  if (achievements.total)
    menu.Progress("Achievements", float(achievements.unlocked) / float(achievements.total),
                  std::to_string(achievements.unlocked) + " / " + std::to_string(achievements.total));
  menu.Header("Battlefield");
  menu.Button("Best score", {.detail = std::to_string(r.best_score), .disabled = true});
  menu.Button("Total points", {.detail = std::to_string(r.total.points), .disabled = true});
  menu.Button("Missions completed", {.detail = std::to_string(r.total.missions), .disabled = true});
  menu.Button("Games finished", {.detail = std::to_string(r.total.games), .disabled = true});
}

inline void DrawCosmetics(Menu& menu) {
  static int tab = 0;
  menu.Tabs("Cosmetics", &tab, {"Tank Skins", "Nameplates", "Frames", "Flag"});
  const auto r = Store().Snapshot();
  if (tab == 3) {
    std::vector<std::string> names{"None"};
    for (const auto name : kCountryFlagNames) names.emplace_back(name);
    int flag = r.flag;
    if (menu.Choice("Country flag", &flag, names)) Store().SetFlag(flag);
    if (flag > 0)
      menu.Button(names[std::size_t(flag)], {.sub = "Shown next to your name in online lobbies.", .disabled = true,
          .preview = [flag](rexglue_guide::ui::Textures&, ImDrawList& draw, float x, float y, float size, bool) {
            DrawFlag(&draw, unsigned(flag), {x, y + size * .1f}, size);
          }});
    else menu.Text("Optional. Shown next to your name in online lobbies.", Menu::Tone::kDim);
    return;
  }
  for (const auto& c : kCosmetics) {
    if (int(c.slot) != tab) continue;
    const bool owned = Store().Owns(c.id), equipped = r.equipped[std::size_t(c.slot)] == c.id;
    if (menu.Button(c.name, {.detail = equipped ? "Equipped" : owned ? "" : "Locked", .sub = std::string(c.how),
                             .disabled = !owned, .preview = Swatch(c)}))
      Store().Equip(c.id);
  }
  if (tab == 0) menu.Text("A tank skin is painted on the next time Heavy Weapon starts.", Menu::Tone::kDim);
  else menu.Text("Shown on your main menu and to others in online lobbies.", Menu::Tone::kDim);
}

inline void DrawMusic(Menu& menu, const bool stock_muted) {
  std::vector<std::string> ids{"", "*"}, labels{"Off (original soundtrack)", "Shuffle all tracks"};
  for (const auto& name : music::Playlists()) {
    ids.push_back("list:" + name);
    labels.push_back("Playlist: " + name);
    ids.push_back("mix:" + name);
    labels.push_back("Shuffle playlist: " + name);
  }
  for (const auto& name : music::TrackNames()) {
    ids.push_back("track:" + name);
    labels.push_back(name);
  }
  const auto choice = music::Choice();
  int index = 0;
  for (std::size_t i = 0; i < ids.size(); ++i)
    if (ids[i] == choice) index = int(i);
  if (menu.Choice("Custom Music", &index, labels)) music::Choose(ids[std::size_t(index)]);
  float volume = music::Volume();
  if (menu.Slider("Custom music volume", &volume, 0, 1)) music::SetVolume(volume);
  const auto playing = music::NowPlaying();
  if (!playing.empty() && menu.Button("Next track", {.sub = playing})) music::Next();
  menu.Text("Put .wav files in the Music folder, or one folder per playlist in Music/Playlists.", Menu::Tone::kDim);
  if (music::WantsStockMusicMuted() != stock_muted)
    menu.Text("Restart Heavy Weapon to " + std::string(stock_muted ? "bring back" : "silence") + " the original soundtrack.",
              Menu::Tone::kError);
}
}  // namespace heavy_weapon::career
