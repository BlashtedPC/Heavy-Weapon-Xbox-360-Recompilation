#pragma once
// Levels, prestige, streaks, weekend and seasonal challenges, and the cosmetics they unlock.
// Plain logic over the player's local record; nothing here touches the game.
#include <cmath>
#include <condition_variable>
#include <thread>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

namespace heavy_weapon::career {
using namespace std::chrono;

enum class Slot { kTank, kNameplate, kFrame };
struct Cosmetic {
  std::string_view id, name, how;
  Slot slot;
  float hue;         // tank: degrees added to the paint's hue
  float saturation;  // tank: multiplies the paint's saturation
  float value;       // tank: multiplies brightness
  std::uint32_t color, accent;  // nameplates and frames, 0xRRGGBB
};
// Each tank skin is its own camouflage: woodland blotches, digital squares, tiger stripes or angular splinters,
// in four colours.
enum class Pattern { kWoodland, kDigital, kTiger, kSplinter };
struct Camo {
  std::string_view id;
  Pattern pattern;
  std::uint32_t colors[4];
};
inline constexpr std::array kCamos{
    Camo{"tank.founder", Pattern::kWoodland, {0xB07A3A, 0x6B4420, 0xD9A860, 0x332012}},
    Camo{"tank.streak", Pattern::kSplinter, {0x6C737B, 0x3D434B, 0x9AA2AA, 0x202327}},
    Camo{"tank.weekend", Pattern::kTiger, {0x8A4FC0, 0x231235, 0xB77AE0, 0x231235}},
    Camo{"tank.spring", Pattern::kDigital, {0x4FA36C, 0x2C6B8F, 0xA5D88F, 0x234A3A}},
    Camo{"tank.summer", Pattern::kDigital, {0xD2B57C, 0xA8864F, 0xEAD7A6, 0x7A5C35}},
    Camo{"tank.fall", Pattern::kWoodland, {0xB4501F, 0x6E2E16, 0xD99030, 0x3A2416}},
    Camo{"tank.winter", Pattern::kSplinter, {0xE8EEF2, 0x9FB2C4, 0xFFFFFF, 0x55697C}},
    Camo{"tank.holiday", Pattern::kTiger, {0xD6252B, 0xF4F4F4, 0xB0151C, 0xF4F4F4}},
    Camo{"tank.master", Pattern::kSplinter, {0x7FE3EE, 0x2F8FB8, 0xE8FDFF, 0x1B4F73}}};
inline const Camo* CamoOf(std::string_view id) {
  for (const auto& camo : kCamos)
    if (camo.id == id) return &camo;
  return nullptr;
}
// The colour of the pattern at a pixel of the tank's picture.
inline std::uint32_t CamoAt(const Camo& camo, float x, float y) {
  const auto hash = [](int ix, int iy) {
    std::uint32_t h = std::uint32_t(ix) * 374761393u + std::uint32_t(iy) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
  };
  const auto noise = [&](float u, float v) {
    const float fu = std::floor(u), fv = std::floor(v);
    const int iu = int(fu), iv = int(fv);
    float a = u - fu, b = v - fv;
    a = a * a * (3 - 2 * a);
    b = b * b * (3 - 2 * b);
    const float top = hash(iu, iv) + (hash(iu + 1, iv) - hash(iu, iv)) * a;
    const float bottom = hash(iu, iv + 1) + (hash(iu + 1, iv + 1) - hash(iu, iv + 1)) * a;
    return top + (bottom - top) * b;
  };
  float n = 0;
  switch (camo.pattern) {
    case Pattern::kWoodland: n = noise(x / 8, y / 6); break;
    case Pattern::kDigital: n = noise(std::floor(x / 3) * 3 / 9, std::floor(y / 3) * 3 / 7); break;
    case Pattern::kTiger: n = std::fmod((x + y * 1.4f) / 17 + noise(x / 9, y / 9) * .8f, 1.f); break;
    case Pattern::kSplinter: {
      const float u = (x + y * .9f) / 11, v = (y - x * .5f) / 9;
      n = hash(int(std::floor(u)), int(std::floor(v)));
      break;
    }
  }
  return camo.colors[n < .34f ? 0 : n < .52f ? 1 : n < .72f ? 2 : 3];
}

// The first of each slot is what everyone starts with.
inline constexpr std::array kCosmetics{
    Cosmetic{"tank.standard", "Standard Issue", "Yours from the start", Slot::kTank, 0, 1, 1, 0, 0},
    Cosmetic{"tank.founder", "Founder's Bronze", "Play before January 1, 2027", Slot::kTank, -52, 1.15f, 1.45f, 0, 0},
    Cosmetic{"tank.streak", "Iron Habit", "Play 30 days in a row", Slot::kTank, 0, 0.08f, 0.8f, 0, 0},
    Cosmetic{"tank.weekend", "Weekend Warpaint", "Finish 4 weekend challenges", Slot::kTank, 150, 1.15f, 1, 0, 0},
    Cosmetic{"tank.spring", "Spring Thaw", "Finish the spring challenge", Slot::kTank, 215, 0.8f, 1.15f, 0, 0},
    Cosmetic{"tank.summer", "Desert Sun", "Finish the summer challenge", Slot::kTank, -37, 0.75f, 1.7f, 0, 0},
    Cosmetic{"tank.fall", "Autumn Rust", "Finish the fall challenge", Slot::kTank, -67, 1.2f, 1.1f, 0, 0},
    Cosmetic{"tank.winter", "Winter Camo", "Finish the winter challenge", Slot::kTank, 95, 0.35f, 1.35f, 0, 0},
    Cosmetic{"tank.holiday", "Candy Cane", "Play between Thanksgiving and December 25", Slot::kTank, -87, 1.3f, 1.35f, 0, 0},
    Cosmetic{"tank.master", "Diamond", "Master Prestige", Slot::kTank, 80, 0.55f, 1.5f, 0, 0},

    Cosmetic{"plate.recruit", "Recruit", "Yours from the start", Slot::kNameplate, 0, 1, 1, 0x39492B, 0xB9C99A},
    Cosmetic{"plate.founder", "Founder", "Play before January 1, 2027", Slot::kNameplate, 0, 1, 1, 0x5A3A14, 0xE0A959},
    Cosmetic{"plate.streak", "Seven Days Straight", "Play 7 days in a row", Slot::kNameplate, 0, 1, 1, 0x20354F, 0x7FB4F0},
    Cosmetic{"plate.weekend", "Weekend Gunner", "Finish a weekend challenge", Slot::kNameplate, 0, 1, 1, 0x3B1F4F, 0xD79BF2},
    Cosmetic{"plate.holiday", "Holiday Cheer", "Play between Thanksgiving and December 25", Slot::kNameplate, 0, 1, 1, 0x5B1417, 0x8FE08A},
    Cosmetic{"plate.newyear", "New Year", "Play from January 1 to 3", Slot::kNameplate, 0, 1, 1, 0x1B1B3A, 0xF5D76E},
    Cosmetic{"plate.valentine", "Valentine", "Play from February 10 to 14", Slot::kNameplate, 0, 1, 1, 0x6B1838, 0xFFB3C7},
    Cosmetic{"plate.spring", "Lucky Shot", "Play from March 15 to 17", Slot::kNameplate, 0, 1, 1, 0x14502A, 0xB6F09C},
    Cosmetic{"plate.fourth", "Fireworks", "Play from July 1 to 7", Slot::kNameplate, 0, 1, 1, 0x1A2C66, 0xFF8A8A},
    Cosmetic{"plate.halloween", "Night Raid", "Play from October 25 to 31", Slot::kNameplate, 0, 1, 1, 0x1E1024, 0xFF8C1A},
    Cosmetic{"plate.prestige1", "Prestige I", "Reach Prestige 1", Slot::kNameplate, 0, 1, 1, 0x4A4A4A, 0xEDEDED},
    Cosmetic{"plate.prestige2", "Prestige II", "Reach Prestige 2", Slot::kNameplate, 0, 1, 1, 0x274B2A, 0x8CE08F},
    Cosmetic{"plate.prestige3", "Prestige III", "Reach Prestige 3", Slot::kNameplate, 0, 1, 1, 0x1E4A52, 0x7FE3EE},
    Cosmetic{"plate.prestige4", "Prestige IV", "Reach Prestige 4", Slot::kNameplate, 0, 1, 1, 0x1D2F66, 0x8FA8FF},
    Cosmetic{"plate.prestige5", "Prestige V", "Reach Prestige 5", Slot::kNameplate, 0, 1, 1, 0x431E66, 0xC99BFF},
    Cosmetic{"plate.prestige6", "Prestige VI", "Reach Prestige 6", Slot::kNameplate, 0, 1, 1, 0x661E4A, 0xFF9BD1},
    Cosmetic{"plate.prestige7", "Prestige VII", "Reach Prestige 7", Slot::kNameplate, 0, 1, 1, 0x6B1F1F, 0xFF9C8C},
    Cosmetic{"plate.prestige8", "Prestige VIII", "Reach Prestige 8", Slot::kNameplate, 0, 1, 1, 0x6E3B0E, 0xFFBE73},
    Cosmetic{"plate.prestige9", "Prestige IX", "Reach Prestige 9", Slot::kNameplate, 0, 1, 1, 0x665A10, 0xFFE873},
    Cosmetic{"plate.prestige10", "Prestige X", "Reach Prestige 10", Slot::kNameplate, 0, 1, 1, 0x101010, 0xFFD700},
    Cosmetic{"plate.master", "Diamond", "Master Prestige", Slot::kNameplate, 0, 1, 1, 0x13333F, 0xD8FAFF},

    Cosmetic{"frame.standard", "Steel", "Yours from the start", Slot::kFrame, 0, 1, 1, 0x6E747C, 0xB8BEC6},
    Cosmetic{"frame.founder", "Founder", "Play before January 1, 2027", Slot::kFrame, 0, 1, 1, 0x8C5A20, 0xF0C070},
    Cosmetic{"frame.prestige1", "Prestige I", "Reach Prestige 1", Slot::kFrame, 0, 1, 1, 0x4A4A4A, 0xEDEDED},
    Cosmetic{"frame.prestige2", "Prestige II", "Reach Prestige 2", Slot::kFrame, 0, 1, 1, 0x274B2A, 0x8CE08F},
    Cosmetic{"frame.prestige3", "Prestige III", "Reach Prestige 3", Slot::kFrame, 0, 1, 1, 0x1E4A52, 0x7FE3EE},
    Cosmetic{"frame.prestige4", "Prestige IV", "Reach Prestige 4", Slot::kFrame, 0, 1, 1, 0x1D2F66, 0x8FA8FF},
    Cosmetic{"frame.prestige5", "Prestige V", "Reach Prestige 5", Slot::kFrame, 0, 1, 1, 0x431E66, 0xC99BFF},
    Cosmetic{"frame.prestige6", "Prestige VI", "Reach Prestige 6", Slot::kFrame, 0, 1, 1, 0x661E4A, 0xFF9BD1},
    Cosmetic{"frame.prestige7", "Prestige VII", "Reach Prestige 7", Slot::kFrame, 0, 1, 1, 0x6B1F1F, 0xFF9C8C},
    Cosmetic{"frame.prestige8", "Prestige VIII", "Reach Prestige 8", Slot::kFrame, 0, 1, 1, 0x6E3B0E, 0xFFBE73},
    Cosmetic{"frame.prestige9", "Prestige IX", "Reach Prestige 9", Slot::kFrame, 0, 1, 1, 0x665A10, 0xFFE873},
    Cosmetic{"frame.prestige10", "Prestige X", "Reach Prestige 10", Slot::kFrame, 0, 1, 1, 0x101010, 0xFFD700},
};

// Its place among its own kind, which is what other players are sent. Add new ones at the end of a kind.
inline std::uint8_t IndexOf(std::string_view id) {
  const Cosmetic* wanted = nullptr;
  for (const auto& c : kCosmetics)
    if (c.id == id) wanted = &c;
  std::uint8_t index = 0;
  for (const auto& c : kCosmetics) {
    if (&c == wanted) return index;
    if (wanted && c.slot == wanted->slot) ++index;
  }
  return 0;
}
inline const Cosmetic& AtIndex(Slot slot, unsigned index) {
  const Cosmetic* first = nullptr;
  for (const auto& c : kCosmetics) {
    if (c.slot != slot) continue;
    if (!first) first = &c;
    if (!index--) return c;
  }
  return *first;
}
inline const Cosmetic* Find(std::string_view id) {
  for (const auto& c : kCosmetics)
    if (c.id == id) return &c;
  return nullptr;
}

inline constexpr int kMaxLevel = 100, kMaxPrestige = 10;
// XP to go from this level to the next.
inline std::int64_t LevelCost(int level) { return 5000 + 250ll * level; }  // about one level for a good match

struct Goal { std::string_view text; int missions; std::int64_t points; int games; };
inline constexpr std::array<Goal, 8> kWeekendGoals{{
    {"Score 100,000 points", 0, 100000, 0}, {"Complete 3 missions", 3, 0, 0}, {"Finish 5 games", 0, 0, 5},
    {"Score 250,000 points", 0, 250000, 0}, {"Complete 5 missions", 5, 0, 0}, {"Finish 8 games", 0, 0, 8},
    {"Score 150,000 points", 0, 150000, 0}, {"Complete 4 missions", 4, 0, 0},
}};
inline constexpr std::array<Goal, 4> kSeasonGoals{{
    {"Spring: score 1,000,000 points", 0, 1000000, 0}, {"Summer: complete 20 missions", 20, 0, 0},
    {"Fall: finish 30 games", 0, 0, 30}, {"Winter: score 750,000 points", 0, 750000, 0},
}};

struct Tally {
  int missions = 0, games = 0;
  std::int64_t points = 0;
  bool Meets(const Goal& g) const {
    return (!g.missions || missions >= g.missions) && (!g.points || points >= g.points) && (!g.games || games >= g.games);
  }
  static std::string Commas(std::int64_t n) {
    auto s = std::to_string(n);
    for (int at = int(s.size()) - 3; at > 0; at -= 3) s.insert(std::size_t(at), ",");
    return s;
  }
  std::string Progress(const Goal& g) const {
    if (g.missions) return std::to_string(std::min(missions, g.missions)) + " / " + std::to_string(g.missions);
    if (g.games) return std::to_string(std::min(games, g.games)) + " / " + std::to_string(g.games);
    return Commas(std::min(points, g.points)) + " / " + Commas(g.points);
  }
};

struct Record {
  std::int64_t xp = 0;  // inside the current level
  int level = 1, prestige = 0;
  bool master = false;
  Tally total;
  std::int64_t best_score = 0;
  int streak = 0, best_streak = 0;
  std::int64_t last_day = 0;  // local days since 1970
  std::int64_t weekend_id = 0, season_id = 0;
  Tally weekend, season;
  bool weekend_done = false, season_done = false;
  int weekends_finished = 0;
  int flag = 0;  // 1-based place in kCountryFlagNames, 0 for none
  std::set<std::string> owned;
  std::array<std::string, 3> equipped{"tank.standard", "plate.recruit", "frame.standard"};
};

struct Today {
  std::int64_t day = 0;  // local days since 1970
  unsigned year = 0, month = 0, day_of_month = 0, hour = 0, weekday = 0;  // weekday 0 = Sunday
  bool weekend_window() const { return (weekday == 5 || weekday == 6 || weekday == 0) && hour >= 18; }
  std::int64_t weekend_id() const { return (day - 1) / 7; }  // weeks anchored on a Friday
  int season() const { return month >= 3 && month <= 5 ? 0 : month >= 6 && month <= 8 ? 1 : month >= 9 && month <= 11 ? 2 : 3; }
  std::int64_t season_id() const { return std::int64_t(month == 12 ? year + 1 : year) * 4 + season(); }
  bool holiday() const {  // US Thanksgiving through December 25
    if (month == 12) return day_of_month <= 25;
    if (month != 11) return false;
    const unsigned first = unsigned((weekday + 35 - (day_of_month - 1) % 7) % 7);  // weekday of November 1
    return day_of_month >= 1 + (4 + 7 - first) % 7 + 21;
  }
  bool founder() const { return year < 2027; }
  std::string_view holiday_plate() const {
    const unsigned d = month * 100 + day_of_month;
    if (d >= 101 && d <= 103) return "plate.newyear";
    if (d >= 210 && d <= 214) return "plate.valentine";
    if (d >= 315 && d <= 317) return "plate.spring";
    if (d >= 701 && d <= 707) return "plate.fourth";
    if (d >= 1025 && d <= 1031) return "plate.halloween";
    return {};
  }
};

inline Today Now(std::time_t now = std::time(nullptr)) {
  std::tm t{};
#ifdef _WIN32
  localtime_s(&t, &now);
#else
  localtime_r(&now, &t);
#endif
  const sys_days d{year{t.tm_year + 1900} / month{unsigned(t.tm_mon + 1)} / day{unsigned(t.tm_mday)}};
  return {d.time_since_epoch().count(), unsigned(t.tm_year + 1900), unsigned(t.tm_mon + 1), unsigned(t.tm_mday),
          unsigned(t.tm_hour), unsigned(t.tm_wday)};
}
inline const Goal& WeekendGoal(const Today& t) { return kWeekendGoals[std::size_t(t.weekend_id()) % kWeekendGoals.size()]; }
inline const Goal& SeasonGoal(const Today& t) { return kSeasonGoals[std::size_t(t.season())]; }

class Career {
 public:
  void Load(const std::filesystem::path& file) {
    std::lock_guard lock(mutex_);
    file_ = file;
    r_ = {};
    std::ifstream in(file_);
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) return;
    try {
      r_.xp = j.value("xp", std::int64_t(0));
      r_.level = std::clamp(j.value("level", 1), 1, kMaxLevel);
      r_.prestige = std::clamp(j.value("prestige", 0), 0, kMaxPrestige);
      r_.master = j.value("master", false);
      r_.total = Read(j, "total");
      r_.best_score = j.value("best_score", std::int64_t(0));
      r_.streak = j.value("streak", 0);
      r_.best_streak = j.value("best_streak", 0);
      r_.last_day = j.value("last_day", std::int64_t(0));
      r_.weekend_id = j.value("weekend_id", std::int64_t(0));
      r_.season_id = j.value("season_id", std::int64_t(0));
      r_.weekend = Read(j, "weekend");
      r_.season = Read(j, "season");
      r_.weekend_done = j.value("weekend_done", false);
      r_.season_done = j.value("season_done", false);
      r_.weekends_finished = j.value("weekends_finished", 0);
      r_.flag = std::clamp(j.value("flag", 0), 0, 254);
      for (const auto& id : j.value("owned", std::vector<std::string>{}))
        if (Find(id)) r_.owned.insert(id);
      const auto equipped = j.value("equipped", std::vector<std::string>{});
      for (std::size_t i = 0; i < 3 && i < equipped.size(); ++i)
        if (const auto* c = Find(equipped[i]); c && std::size_t(c->slot) == i) r_.equipped[i] = equipped[i];
    } catch (const nlohmann::json::exception&) {
      r_ = {};
    }
  }

