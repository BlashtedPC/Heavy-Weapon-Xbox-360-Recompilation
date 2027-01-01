// Rows of the blades' own pages and the small settings pages.

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include "uno_name_filter.h"
#include "guide_dialog.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {

// The Guide's own credits, always listed after the app's.
const Credit kGuideCredits[] = {
    {"u/EKAJ13", "High-quality default gamerpics (recreations of the 360's)"},
    {"xboxgamer.pics", "Gamerpic Database"},
};

}  // namespace

std::vector<Row> GuideDialog::BuildRows(Page& page) {
  std::vector<Row> rows;
  switch (page.kind) {
    case PageKind::kHome: HomeRows(rows, page); break;
    case PageKind::kSocial: SocialRows(rows, page); break;
    case PageKind::kRecentPlayers: {
      if (!backend_->signed_in()) {
        rows.push_back({.label = "Sign in to see Recent Players", .disabled = true});
        break;
      }
      const auto viewer = backend_->me().xuid;
      if (!viewer) break;
      if (!config_.recent_players) {
        rows.push_back({.label = "No recent players", .disabled = true});
        break;
      }
      const auto& friends = backend_->friends();
      for (const auto& peer : config_.recent_players(viewer)) {
        if (!peer.xuid || peer.xuid == viewer || peer.tag.empty() || peer.seen <= 0) continue;
        const auto f = std::find_if(friends.begin(), friends.end(),
            [&](const Friend& candidate) { return candidate.profile.xuid == peer.xuid; });
        const int picture = f != friends.end() ? f->profile.gamerpic : -1;
        const auto name = f != friends.end() ? f->profile.gamertag : peer.tag;
        rows.push_back({.label = name, .sub = "Played " + TimeAgo(peer.seen),
                        .gamerpic = picture,
                        .activate = [this, viewer, owner = peer.xuid, last_tag = peer.tag, picture] {
                          if (!backend_->signed_in() || backend_->me().xuid != viewer) return;
                          auto tag = GamertagOf(owner);
                          const bool resolved = !tag.empty();
                          if (!resolved) tag = last_tag;
                          Page card{PageKind::kGamercard, tag, tag};
                          card.profile_name_verified = resolved;
                          card.profile_xuid = owner;
                          card.profile_gamerpic = picture;
                          Push(std::move(card));
                        }});
      }
      if (rows.empty()) rows.push_back({.label = "No recent players",
                                      .sub = "Play an online match to meet other players.",
                                      .disabled = true});
      break;
    }
    case PageKind::kGames: GamesRows(rows, page); break;
    case PageKind::kSettings: SettingsRows(rows, page); break;
    case PageKind::kFriends: FriendsRows(rows, page); break;
    case PageKind::kRequests: RequestsRows(rows, page); break;
    case PageKind::kNotifications: NotificationsRows(rows, page); break;
    case PageKind::kAchievements: AchievementsRows(rows, page); break;
    case PageKind::kLeaderboards: LeaderboardsRows(rows, page); break;
    case PageKind::kLeaderboard: LeaderboardRows(rows, page); break;
    case PageKind::kGamercard: GamercardRows(rows, page); break;
    case PageKind::kClubs: ClubsRows(rows); break;
    case PageKind::kPreferences: PreferencesRows(rows, page); break;
    case PageKind::kThemes: break;  // drawn as a gallery
    case PageKind::kMessages: MessagesRows(rows, page); break;
    case PageKind::kConversation: ConversationRows(rows, page); break;
    case PageKind::kNewMessage: NewMessageRows(rows, page); break;
    case PageKind::kSystem: SystemRows(rows, page); break;
    case PageKind::kCredits: CreditsRows(rows, page); break;
    case PageKind::kAccount: AccountRows(rows, page); break;
    case PageKind::kSignInHome: SignInHomeRows(rows, page); break;
    case PageKind::kThemeDesigner: ThemeDesignerRows(rows, page); break;
    case PageKind::kColorEditor: ColorEditorRows(rows, page); break;
    case PageKind::kMyThemes: MyThemesRows(rows, page); break;
    case PageKind::kConfig: ConfigRows(rows, page); break;
    case PageKind::kPlayerGames: PlayerGamesRows(rows, page); break;
    case PageKind::kPlayerGame: PlayerGameRows(rows, page); break;
    case PageKind::kCompareGames: CompareGamesRows(rows, page); break;
    case PageKind::kCompare: CompareRows(rows, page); break;
    case PageKind::kChangeGamerpic: ChangeGamerpicRows(rows, page); break;
    case PageKind::kGamerpicGames: GamerpicGamesRows(rows, page); break;
    case PageKind::kGamerpicGame: break;  // drawn as a grid
    case PageKind::kGamerpics: break;  // drawn as a grid
    case PageKind::kMenu:
      if (const auto menu = FindAppMenu(page.arg); menu && !menu->unsupported.empty()) {
        rows.push_back({.label = menu->title, .activate = [this, menu] { OpenMenuRow(*menu); }});
        rows.push_back({.text = menu->unsupported});
        break;
      }
      MenuRows(rows, page, [this](Page p) { Push(std::move(p)); }, [this] { Pop(); }, false);
      break;
  }
  return rows;
}

