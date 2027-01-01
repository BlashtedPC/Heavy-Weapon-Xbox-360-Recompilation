// Achievements, leaderboards and what the Guide reports about the title.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/title_paths.h>
#include <rex/filesystem/xdbf.h>
#include <rex/xam/achievement_manager.h>

#include "guide_dialog.h"
#include "HeavyWeaponToastGate.h"
#include "HeavyWeaponAchievementTime.h"
#include "image.h"
#include "live_sessions.h"
#include "live_stats.h"
#include "sign_in_friends.h"

#include "uno_public_profile.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {
constexpr bool PerfectAchievementCompletion(uint32_t unlocked, uint32_t total) {
  return total > 0 && unlocked == total;
}

std::string AchievementDate(int64_t seconds) {
  if (seconds <= 0 || seconds > std::time(nullptr)) return "Unlock date unavailable";
  const auto when = static_cast<std::time_t>(seconds);
  std::tm local{};
#if defined(_WIN32)
  if (localtime_s(&local, &when) != 0) return "Unlock date unavailable";
#else
  if (!localtime_r(&when, &local)) return "Unlock date unavailable";
#endif
  char date[48]{};
  if (!std::strftime(date, sizeof(date), "%b %d, %Y", &local)) return "Unlock date unavailable";
  return std::string("Unlocked ") + date;
}

std::optional<OwnAchievementKey> OwnAchievementIdentity(Backend* backend, const std::string& title) {
  if (title != "58410810" || !backend || !backend->signed_in() || !backend->connected() ||
      !backend->me().xuid || backend->me().gamertag.empty()) return {};
  return OwnAchievementKey{reinterpret_cast<std::uintptr_t>(backend), backend->me().xuid,
                           backend->auth_generation(), title, backend->me().gamertag};
}
}  // namespace

std::set<uint32_t> GuideDialog::OwnRemoteAchievementIds() {
  auto key = OwnAchievementIdentity(backend_, CurrentTitleId());
  if (auto request = own_achievement_cache_->Observe(key, time_)) {
    Backend* source = backend_;
    std::weak_ptr<OwnAchievementCache> weak = own_achievement_cache_;
    source->PlayerGame(request->key.gamertag, request->key.title,
                       [weak, source, request = *request](const Result& result, PlayedGameDetail detail) {
      if (auto cache = weak.lock()) {
        const auto current = OwnAchievementIdentity(source, request.key.title);
        std::set<uint32_t> ids;
        std::map<uint32_t, int64_t> dates;
        if (result.ok) {
          for (const auto& entry : detail.achievements) {
            // Original Heavy Weapon achievement IDs. Unknown remote IDs
            // never become unlocks or change the local list.
            auto* runtime = REX_RUNTIME();
            if (!runtime || runtime->GetTitleID() != 0x58410810 || !runtime->IsLoaded()) continue;
            const auto current = runtime->GetAchievementManager().ListAchievements();
            if (std::ranges::any_of(current, [&](const rex::Achievement& a){return a.id == entry.id;})) {
              ids.insert(entry.id);
              if (entry.unlocked > 0) dates[entry.id] = entry.unlocked;
            }
          }
        }
        cache->Complete(request, current, result.ok, std::move(ids), std::move(dates));
      }
    });
  }
  return own_achievement_cache_->DisplayIds(key);
}

