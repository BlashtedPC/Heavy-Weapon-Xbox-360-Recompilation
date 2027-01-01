// Friends, friend requests, notifications and gamer cards.

#include "net.h"
#include "HeavyWeaponSignInRequestPolicy.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/title_runtime.h>

#include "uno_sent_requests.h"
#include "uno_name_filter.h"
#include "uno_cross_game.h"
#include "guide_dialog.h"
#include "live_sessions.h"
#include "live_stats.h"

#include "uno_gamer_zone.h"

#include "uno_gamer_zone.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

void GuideDialog::FriendsRows(std::vector<Row>& rows, Page&) {
  std::vector<const Friend*> sorted;
  for (const Friend& f : backend_->friends()) sorted.push_back(&f);
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const Friend* a, const Friend* b) { return a->online > b->online; });
  for (const Friend* f : sorted) {
    rows.push_back({.label = f->profile.gamertag,
                    .sub = f->online ? (f->status.empty() ? "Online" : f->status)
                                     : "Last seen " + TimeAgo(f->last_seen),
                    .gamerpic = f->profile.gamerpic,
                    .icon_dim = !f->online,
                    .activate = [this, gt = f->profile.gamertag] { Push({PageKind::kGamercard, gt, gt}); }});
  }
  if (rows.empty()) rows.push_back({.label = "No friends yet", .sub = "Add some from the Social blade.", .disabled = true});
}

void GuideDialog::RequestsRows(std::vector<Row>& rows, Page&) {
  for (const FriendRequest& r : backend_->friend_requests()) {
    rows.push_back({.label = r.from.gamertag,
                    .sub = "Sent " + TimeAgo(r.time),
                    .gamerpic = r.from.gamerpic,
                    .activate = [this, gt = r.from.gamertag] { AnswerRequest(gt); }});
  }
  const auto me = backend_->signed_in() ? backend_->me().xuid : 0;
  for (const std::string& name : sent_requests::List(config_.data_dir, me)) {
    if (FindFriend(name)) {  // accepted
      sent_requests::Set(config_.data_dir, me, name, false);
      continue;
    }
    rows.push_back({.label = name, .sub = "Request you sent", .activate = [this, name, me] {
      ShowMessage({"Friend Request", "Cancel your friend request to " + name + "?", {"Cancel Request", "Keep"}, 1,
                   [this, name, me](int i) {
                     if (i != 0 || !backend_->signed_in() || backend_->me().xuid != me) return;
                     backend_->RemoveFriend(name);
                     sent_requests::Set(config_.data_dir, me, name, false);
                   }});
    }});
  }
  if (rows.empty()) rows.push_back({.label = "No friend requests", .disabled = true});
}

void GuideDialog::NotificationsRows(std::vector<Row>& rows, Page&) {
  if (!backend_->notifications().empty()) {
    rows.push_back({.label = "Clear All Notifications", .glyph = Glyph::kBell, .activate = [this] {
                      std::vector<uint64_t> ids;
                      for (const auto& n : backend_->notifications()) ids.push_back(n.id);
                      std::sort(ids.begin(), ids.end());
                      ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
                      for (const auto id : ids) backend_->Dismiss(id);
                    }});
  }
  for (const Notification& n : backend_->notifications()) {
    Row row{.label = n.from.empty() ? "RexLiveless" : n.from,
            .sub = n.text,
            .detail = TimeAgo(n.time),
            .gamerpic = n.from.empty() ? -1 : n.from_gamerpic,
            .unread = n.unread,
            .activate = [this, n] { OpenNotification(n); }};
    switch (n.kind) {
      case NotificationKind::kInvite: row.glyph = Glyph::kInvite; break;
      case NotificationKind::kCrate:
      case NotificationKind::kBlueprint: row.glyph = Glyph::kCrate; break;
      case NotificationKind::kFriendRequest: row.glyph = Glyph::kAddPerson; break;
      default: break;
    }
    rows.push_back(std::move(row));
  }
  if (rows.empty()) rows.push_back({.label = "You're all caught up", .disabled = true});
}

