#pragma once
// The Guide's Progression, Cosmetics and Custom Music pages.
#include "hw_art.h"
#include "hw_career.h"
#include "hw_country_flags.h"
#include <algorithm>
#include <array>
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
// The cosmetic itself, small: the plate, or the frame around an empty square.
inline Menu::PreviewPainter Swatch(const Cosmetic& c) {
  return [&c](rexglue_guide::ui::Textures&, ImDrawList& draw, float x, float y, float size, bool) {
    if (c.slot == Slot::kNameplate)
      art::Plate(&draw, {x, y + size * .28f}, {x + size, y + size * .72f}, c.id, c.color, c.accent);
    else
      art::Frame(&draw, {x + size * .04f, y + size * .04f}, {x + size * .96f, y + size * .96f}, size * .14f, c.id,
                 c.color, c.accent);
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
  menu.Text("7 days earns a nameplate, 30 days a frame.", Menu::Tone::kDim);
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
  menu.Tabs("Cosmetics", &tab, {"Nameplates", "Frames", "Flag"});
  const auto r = Store().Snapshot();
  if (tab == 2) {
    // UNO's picker: a search box over every country, A to Z.
    static const auto order = [] {
      std::array<unsigned, kCountryFlagNames.size()> ids{};
      for (unsigned i = 0; i < ids.size(); ++i) ids[i] = i + 1;
      std::sort(ids.begin(), ids.end(),
                [](unsigned a, unsigned b) { return kCountryFlagNames[a - 1] < kCountryFlagNames[b - 1]; });
      // Where most players are: these come first.
      auto next = ids.begin();
      for (const std::string_view top : {"United States (US)", "Canada (CA)", "United Kingdom (GB)"}) {
        const auto at = std::find_if(next, ids.end(), [top](unsigned id) { return kCountryFlagNames[id - 1] == top; });
        if (at != ids.end()) std::rotate(next++, at, at + 1);
      }
      return ids;
    }();
    const auto folded = [](std::string_view text) {
      std::string result(text);
      for (auto& ch : result)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch + 'a' - 'A');
      return result;
    };
    static std::string query;
    // The search lasts while the list is on screen: come back and it's empty.
    static int shown = 0;
    const int frame = ImGui::GetFrameCount();
    if (frame - shown > 2) query.clear();
    shown = frame;
    menu.TextField("Find country", &query, 32);
    if (menu.Button("Off", {.detail = r.flag ? "" : "Equipped"})) Store().SetFlag(0);
    const auto search = folded(query);
    for (const unsigned id : order) {
      const auto name = kCountryFlagNames[id - 1];
      if (!search.empty() && folded(name).find(search) == std::string::npos) continue;
      if (menu.Button(std::string(name),
                      {.detail = int(id) == r.flag ? "Equipped" : "",
                       .preview = [id](rexglue_guide::ui::Textures&, ImDrawList& draw, float x, float y, float size,
                                       bool) { DrawFlag(&draw, id, {x, y + size * .1f}, size); }}))
        Store().SetFlag(int(id));
    }
    menu.Text("Shown next to your name in online lobbies.", Menu::Tone::kDim);
    return;
  }
  for (const auto& c : kCosmetics) {
    if (int(c.slot) != tab + 1) continue;
    const bool owned = Store().Owns(c.id), equipped = r.equipped[std::size_t(c.slot)] == c.id;
    if (menu.Button(c.name, {.detail = equipped ? "Equipped" : owned ? "" : "Locked", .sub = std::string(c.how),
                             .disabled = !owned, .preview = Swatch(c)}))
      Store().Equip(c.id);
  }
  menu.Text("Shown next to your name in online lobbies.", Menu::Tone::kDim);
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