  Record Snapshot() {
    std::lock_guard lock(mutex_);
    return r_;
  }
  bool Owns(std::string_view id) {
    std::lock_guard lock(mutex_);
    const auto* c = Find(id);
    return c && (c->how == "Yours from the start" || r_.owned.contains(std::string(id)));
  }
  void Equip(std::string_view id) {
    const auto* c = Find(id);
    if (!c || !Owns(id)) return;
    std::lock_guard lock(mutex_);
    r_.equipped[std::size_t(c->slot)] = std::string(id);
    Save();
  }

  void SetFlag(int flag) {
    std::lock_guard lock(mutex_);
    r_.flag = std::clamp(flag, 0, 254);
    Save();
  }
  // Level-ups and unlocks since the last call, for popups.
  struct News { std::string title, detail; bool cosmetic; };
  std::vector<News> TakeNews() {
    std::lock_guard lock(mutex_);
    return std::exchange(news_, {});
  }

  // Called when the game has been running today: streak, founder and holiday gifts.
  void Visit(const Today& t) {
    std::lock_guard lock(mutex_);
    Roll(t);
    if (r_.last_day != t.day) {
      r_.streak = r_.last_day == t.day - 1 ? r_.streak + 1 : 1;
      r_.best_streak = std::max(r_.best_streak, r_.streak);
      r_.last_day = t.day;
    }
    if (t.founder()) Give({"tank.founder", "plate.founder", "frame.founder"});
    if (t.holiday()) Give({"tank.holiday", "plate.holiday"});
    if (!t.holiday_plate().empty()) Give({t.holiday_plate()});
    if (r_.streak >= 7) Give({"plate.streak"});
    if (r_.streak >= 30) Give({"tank.streak"});
    Save();
  }