void GuideDialog::GamercardRows(std::vector<Row>& rows, Page& page) {
  const bool mine = backend_->signed_in() &&
      (page.profile_xuid ? page.profile_xuid == backend_->me().xuid :
                          !page.arg.empty() && page.arg == backend_->me().gamertag);
  // Historical aliases are safe to display, but the backend's social APIs
  // take a name, not the pinned account ID. Do not send those actions to a
  // reused alias or to a friend entry belonging to a different account.
  const auto* name_match = FindFriend(page.arg);
  if (page.profile_xuid && !mine &&
      (!page.profile_name_verified || (name_match && name_match->profile.xuid != page.profile_xuid))) {
    rows.push_back({.label = "Current gamertag unavailable",
                    .sub = "Social actions need the current gamertag for this account.",
                    .disabled = true});
    return;
  }
  // The invites come first on another player's card.
  if (!mine) {
    const Friend* f = name_match;
    rows.push_back(NeedSignIn({.label = "Invite to Game",
                    .disabled = f && !f->online,
                    .activate = [this, gt = page.arg] {
                      const std::string session = sessions::HostedSessionId();
                      if (session.empty()) {
                        ShowMessage({"Invite to Game", "Host an online lobby first, then invite " + gt + ".", {"OK"}});
                        return;
                      }
                      backend_->SendInvite(gt, session, [this, gt](const Result& r) {
                        if (r.ok) ShowToast({.glyph = Glyph::kInvite, .line1 = "Invite sent", .line2 = "to " + gt});
                        else ShowMessage({"Invite to Game", r.error, {"OK"}});
                      });
                    }}));
    rows.push_back(NeedSignIn({.label = "Invite to Party", .activate = [this] {
                                 NotSupported("Party", "RexLiveless does not currently support party chat.");
                               }}));
  }
  // Their games, achievements and leaderboard places.
  rows.push_back(NeedSignIn({.label = "Games", .glyph = Glyph::kTrophy, .activate = [this, gt = page.arg] {
                               Push({PageKind::kPlayerGames, "Games", gt});
                             }}));
  if (!mine) {
    rows.push_back(NeedSignIn({.label = "Compare Achievements", .activate = [this, gt = page.arg] {
                                 Push({PageKind::kCompareGames, "Compare Achievements", gt});
                               }}));
  }
  if (!mine) {
    const auto* who = FindFriend(page.arg);
    uint64_t xuid = page.profile_xuid ? page.profile_xuid : who ? who->profile.xuid : 0;
    for (const auto& card : net::OtherPlayerCards())  // someone in the match, by name
      if (!xuid && card.gamertag == page.arg) xuid = card.xuid;
    if (xuid) {
      const bool muted = net::UnoVoiceMuted(xuid);
      rows.push_back({.label = muted ? "Unmute Voice" : "Mute Voice",
                      .activate = [xuid, muted] { net::SetUnoVoiceMuted(xuid, !muted); }});
    }
  }
  if (mine) {
    rows.push_back({.label = "Change Gamerpic", .activate = [this] { Push({PageKind::kChangeGamerpic, "Change Gamerpic"}); }});
    rows.push_back({.label = "Edit Motto", .activate = [this] { EditMotto(); }});
    const uint64_t me = backend_->me().xuid;
    const int zone = zones::Load(config_.data_dir, me);
    const auto choose = [this, me](int next) {
      if (!backend_->signed_in() || backend_->me().xuid != me) return;
      zones::Save(config_.data_dir, me, next);
      backend_->SetZone(zones::kNames[next]);
    };
    rows.push_back({.label = "Gamer Zone",
                    .detail = zones::kNames[zone],
                    .activate = [choose, zone] { choose((zone + 1) % zones::kCount); },
                    .step = [choose, zone](int d) { choose((zone + d + zones::kCount) % zones::kCount); }});
  } else if (!FindFriend(page.arg)) {
    // Someone the title showed (XShowGamerCardUI) who isn't a friend.
    rows.push_back({.label = "Send Friend Request", .activate = [this, gt = page.arg] {
                      Busy("Sending friend request...");
                      backend_->SendFriendRequest(gt, [this, gt](const Result& r) {
                        busy_.reset();
                        if (r.ok) sent_requests::Set(config_.data_dir, backend_->me().xuid, gt, true);
                        if (r.ok) ShowToast({.glyph = Glyph::kAddPerson, .line1 = "Friend request sent", .line2 = "to " + gt});
                        else ShowMessage({"Add Friend", r.error, {"OK"}});
                      });
                    }});
  } else {
    rows.push_back({.label = "Send Message", .activate = [this, gt = page.arg] { Compose(gt); }});
    rows.push_back({.label = "Remove Friend", .activate = [this, gt = page.arg] {
                      ShowMessage({"Remove Friend", "Remove " + gt + " from your friends list?",
                                   {"Remove", "Cancel"}, 0, [this, gt](int i) {
                                     if (i != 0) return;
                                     backend_->RemoveFriend(gt);
                                     Pop();
                                   }});
                    }});
  }
  if (!mine) PlayerReviewRows(rows);
}

void GuideDialog::NotSupported(const std::string& title, const std::string& text) {
  ShowMessage({title, text, {"OK"}});
}