void GuideDialog::OpenMenuRow(const MenuDef& menu) {
  if (!menu.unsupported.empty()) ShowMessage({menu.title, menu.unsupported, {"OK"}});
  else Push({PageKind::kMenu, menu.title, menu.id});
}

Row GuideDialog::NeedSignIn(Row row) const {
  if (!backend_->signed_in()) {
    row.disabled = true;
    row.detail = "SIGN IN";
    row.activate = nullptr;
  }
  return row;
}

void GuideDialog::HomeRows(std::vector<Row>& rows, Page&) {
  const bool in = backend_->signed_in();
  if (!in) {
    rows.push_back({.label = "Sign In", .glyph = Glyph::kAddPerson, .activate = [this] { OpenSignIn(); }});
  }
  int online = 0;
  Row friends{.label = "Friends", .activate = [this] { Push({PageKind::kFriends, "Friends"}); }};
  for (const Friend& f : backend_->friends()) {
    if (!f.online) continue;
    ++online;
    if (friends.avatars.size() < 3) friends.avatars.push_back(f.profile.gamerpic);
  }
  friends.detail = std::to_string(online) + " online";
  rows.push_back(NeedSignIn(std::move(friends)));
  rows.push_back(NeedSignIn({.label = "Party", .glyph = Glyph::kPeople, .activate = [this] {
                               NotSupported("Party", "RexLiveless does not currently support party chat.");
                             }}));
  int unread = 0;
  for (const auto& n : backend_->notifications()) unread += n.unread;
  rows.push_back(NeedSignIn({.label = "Notifications",
                             .detail = unread ? std::to_string(unread) + " new" : "",
                             .glyph = Glyph::kBell,
                             .unread = unread > 0,
                             .activate = [this] { Push({PageKind::kNotifications, "Notifications"}); }}));
  const int unread_messages = in ? UnreadMessages() : 0;
  rows.push_back(NeedSignIn({.label = "Messages",
                             .detail = unread_messages ? std::to_string(unread_messages) + " new" : "",
                             .glyph = Glyph::kInvite,
                             .unread = unread_messages > 0,
                             .activate = [this] { Push({PageKind::kMessages, "Messages"}); }}));
  rows.push_back({.label = "Achievements",
                  .detail = AchievementSummary(),
                  .glyph = Glyph::kTrophy,
                  .activate = [this] { Push({PageKind::kAchievements, config_.title_name}); }});
  if (in) {
    rows.push_back({.label = "My Profile",
                    .detail = std::to_string(backend_->me().gamerscore) + " G",
                    .avatars = {backend_->me().gamerpic},
                    .activate = [this] { Push({PageKind::kGamercard, "Profile", backend_->me().gamertag}); }});
  }
}

void GuideDialog::SocialRows(std::vector<Row>& rows, Page&) {
  const bool in = backend_->signed_in();
  int online = 0;
  for (const Friend& f : backend_->friends()) online += f.online;
  rows.push_back(NeedSignIn({.label = "Friends",
                             .detail = std::to_string(online) + " online",
                             .glyph = Glyph::kPeople,
                             .activate = [this] { Push({PageKind::kFriends, "Friends"}); }}));
  rows.push_back(NeedSignIn({.label = "Clubs", .glyph = Glyph::kPeople,
                             .activate = [this] { NotSupported("Clubs", "RexLiveless does not currently support clubs."); }}));
  rows.push_back(NeedSignIn({.label = "Recent Players", .glyph = Glyph::kPeople, .activate = [this] {
    if (config_.recent_players) Push({PageKind::kRecentPlayers, "Recent Players"});
    else ShowMessage({"Recent Players", "This game does not support Recent Players.", {"OK"}});
  }}));
  const size_t requests = backend_->friend_requests().size();
  rows.push_back(NeedSignIn({.label = "Friend Requests",
                             .detail = requests ? std::to_string(requests) + " pending" : "",
                             .glyph = Glyph::kInvite,
                             .unread = requests > 0,
                             .activate = [this] { Push({PageKind::kRequests, "Friend Requests"}); }}));
  const int unread_messages = in ? UnreadMessages() : 0;
  rows.push_back(NeedSignIn({.label = "Messages",
                             .detail = unread_messages ? std::to_string(unread_messages) + " new" : "",
                             .glyph = Glyph::kInvite,
                             .unread = unread_messages > 0,
                             .activate = [this] { Push({PageKind::kMessages, "Messages"}); }}));
  rows.push_back(NeedSignIn({.label = "Add Friend", .glyph = Glyph::kAddPerson, .activate = [this] { AddFriend(); }}));
}