  // What the running game did since the last call.
  void Add(const Today& t, std::int64_t points, int missions, int games, std::int64_t score) {
    if (points <= 0 && missions <= 0 && games <= 0) return;
    std::lock_guard lock(mutex_);
    Roll(t);
    r_.best_score = std::max(r_.best_score, score);
    const auto count = [&](Tally& tally) { tally.points += points; tally.missions += missions; tally.games += games; };
    count(r_.total);
    count(r_.season);
    if (t.weekend_window()) count(r_.weekend);
    std::int64_t gain = points / 20 + 600ll * missions + 150ll * games;
    if (!r_.weekend_done && t.weekend_window() && r_.weekend.Meets(WeekendGoal(t))) {
      r_.weekend_done = true;
      ++r_.weekends_finished;
      gain += 5000;
      news_.push_back({"Weekend challenge complete", std::string(WeekendGoal(t).text), false});
      Give({"plate.weekend"});
      if (r_.weekends_finished >= 4) Give({"tank.weekend"});
    }
    if (!r_.season_done && r_.season.Meets(SeasonGoal(t))) {
      r_.season_done = true;
      gain += 10000;
      news_.push_back({"Season challenge complete", std::string(SeasonGoal(t).text), false});
      static constexpr std::string_view kSeasonTank[]{"tank.spring", "tank.summer", "tank.fall", "tank.winter"};
      Give({kSeasonTank[t.season()]});
    }
    r_.xp += gain;
    Level();
    Save();
  }