// Another player's card: the 360's Send Feedback and Report. RexLiveless can't
// take either yet, so each says so, and every card shows five empty stars.
void GuideDialog::PlayerReviewRows(std::vector<Row>& rows) {
  // The 360 showed another player's friends; RexLiveless has no way to ask yet.
  rows.push_back(NeedSignIn({.label = "View Friends", .activate = [this] {
                               NotSupported("View Friends", "RexLiveless does not currently support viewing another player's friends.");
                             }}));
  rows.push_back(NeedSignIn({.label = "Send Feedback", .activate = [this] {
                               NotSupported("Send Feedback", "RexLiveless does not currently support sending player feedback.");
                             }}));
  rows.push_back(NeedSignIn({.label = "Report Player", .activate = [this] {
                               NotSupported("Report Player", "RexLiveless does not currently support reporting players.");
                             }}));
}

// The club page every member sees. Club Settings sits under it for the owner
// only. RexLiveless has no clubs yet, so it is empty and nobody owns one.
void GuideDialog::ClubsRows(std::vector<Row>& rows) {
  const auto unsupported = [this] { NotSupported("Clubs", "RexLiveless does not currently support clubs."); };
  static constexpr const char* kFields[][2] = {
      {"Club Name", "None"},     {"Club Logo", "None"},         {"Members", "0"},
      {"Created", "Never"},      {"Favorite Game", "Not Set"},  {"Clan Tag", "None"},
  };
  for (const auto& field : kFields) rows.push_back({.label = field[0], .detail = field[1]});
  const bool owner = false;  // the signed-in player owns this club
  if (owner) rows.push_back({.label = "Club Settings", .activate = unsupported});
  rows.push_back({.label = "Create Club", .glyph = Glyph::kAddPerson, .activate = unsupported});
  rows.push_back({.label = "Join Club", .glyph = Glyph::kPeople, .activate = unsupported});
}

const Friend* GuideDialog::FindFriend(const std::string& gamertag) const {
  for (const Friend& f : backend_->friends()) {
    if (f.profile.gamertag == gamertag) return &f;
  }
  return nullptr;
}

std::string GuideDialog::GamertagOf(uint64_t xuid) const {
  xuid = AccountXuidFor(xuid);
  if (!xuid) return {};
  if (backend_->signed_in() && xuid == backend_->me().xuid) return backend_->me().gamertag;
  for (const Friend& f : backend_->friends()) {
    if (f.profile.xuid == xuid) return f.profile.gamertag;
  }
  if (const auto row = stats::CachedBoardPlayer(xuid)) return row->gamertag;
  if (auto name = stats::KnownGamertag(xuid); !name.empty()) return name;
  // Someone else in the match: their player card says who they are (their picture then comes from their profile).
  for (const auto& card : net::OtherPlayerCards())
    if (card.xuid == xuid) return card.gamertag;
  return sessions::HostGamertag(xuid);
}

uint64_t GuideDialog::AccountXuidFor(uint64_t xuid) const {
  if (!xuid || !backend_->signed_in()) return 0;
  if (xuid == backend_->me().xuid) return xuid;
  if (config_.local_profile_xuid && config_.local_profile_xuid(user_) == xuid)
    return backend_->me().xuid;
  return (xuid >> 48) == 0x0009 ? xuid : 0;
}

void GuideDialog::SetTitleUi(bool open) {
  auto* title = REX_RUNTIME();
  if (!title || !title->IsRunning()) {
    title_ui_ = false;
    return;
  }
  if (title_ui_ == open) return;
  title->GetNotificationBroadcaster().BroadcastNotification(kNotifySystemUi, open ? 1 : 0);
  title_ui_ = open;
}

// The title's sign-in prompt: player 1's sign-in screen, with the title told
// the system UI is up until it closes.
void GuideDialog::ShowTitleSignIn() {
  using RequestScreen = heavy_weapon::signin_request::Screen;
  using RequestAction = heavy_weapon::signin_request::Action;
  const auto state = screen_ == Screen::kClosed ? RequestScreen::Closed :
                     screen_ == Screen::kSignIn ? RequestScreen::SignIn : RequestScreen::Other;
  const bool primary_signed_in = backends_[0] && backends_[0]->signed_in();
  const auto action = heavy_weapon::signin_request::Decide(primary_signed_in, state, closing_, user_ == 0);
  if (action == RequestAction::None) return;
  if (action == RequestAction::OpenPrimarySignIn) OpenFor(0, -1);
  // Confirm the real UI owner/state after OpenFor; do not notify the title
  // for a Home/Profile screen, an already signed-in account, or another user.
  if (screen_ != Screen::kSignIn || user_ != 0 || closing_ ||
      !backend_ || backend_->signed_in()) return;
  SetTitleUi(true);
}