void GuideDialog::GamesRows(std::vector<Row>& rows, Page&) {
  rows.push_back({.label = "Achievements",
                  .detail = AchievementSummary(),
                  .glyph = Glyph::kTrophy,
                  .activate = [this] { Push({PageKind::kAchievements, config_.title_name}); }});
  if (const auto progression=FindAppMenu("heavy_weapon.progression"); progression && CurrentTitleId()=="58410810") {
    rows.push_back({.label="Progression",.glyph=Glyph::kTrophy,
                    .activate=[this,progression]{Push({PageKind::kMenu,progression->title,progression->id});}});
  }
  rows.push_back(NeedSignIn({.label = "Games Played", .glyph = Glyph::kTrophy, .activate = [this] {
                               Push({PageKind::kPlayerGames, "Games Played", backend_->me().gamertag});
                             }}));
  for (const auto& menu : AppMenus()) {
    if (menu->place == MenuPlace::kGamesRow && menu->id!="heavy_weapon.progression") {
      rows.push_back({.label = menu->title, .activate = [this, menu] { OpenMenuRow(*menu); }});
    }
  }
}

void GuideDialog::SettingsRows(std::vector<Row>& rows, Page&) {
  rows.push_back({.label = "Preferences",
                  .icon = textures_.Icon(assets::Icon::kPreferences),
                  .activate = [this] { Push({PageKind::kPreferences, "Preferences"}); }});
  const auto menu_row = [this, &rows](const std::shared_ptr<const MenuDef>& menu) {
    if (menu && menu->place == MenuPlace::kSettingsRow) {
      rows.push_back({.label = menu->title, .activate = [this, menu] { OpenMenuRow(*menu); }});
    }
  };
  if (auto menu = FindAppMenu("heavy_weapon.game_settings")) menu_row(menu);
  else rows.push_back({.label = "Game Settings", .icon = textures_.Icon(assets::Icon::kSystem),
                       .activate = [this] { Push({PageKind::kConfig, "Game Settings", "heavy_weapon"}); }});
  menu_row(FindAppMenu("heavy_weapon.custom_music"));
  for (const auto& menu : AppMenus()) {
    if (menu->id != "heavy_weapon.game_settings" && menu->id != "heavy_weapon.custom_music") menu_row(menu);
  }
  if (backend_->signed_in()) {
    rows.push_back({.label = "Sign Out", .icon = textures_.Icon(assets::Icon::kTurnOff), .activate = [this] { ConfirmSignOut(); }});
  }
  if (config_.on_quit) {
    rows.push_back({.label = "Quit Game", .icon = textures_.Icon(assets::Icon::kTurnOff), .activate = [this] {
                      ShowMessage({"Quit Game", "Any progress since your last save will be lost.",
                                   {"Quit", "Cancel"}, 0, [this](int i) {
                                     if (i == 0 && config_.on_quit) config_.on_quit();
                                   }});
                    }});
  }
}

void GuideDialog::SystemRows(std::vector<Row>& rows, Page&) {
  rows.push_back({.label = "Network Status",
                  .sub = backend_->server_name(),
                  .detail = backend_->connected() ? "Connected" : "Offline",
                  .icon = textures_.Icon(assets::Icon::kSystem)});
  if (config_.show_setting) {
    rows.push_back({.label = "Config", .icon = textures_.Icon(assets::Icon::kPreferences),
                    .activate = [this] { Push({PageKind::kConfig, "Config", ""}); }});
  }
  rows.push_back({.label = "Guide Version", .detail = "1.0"});
}

void GuideDialog::CreditsRows(std::vector<Row>& rows, Page&) {
  {
    std::lock_guard lock(g_credits_mutex);
    for (const Credit& c : AppCredits()) rows.push_back({.label = c.who, .sub = c.what});
  }
  for (const Credit& c : kGuideCredits) rows.push_back({.label = c.who, .sub = c.what});
}

void GuideDialog::AccountRows(std::vector<Row>& rows, Page&) {
  rows.push_back({.label = "Sign Out", .icon = textures_.Icon(assets::Icon::kTurnOff), .activate = [this] { ConfirmSignOut(); }});
}

}  // namespace rexglue_guide