void GuideDialog::AchievementsRows(std::vector<Row>& rows, Page&) {
  auto* kernel = REX_RUNTIME();
  if (!kernel) {
    rows.push_back({.label = "Achievements load with the game", .disabled = true});
    return;
  }
  auto& manager = kernel->GetAchievementManager();
  auto list = manager.ListAchievements();
  const auto remote = OwnRemoteAchievementIds();
  const auto is_unlocked = [&](uint32_t id) { return manager.IsUnlocked(id) || remote.contains(id); };
  std::stable_sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
    return is_unlocked(a.id) > is_unlocked(b.id);
  });
  for (const auto& a : list) {
    const bool unlocked = is_unlocked(a.id);
    const std::string description = unlocked || a.unachieved_description.empty() ? a.description
                                                                                     : a.unachieved_description;
    const auto ft = unlocked && manager.IsUnlocked(a.id) ? manager.GetUnlockTime(a.id).value_or(0) : 0;
    const int64_t local_seconds = ft ? int64_t(ft / 10000000ULL) - 11644473600LL : 0;
    const auto remote_seconds = own_achievement_cache_->DisplayUnlockTime(
        OwnAchievementIdentity(backend_, CurrentTitleId()), a.id);
    const auto date = unlocked ? AchievementDate(local_seconds > 0 ? local_seconds : remote_seconds) : "Locked";
    rows.push_back({.label = a.label, .sub = description,
                    .detail = std::to_string(a.gamerscore) + " G", .icon = AchievementIcon(a),
                    .icon_dim = !unlocked,
                    .activate = [this, name = a.label, description, date, score = a.gamerscore] {
                      ShowMessage({name, description + "\n\n" + std::to_string(score) + " G  |  " + date, {"Back"}});
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "This game has no achievements", .disabled = true});
}

std::vector<std::pair<uint32_t, std::string>> GuideDialog::ListedLeaderboards() {
  const TitleInfo* t = backend_->title(CurrentTitleId());
  auto hidden = [t](uint32_t id) {
    return t && std::find(t->hidden_boards.begin(), t->hidden_boards.end(), id) != t->hidden_boards.end();
  };
  std::vector<std::pair<uint32_t, std::string>> list;
  for (const auto& board : stats::Leaderboards()) {
    if (hidden(board.id)) continue;
    const auto named = t ? t->boards.find(board.id) : decltype(t->boards.end()){};
    list.push_back({board.id, t && named != t->boards.end() ? named->second : board.name});
  }
  // Ones only an admin named (the game left them "...").
  if (t) {
    for (const auto& [id, name] : t->boards) {
      if (std::none_of(list.begin(), list.end(), [id](const auto& b) { return b.first == id; })) list.push_back({id, name});
    }
  }
  return list;
}

void GuideDialog::LeaderboardsRows(std::vector<Row>& rows, Page&) {
  for (const auto& [id, name] : ListedLeaderboards()) {
    rows.push_back({.label = name, .activate = [this, id, name] {
                      Push({PageKind::kLeaderboard, name, std::to_string(id)});
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "This game has no leaderboards", .disabled = true});
}

std::string GuideDialog::CurrentTitleId() const {
  auto* kernel = REX_RUNTIME();
  if (!kernel) return "";
  char title_id[9];
  std::snprintf(title_id, sizeof(title_id), "%08X", kernel->GetTitleID());
  return title_id;
}

ui::ImageRef GuideDialog::GameIcon(const std::string& title_id, int64_t version, bool* loading) {
  if (loading) *loading = false;
  if (version < 0) {
    const TitleInfo* t = backend_->title(title_id);
    version = t ? t->icon : 0;
  }
  if (!version) {
    // No icon from an admin: the game's own tile from the Gamerpic Database,
    // which has its title ids in lowercase.
    std::string id = title_id;
    std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return GameGamerpicTexture(id, "8000", false, loading);
  }
  const std::string key = title_id + "_" + std::to_string(version);
  if (auto it = game_icons_.find(key); it != game_icons_.end()) return it->second;
  const std::string file = backend_->TitleIcon(title_id, version);
  if (file.empty()) {
    if (loading) *loading = true;
    return {};  // downloading
  }
  int w = 0, h = 0;
  const std::vector<uint8_t> rgba = image::Decode(file.data(), file.size(), &w, &h);
  return game_icons_[key] = rgba.empty() ? ui::ImageRef{} : textures_.Rgba("game_icon:" + key, rgba.data(), w, h);
}

namespace {

// How long a profile's games stay as read before a page showing them reads
// them again.
constexpr float kProfileRefresh = 30.0f;

std::string AchievementCount(uint32_t unlocked, uint32_t total) {
  return std::to_string(unlocked) + (total ? " of " + std::to_string(total) : "") +
         (total == 1 || (!total && unlocked == 1) ? " achievement" : " achievements");
}

}  // namespace

void GuideDialog::PlayerGamesRows(std::vector<Row>& rows, Page& page) {
  const std::string gamertag = page.arg;
  auto& f = player_games_[gamertag];
  if (!f.loading && time_ - f.at >= kProfileRefresh) {
    f.loading = true;
    backend_->PlayerGames(gamertag, [this, gamertag](const Result& r, std::vector<PlayedGame> games) {
      auto& g = player_games_[gamertag];
      g.loading = false;
      g.at = time_;
      g.error = r.ok ? "" : r.error;
      if (r.ok) g.value = std::move(games);
    });
  }
  if (f.at < -999.0f) {
    rows.push_back({.label = "Loading...", .disabled = true});
    return;
  }
  if (!f.error.empty() && f.value.empty()) {
    rows.push_back({.label = "Couldn't load the games", .sub = f.error, .disabled = true});
    return;
  }
  for (const PlayedGame& g : f.value) {
    rows.push_back({.label = g.name,
                    .sub = AchievementCount(g.achievements, g.achievements_total) + "  -  " + TimeAgo(g.last_played),
                    .detail = std::to_string(g.gamerscore) +
                              (g.gamerscore_total ? " / " + std::to_string(g.gamerscore_total) : "") + " G",
                    .lazy_icon = [this, id = g.title_id, v = g.icon](bool* loading) { return GameIcon(id, v, loading); },
                    .gold_star = PerfectAchievementCompletion(g.achievements, g.achievements_total),
                    .activate = [this, gamertag, g] {
                      Push({PageKind::kPlayerGame, g.name, gamertag + "|" + g.title_id});
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "No games played yet", .disabled = true});
}

void GuideDialog::PlayerGameRows(std::vector<Row>& rows, Page& page) {
  const size_t bar = page.arg.find('|');
  const std::string gamertag = page.arg.substr(0, bar);
  const std::string title_id = bar == std::string::npos ? "" : page.arg.substr(bar + 1);
  auto& f = player_game_[page.arg];
  if (!f.loading && time_ - f.at >= kProfileRefresh) {
    f.loading = true;
    backend_->PlayerGame(gamertag, title_id, [this, key = page.arg](const Result& r, PlayedGameDetail detail) {
      auto& g = player_game_[key];
      g.loading = false;
      g.at = time_;
      g.error = r.ok ? "" : r.error;
      if (r.ok) g.value = std::move(detail);
    });
  }
  if (f.at < -999.0f) {
    rows.push_back({.label = "Loading...", .disabled = true});
    return;
  }
  const bool uno_achievements_only = title_id == "584107F3";
  if (!f.error.empty() && f.value.achievements.empty() && (uno_achievements_only || f.value.boards.empty())) {
    rows.push_back({.label = "Couldn't load the game", .sub = f.error, .disabled = true});
    return;
  }
  // The game running here has its achievements' pictures and descriptions;
  // others have only what the server keeps.
  const bool running = title_id == CurrentTitleId();
  std::map<uint32_t, rex::Achievement> local;
  if (auto* kernel = running ? REX_RUNTIME() : nullptr) {
    for (const auto& a : kernel->GetAchievementManager().ListAchievements()) local[a.id] = a;
  }
  for (const AchievementRecord& a : f.value.achievements) {
    Row row{.label = a.label, .sub = AchievementDate(a.unlocked), .detail = std::to_string(a.gamerscore) + " G"};
    if (auto it = local.find(a.id); it != local.end()) {
      row.icon = AchievementIcon(it->second);
      if (!it->second.description.empty()) row.sub = it->second.description;
    } else if (a.icon) {
      // From the server (an admin's Guide gave it the game's icons).
      row.lazy_icon = [this, title_id, id = a.id, v = a.icon](bool* loading) {
        return RemoteAchievementIcon(title_id, id, v, loading);
      };
    } else {
      row.glyph = Glyph::kTrophy;
    }
    row.activate = [this, name = a.label, description = row.sub, score = a.gamerscore, earned = a.unlocked] {
      const auto date = AchievementDate(earned);
      const std::string details = description == date ? date : description + "\n\n" + date;
      ShowMessage({name, details + "\n" + std::to_string(score) + " G", {"Back"}});
    };
    rows.push_back(std::move(row));
  }
  if (rows.empty()) rows.push_back({.label = uno_achievements_only ? "No achievements unlocked yet"
                                                                  : "Nothing unlocked or ranked yet", .disabled = true});
}

int GuideDialog::GamerpicOf(const std::string& gamertag) const {
  if (gamertag == backend_->me().gamertag) return backend_->me().gamerpic;
  if (const Friend* f = FindFriend(gamertag)) return f->profile.gamerpic;
  const auto found = PublicProfile(gamertag);
  return found ? found->gamerpic : -1;
}

// The games to compare in: the one running first, then theirs, then yours.
void GuideDialog::CompareGamesRows(std::vector<Row>& rows, Page& page) {
  const std::string them = page.arg, me = backend_->me().gamertag, here = CurrentTitleId();
  std::vector<Row> unused;  // asks the server for both lists
  Page mine{PageKind::kPlayerGames, "", me}, other{PageKind::kPlayerGames, "", them};
  PlayerGamesRows(unused, mine);
  PlayerGamesRows(unused, other);
  const auto& a = player_games_[them];
  const auto& b = player_games_[me];
  if (a.at < -999.0f) {
    rows.push_back({.label = "Loading...", .disabled = true});
    return;
  }
  std::vector<std::string> ids{here};
  std::map<std::string, PlayedGame> known;
  for (const auto* list : {&a.value, &b.value}) {
    for (const PlayedGame& g : *list) {
      if (known.emplace(g.title_id, g).second && g.title_id != here) ids.push_back(g.title_id);
    }
  }
  for (const std::string& id : ids) {
    if (id.empty()) continue;
    Row row{.label = "This Game"};
    if (const auto it = known.find(id); it != known.end()) {
      row.label = it->second.name;
      row.lazy_icon = [this, id, v = it->second.icon](bool* loading) { return GameIcon(id, v, loading); };
    }
    row.activate = [this, them, id, name = row.label] {
      Push({PageKind::kCompare, name, them + "|" + id});
    };
    rows.push_back(std::move(row));
  }
}

void GuideDialog::CompareRows(std::vector<Row>& rows, Page& page) {
  compare_score_[0] = compare_score_[1] = 0;
  const size_t bar = page.arg.find('|');
  if (bar == std::string::npos) return;
  const std::string them = page.arg.substr(0, bar), title_id = page.arg.substr(bar + 1);
  const std::string me_key = backend_->me().gamertag + "|" + title_id;
  std::vector<Row> unused;  // asks the server for both
  Page mine{PageKind::kPlayerGame, "", me_key}, other{PageKind::kPlayerGame, "", page.arg};
  PlayerGameRows(unused, mine);
  PlayerGameRows(unused, other);
  const auto& a = player_game_[me_key];
  const auto& b = player_game_[page.arg];
  const bool running = title_id == CurrentTitleId();
  if (b.at < -999.0f || (!running && a.at < -999.0f)) {
    rows.push_back({.label = "Loading...", .disabled = true});
    return;
  }
  if (!b.error.empty() && b.value.achievements.empty()) {
    rows.push_back({.label = "Couldn't load the game", .sub = b.error, .disabled = true});
    return;
  }
  struct Item {
    std::string label, description;
    uint32_t score = 0;
    int64_t icon = 0;
    ui::ImageRef picture{};
    bool me = false, them = false;
  };
  std::map<uint32_t, Item> items;
  // The running game lists all of its achievements, unlocked or not.
  if (auto* kernel = running ? REX_RUNTIME() : nullptr) {
    auto& manager = kernel->GetAchievementManager();
    const auto remote = OwnRemoteAchievementIds();
    for (const auto& x : manager.ListAchievements()) {
      Item& item = items[x.id];
      item.label = x.label;
      item.score = x.gamerscore;
      item.picture = AchievementIcon(x);
      item.me = manager.IsUnlocked(x.id) || remote.contains(x.id);
      if (item.me) item.description = x.description;  // locked ones may be secret
    }
  }
  const auto add = [&items](const std::vector<AchievementRecord>& list, bool Item::*who) {
    for (const AchievementRecord& x : list) {
      Item& item = items[x.id];
      if (item.label.empty()) {
        item.label = x.label;
        item.score = x.gamerscore;
      }
      if (!item.icon) item.icon = x.icon;
      item.*who = true;
    }
  };
  add(a.value.achievements, &Item::me);
  add(b.value.achievements, &Item::them);
  for (const auto& [id, item] : items) {
    if (item.me) compare_score_[0] += item.score;
    if (item.them) compare_score_[1] += item.score;
    Row row{.label = item.label, .sub = std::to_string(item.score) + " G"};
    row.compare = {item.me, item.them};
    row.icon = item.picture;
    if (!row.icon && item.icon) {
      row.lazy_icon = [this, title_id, id = id, v = item.icon](bool* loading) {
        return RemoteAchievementIcon(title_id, id, v, loading);
      };
    }
    row.activate = [this, name = item.label, description = item.description, score = item.score] {
      ShowMessage({name, (description.empty() ? "" : description + "\n\n") + std::to_string(score) + " G", {"Back"}});
    };
    rows.push_back(std::move(row));
  }
  if (rows.empty()) rows.push_back({.label = "No achievements unlocked yet", .disabled = true});
}

std::string GuideDialog::PlayerGameSummary(const Page& page) {
  const size_t bar = page.arg.find('|');
  if (bar == std::string::npos) return "";
  auto it = player_games_.find(page.arg.substr(0, bar));
  if (it == player_games_.end()) return "";
  for (const PlayedGame& g : it->second.value) {
    if (g.title_id != page.arg.substr(bar + 1)) continue;
    return AchievementCount(g.achievements, g.achievements_total) + "  -  " + std::to_string(g.gamerscore) +
           (g.gamerscore_total ? " of " + std::to_string(g.gamerscore_total) : "") + " G";
  }
  return "";
}

void GuideDialog::LeaderboardRows(std::vector<Row>& rows, Page& page) {
  const bool in = backend_->signed_in();
  const stats::Board board = stats::TopRows(uint32_t(std::strtoul(page.arg.c_str(), nullptr, 10)));
  if (board.loading) {
    rows.push_back({.label = "Loading...", .disabled = true});
    return;
  }
  if (board.failed) {
    rows.push_back({.label = "Couldn't reach RexLiveless", .sub = "Try again in a moment.", .disabled = true});
    return;
  }
  const uint64_t me = backend_->me().xuid;
  for (const stats::BoardRow& r : board.rows) {
    const bool mine = in && r.xuid != 0 && r.xuid == me;
    rows.push_back({.label = r.rank ? std::to_string(r.rank) + ".  " + r.gamertag : r.gamertag,
                    .detail = r.rating_valid ? FormatScore(r.rating) : "Score unavailable",
                    .gamerpic = mine ? backend_->me().gamerpic : r.gamerpic,
                    .unread = mine,
                    .activate = [this, r, mine] {
                      Page card{PageKind::kGamercard, mine ? "Profile" : r.gamertag, r.gamertag};
                      card.profile_xuid = r.xuid;
                      card.profile_gamerpic = r.gamerpic;
                      Push(std::move(card));
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "No scores yet", .sub = "Be the first on this leaderboard.", .disabled = true});
}

std::string GuideDialog::AchievementSummary() {
  auto* kernel = REX_RUNTIME();
  if (!kernel) return "";
  auto& manager = kernel->GetAchievementManager();
  const auto remote = OwnRemoteAchievementIds();
  int total = 0, unlocked = 0;
  for (const auto& a : manager.ListAchievements()) {
    ++total;
    unlocked += manager.IsUnlocked(a.id) || remote.contains(a.id);
  }
  return total ? std::to_string(unlocked) + " of " + std::to_string(total) : "";
}

void GuideDialog::UpdateAchievementOwner() {
  const auto& b = backends_[0];
  const bool signed_in = b && b->signed_in();
  const uint64_t owner = signed_in ? b->me().xuid : 0;
  const uint64_t auth = signed_in ? b->auth_generation() : 0;
  if (owner != achievement_owner_ || auth != achievement_auth_ || signed_in != achievement_signed_in_) {
    achievement_owner_=owner; achievement_auth_=auth; achievement_signed_in_=signed_in;
    achievement_epoch_.fetch_add(1,std::memory_order_release);
  }
}

bool GuideDialog::OpenAchievementToast(int player, int controller) {
  if(!popups_ || (config_.streamer_privacy_active && config_.streamer_privacy_active()) || player!=0 || toasts_.empty() || screen_==Screen::kSignIn || busy_ || keyboard_.active() || external_keyboard_open_) return false;
  const auto& t=toasts_.front();
  if(!t.achievement_id || t.t<=0 || t.t>=kToastTime || t.achievement_epoch!=achievement_epoch_.load(std::memory_order_acquire) || (achievement_signed_in_&&!achievement_owner_)) return false;
  auto* runtime=REX_RUNTIME(); if(!runtime || !runtime->IsLoaded() || runtime->GetTitleID()!=0x58410810) return false;
  auto& manager=runtime->GetAchievementManager();
  const auto list=manager.ListAchievements();
  if (!heavy_weapon_toast::Pointer().Matches({t.achievement_id,t.achievement_epoch},heavy_weapon_toast::Clock::now())) return false;
  const auto a=heavy_weapon_toast::FindOriginalEarned(list,t.achievement_id,[&](uint32_t id){return manager.IsUnlocked(id);});
  if(a==list.end())return false;
  const auto ft=manager.GetUnlockTime(a->id).value_or(0);
  const int64_t stamp=ft?int64_t(ft/10000000ULL)-11644473600LL:0;
  const auto detail=a->description+"\n\n"+std::to_string(a->gamerscore)+" G  |  "+AchievementDate(stamp);
  user_=0;controller_=controller;backend_=&BackendFor(0);message_.reset();
  OpenGuide();blade_=BladeOf(kGamesBlade);Stack()={RootPage(blade_)};Push({PageKind::kAchievements,config_.title_name});
  ShowMessage({a->label,detail,{"Back"}});drain_=true;
  sign_in_friends::Shared().Unqueue(&toasts_.front());toasts_.pop_front();achievement_toast_hover_=false;achievement_toast_bounds_valid_=false;
  heavy_weapon_toast::Pointer().ClearPresentation();
  return true;
}

void GuideDialog::WatchAchievements() {
  if (achievement_listener_) {
    std::vector<PendingUnlock> events;
    {
      std::lock_guard lock(unlock_mutex_);
      events.swap(unlocks_);
    }
    for (const auto& pending : events) {
      if(pending.epoch!=achievement_epoch_.load(std::memory_order_acquire) || (achievement_signed_in_&&!achievement_owner_))continue;
      const auto& e=pending.event;
      if (!heavy_weapon_toast::OriginalId(e.achievement.id)) continue;
      Toast t;
      t.achievement_id=e.achievement.id; t.achievement_epoch=pending.epoch;
      t.icon = AchievementIcon(e.achievement);
      if (!t.icon) t.glyph = Glyph::kTrophy;
      t.line1 = "Achievement unlocked";
      t.line2 = std::to_string(e.achievement.gamerscore) + "G - " + e.achievement.label;
      ShowToast(std::move(t));
    }
    return;
  }
  auto* kernel = REX_RUNTIME();
  if (!kernel || !kernel->IsLoaded() || kernel->GetTitleID()!=0x58410810) return;
  achievement_listener_.emplace(kernel->GetAchievementManager().RegisterNotificationCallback(
      [this](const rex::xam::AchievementEvent& e) {
        std::lock_guard lock(unlock_mutex_);
        if(unlocks_.size()<64)unlocks_.push_back({e,achievement_epoch_.load(std::memory_order_acquire)});
      }));
}

void GuideDialog::ReportTitle() {
  if (time_ - last_report_ < 5.0f) return;
  last_report_ = time_;
  auto* kernel = REX_RUNTIME();
  if (!kernel || !kernel->IsLoaded() || kernel->GetTitleID()!=0x58410810) return;
  char title_id[9];
  std::snprintf(title_id, sizeof(title_id), "%08X", kernel->GetTitleID());
  // Every player is playing; achievements are player 1's (the runtime's
  // profile).
  for (auto& b : backends_) {
    if (b) b->SetTitle(title_id, config_.title_name);
  }
  Backend* player1 = backends_[0].get();
  if (!player1 || !player1->signed_in() || !player1->connected()) return;
  sessions::RefreshFriendSessions();
  auto& manager = kernel->GetAchievementManager();
  // The game's name, achievement totals and named leaderboards, for profiles
  // and the server's list of games (sent once a session).
  uint32_t achievements_total = 0, gamerscore_total = 0;
  std::set<uint32_t> original_ids;
  for (const auto& a : manager.ListAchievements()) {
    if (!heavy_weapon_toast::OriginalId(a.id) || !original_ids.insert(a.id).second) continue;
    ++achievements_total;
    gamerscore_total += a.gamerscore;
  }
  std::map<uint32_t, std::string> boards;
  for (const auto& b : stats::Leaderboards()) boards[b.id] = b.name;
  player1->ReportTitleInfo(title_id, config_.title_name, achievements_total, gamerscore_total, boards);
  // Player-owned original icons are displayed locally, not automatically uploaded.
  // Do not publish another local profile's unlocks to a RexLiveless account.
  // A title-specific ownership adapter must prove the account before syncing.
  const auto local_owner = config_.local_profile_xuid ? config_.local_profile_xuid(0) : 0;
  if (!local_owner || local_owner != player1->me().xuid) return;
  std::vector<AchievementRecord> unlocked;
  std::set<uint32_t> sent_ids;
  const auto now=static_cast<int64_t>(std::time(nullptr));
  for (const auto& a : manager.ListAchievements()) {
    if (!heavy_weapon_toast::OriginalId(a.id) || !manager.IsUnlocked(a.id)) continue;
    const auto unix_time=heavy_weapon_achievement_time::VerifiedUnixTime(
        manager.GetUnlockTime(a.id).value_or(0),now);
    if (!unix_time || !sent_ids.insert(a.id).second) continue;
    unlocked.push_back({a.id, a.gamerscore, a.label, *unix_time});
  }
  player1->ReportAchievements(title_id, unlocked);
}

namespace {
std::string AchievementIconFile(rex::kernel::TitleRuntime* runtime, const rex::Achievement& info) {
  if (!runtime) return {};
  namespace fs=std::filesystem;
  constexpr uintmax_t kMaxIconBytes=8*1024*1024;
  const auto metadata = [runtime](const fs::path& relative) -> std::string {
    if (relative.empty() || relative.is_absolute() || relative.has_root_name()) return {};
    for(const auto& component:relative)if(component=="..")return {};
    auto root=runtime->GetTitlePaths().metadata_root.Get();
    if(root.empty()) root=runtime->GetTitlePaths().game_root.Get();
    std::error_code ec;if(root.empty())return {};
    if(!fs::is_directory(root,ec))root=root.parent_path();
    const auto canonical_root=fs::weakly_canonical(root,ec);if(ec||canonical_root.empty())return {};
    const auto file=fs::weakly_canonical(canonical_root/relative,ec);if(ec)return {};
    const auto within=file.lexically_relative(canonical_root);
    if(within.empty()||within.is_absolute()||*within.begin()=="..")return {};
    const auto bytes=fs::file_size(file,ec);if(ec||bytes==0||bytes>kMaxIconBytes)return {};
    std::ifstream input(file,std::ios::binary);if(!input)return {};
    std::string data(size_t(bytes),'\0');input.read(data.data(),data.size());
    return input?data:std::string{};
  };
  auto bytes=metadata(info.icon_path);
  if(bytes.empty()&&info.image_id)bytes=metadata(fs::path("icons")/(std::to_string(info.image_id)+".png"));
  if(bytes.empty()&&info.image_id) {
    const auto xdbf=runtime->GetTitleXDBF();
    if(xdbf&&xdbf->IsValid()) {
      const auto block=xdbf->GetEntry(rex::filesystem::XDBFSection::kImage,info.image_id);
      if(block&&block.size<=kMaxIconBytes)bytes.assign(reinterpret_cast<const char*>(block.buffer),block.size);
    }
  }
  return bytes;
}
}
ui::ImageRef GuideDialog::AchievementIcon(const rex::Achievement& info) {
  auto* runtime=REX_RUNTIME();if(!runtime)return {};
  const auto key="title-achievement:"+std::to_string(runtime->GetTitleID())+":"+std::to_string(info.id);
  if(const auto it=game_icons_.find(key);it!=game_icons_.end())return it->second;
  auto bytes=AchievementIconFile(runtime,info);if(bytes.empty())return {};
  return game_icons_[key]=textures_.Picture(key,std::span(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size()));
}

// An admin's Guide gives the server the running game's achievement icons it
// hasn't got, so profiles show them to anyone (once a session).
void GuideDialog::UploadAchievementIcons(Backend& backend, const std::string& title_id) {
  if (!backend.is_admin() || achievement_icons_checked_ == title_id) return;
  achievement_icons_checked_ = title_id;
  backend.AchievementIconIds(title_id, [this, &backend, title_id](const Result& r, std::vector<uint32_t> have) {
    auto* kernel = REX_RUNTIME();
    if (!r.ok || !kernel) {
      achievement_icons_checked_.clear();  // again on a later report
      return;
    }
    int sent = 0;
    for (const auto& a : kernel->GetAchievementManager().ListAchievements()) {
      if (std::find(have.begin(), have.end(), a.id) != have.end()) continue;
      std::string file = AchievementIconFile(kernel, a);
      if (file.empty()) continue;
      backend.UploadAchievementIcon(title_id, a.id, std::move(file), nullptr);
      ++sent;
    }
    if (sent) REXSYS_INFO("Rexglue Guide: uploading {} achievement icon(s) for {}", sent, title_id);
  });
}

// Another player's achievement in a game the server has its icon for.
ui::ImageRef GuideDialog::RemoteAchievementIcon(const std::string& title_id, uint32_t id, int64_t version,
                                               bool* loading) {
  const std::string file = backend_->AchievementIconImage(title_id, id, version);
  if (loading) *loading = file.empty();
  if (file.empty()) return {};
  const std::string key = "ach:" + title_id + "/" + std::to_string(id) + "_" + std::to_string(version);
  return textures_.Picture(key, std::span(reinterpret_cast<const uint8_t*>(file.data()), file.size()));
}

AchievementProgress GetAchievementProgress() {
  auto* title = REX_RUNTIME();
  if (!title || !title->IsLoaded()) return {};
  auto& manager = title->GetAchievementManager();
  AchievementProgress progress;
  for (const auto& a : manager.ListAchievements()) {
    ++progress.total;
    progress.unlocked += manager.IsUnlocked(a.id) ? 1 : 0;
  }
  return progress;
}

}  // namespace rexglue_guide