void GuideDialog::ShowTitleGamercard(uint64_t xuid) {
  if (screen_ == Screen::kClosed) {
    // The title's request is player 1's.
    user_ = 0;
    controller_ = -1;
    backend_ = &BackendFor(0);
  }
  if (screen_ == Screen::kSignIn || !backend_->signed_in()) return;
  const auto owner = AccountXuidFor(xuid);
  const std::string gamertag = GamertagOf(owner);
  if (gamertag.empty()) {
    REXLOG_INFO("Rexglue Guide: no gamer card for XUID {:016X}: not a friend or a host", xuid);
    ShowToast({.glyph = Glyph::kAddPerson, .line1 = "Gamer card unavailable",
               .line2 = "That player isn't known to RexLiveless"});
    return;
  }
  const auto me = backend_->me().xuid;
  Page card{PageKind::kGamercard, owner && owner == me ? "Profile" : gamertag, gamertag};
  // Match and lobby gamercards may not have a leaderboard row. Keep their
  // account ID so a matching display name cannot route actions to another user.
  card.profile_xuid = owner;
  if (const auto row = stats::CachedBoardPlayer(owner)) card.profile_gamerpic = row->gamerpic;
  if (screen_ == Screen::kGuide && !closing_) {
    Push(card);
    return;
  }
  OpenGuide();
  blade_ = BladeOf(kSocialBlade);
  stacks_[size_t(blade_)] = {card};
  SetTitleUi(true);
}

void GuideDialog::AddFriend() {
  OpenKeyboard({"Add Friend", "Enter the gamertag of the person you want to add.", "", false, 15,
                  [this](std::optional<std::string> text) {
                    if (!text || text->empty()) return;
                    Busy("Sending friend request...");
                    backend_->SendFriendRequest(*text, [this, gt = *text](const Result& r) {
                      busy_.reset();
                        if (r.ok) sent_requests::Set(config_.data_dir, backend_->me().xuid, gt, true);
                      if (r.ok) ShowToast({.glyph = Glyph::kAddPerson, .line1 = "Friend request sent", .line2 = "to " + gt});
                      else ShowMessage({"Add Friend", r.error, {"OK"}});
                    });
                  }, true});
}

void GuideDialog::AnswerRequest(const std::string& gamertag) {
  ShowMessage({"Friend Request", gamertag + " wants to be your friend.", {"Accept", "Decline", "Cancel"}, 0,
               [this, gamertag](int i) {
                 if (i == 0 || i == 1) backend_->AnswerFriendRequest(gamertag, i == 0);
               }});
}

void GuideDialog::OpenNotification(const Notification& n) {
  backend_->MarkRead(n.id);
  switch (n.kind) {
    case NotificationKind::kInvite:
      ShowMessage({"Game Invite", n.from + " " + n.text + ".", {"Join Game", "Decline", "Cancel"}, 0,
                   [this, n](int i) {
                     if (i == 1) backend_->Dismiss(n.id);
                     if (i != 0) return;
                     std::string playing;
                     for (const Friend& f : backend_->friends())
                       if (f.profile.xuid == n.from_xuid) playing = f.title_id;
                     if (const auto other = sessions::OtherGameOfInvite(n.session_id, playing); !other.empty()) {
                       const auto game = cross_game::Find(other);
                       if (!game || !config_.on_quit) {
                         ShowMessage({"Game Invite", "The game for this invite isn't installed on this device, so you can't accept the invite.", {"OK"}});
                         return;
                       }
                       ShowMessage({"Game Invite", "This game will close and the other one will start. Any progress since your last save will be lost.",
                                    {"Join Game", "Cancel"}, 0, [this, n, account = backend_->me().xuid, other, game](int choice) {
                                      if (choice != 0 || !backend_->signed_in() || backend_->me().xuid != account) return;
                                      if (!cross_game::Leave(other, {n.session_id, n.from_xuid}, backend_->me().xuid) ||
                                          !cross_game::Start(*game)) {
                                        ShowMessage({"Game Invite", "The other game couldn't be started.", {"OK"}});
                                        return;
                                      }
                                      backend_->Dismiss(n.id);
                                      config_.on_quit();
                                    }});
                       return;
                     }
                     std::string error;
                     if (n.session_id.empty() || !sessions::AcceptInvite(n.session_id, n.from_xuid, &error)) {
                       ShowMessage({"Game Invite", error.empty() ? "That game has ended." : error, {"OK"}});
                       return;
                     }
                     backend_->Dismiss(n.id);
                     Close();
                   }});
      break;
    case NotificationKind::kCrate:
      ShowMessage({"Crate Delivered", n.from + " " + n.text + ". Open it from your garden.", {"OK"}});
      break;
    case NotificationKind::kBlueprint:
      ShowMessage({"Blueprint Received", n.from + " " + n.text + ". Find it in your garage's blueprint inbox.", {"OK"}});
      break;
    case NotificationKind::kFriendRequest: AnswerRequest(n.from); break;
    default: ShowMessage({n.from.empty() ? "RexLiveless" : n.from, n.text, {"OK"}}); break;
  }
}

}  // namespace rexglue_guide