 private:
  static Tally Read(const nlohmann::json& j, const char* key) {
    const auto t = j.value(key, nlohmann::json::object());
    return {t.value("missions", 0), t.value("games", 0), t.value("points", std::int64_t(0))};
  }
  static nlohmann::json Write(const Tally& t) { return {{"missions", t.missions}, {"games", t.games}, {"points", t.points}}; }
  void Give(std::initializer_list<std::string_view> ids) {
    for (auto id : ids)
      if (r_.owned.insert(std::string(id)).second)
        if (const auto* c = Find(id)) {
          static constexpr const char* kKind[]{"tank skin", "nameplate", "frame"};
          news_.push_back({std::string("New ") + kKind[int(c->slot)], std::string(c->name), true});
        }
  }
  void Roll(const Today& t) {
    if (t.weekend_window() && r_.weekend_id != t.weekend_id()) {
      r_.weekend_id = t.weekend_id();
      r_.weekend = {};
      r_.weekend_done = false;
    }
    if (r_.season_id != t.season_id()) {
      r_.season_id = t.season_id();
      r_.season = {};
      r_.season_done = false;
    }
  }
  // Level 100 starts the next prestige by itself; at Prestige 10 it is Master Prestige.
  void Level() {
    const int level = r_.level, prestige = r_.prestige;
    while (r_.level < kMaxLevel && r_.xp >= LevelCost(r_.level)) {
      r_.xp -= LevelCost(r_.level++);
      if (r_.level == kMaxLevel && r_.prestige < kMaxPrestige) {
        r_.level = 1;
        const auto n = std::to_string(++r_.prestige);
        news_.push_back({"Prestige " + n, "Back to level 1. Your unlocks stay.", false});
        Give({"plate.prestige" + n, "frame.prestige" + n});
      }
    }
    if (r_.level == kMaxLevel) {
      r_.xp = 0;
      if (!r_.master) {
        r_.master = true;
        news_.push_back({"Master Prestige", "Level 100 at Prestige 10", false});
        Give({"tank.master", "plate.master"});
      }
    } else if (r_.level != level && r_.prestige == prestige) {
      news_.push_back({"Level " + std::to_string(r_.level), "Heavy Weapon", false});
    }
  }
  // Writes the newest record handed over; what is still waiting is written before it stops.
  void WriteLoop(std::stop_token stop) {
    std::unique_lock lock(write_mutex_);
    for (;;) {
      write_ready_.wait(lock, stop, [this] { return !pending_.empty(); });
      if (pending_.empty()) return;
      const auto text = std::exchange(pending_, {});
      const auto file = pending_file_;
      lock.unlock();
      std::error_code ec;
      std::filesystem::create_directories(file.parent_path(), ec);
      auto temp = file;
      temp += ".new";
      bool written = false;  // a full disk must not cost the player the old record
      {
        std::ofstream out(temp, std::ios::trunc);
        out << text;
        out.close();
        written = !out.fail();
      }
      if (written) std::filesystem::rename(temp, file, ec);
      lock.lock();
    }
  }
  void Save() {
    if (file_.empty()) return;
    const nlohmann::json j{{"xp", r_.xp}, {"level", r_.level}, {"prestige", r_.prestige}, {"master", r_.master},
        {"total", Write(r_.total)}, {"best_score", r_.best_score}, {"streak", r_.streak}, {"best_streak", r_.best_streak},
        {"last_day", r_.last_day}, {"weekend_id", r_.weekend_id}, {"season_id", r_.season_id},
        {"weekend", Write(r_.weekend)}, {"season", Write(r_.season)}, {"weekend_done", r_.weekend_done},
        {"season_done", r_.season_done}, {"weekends_finished", r_.weekends_finished}, {"flag", r_.flag}, {"owned", r_.owned},
        {"equipped", r_.equipped}};
    // Writing and renaming can take half a second (antivirus), and this runs while a frame is
    // being drawn, on every kill. A thread of its own does the disk work.
    {
      std::lock_guard lock(write_mutex_);
      pending_file_ = file_;
      pending_ = j.dump(1);
      if (!writer_.joinable()) writer_ = std::jthread([this](std::stop_token stop) { WriteLoop(stop); });
    }
    write_ready_.notify_one();
  }

  std::mutex mutex_;
  std::filesystem::path file_;
  Record r_;
  std::vector<News> news_;
  std::mutex write_mutex_;
  std::condition_variable_any write_ready_;
  std::filesystem::path pending_file_;
  std::string pending_;
  std::jthread writer_;  // last: stops and finishes writing before the rest goes
};
inline Career& Store() {
  static Career career;
  return career;
}
}  // namespace heavy_weapon::career
