// Message boxes, the busy box and toasts.

#include "../lang/guide_text.h"
#include "../lang/guide_lang.h"
#include <fstream>
#include <iterator>
#include <span>
#include <mutex>
#include <utility>
#include <vector>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <utility>

#include "audio.h"
#include "guide_dialog.h"
#include "HeavyWeaponToastGate.h"
#include "sign_in_friends.h"
#include "imgui.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

void GuideDialog::ShowMessage(Prompt box) {
  box.selected = 0;
  message_ = std::move(box);
}

void GuideDialog::DrawMessage(ImDrawList* dl) {
  const Prompt& box = *message_;
  dl->AddRectFilled(ImVec2(0, 0), display_, IM_COL32(0, 0, 0, 110));
  const float w = Px(640);
  const float wrap = w - Px(64);
  const ImVec2 body = Regular()->CalcTextSizeA(Px(22), FLT_MAX, wrap, guide_lang::Trs(box.body).c_str());
  const float h = Px(84) + body.y + Px(24) + Px(56) * float(box.buttons.size()) + Px(20);
  // The bottom of the game's 16:9 picture, so a tall window never puts it in a black bar.
  const float picture_bottom = std::min(display_.y, (display_.y + display_.x * 9.0f / 16.0f) * 0.5f);
  const ImVec2 p0(std::floor((display_.x - w) * 0.5f), std::floor((display_.y - h) * 0.5f)), p1(p0.x + w, p0.y + h);
  // A message sits over the Guide, so as glass it's more solid, and shows the Guide under it rather than the game.
  if (!GlassPanel(dl, p0, p1, Px(12), color::kBlade, 0.72f, 1.0f, 0, true, false)) {
    Shadow(dl, p0, p1, Px(12), Px(32), 1.0f);
    dl->AddRectFilled(p0, p1, color::kBlade, Px(12));
  }
  Text(dl, Semibold(), Px(30), ImVec2(p0.x + Px(32), p0.y + Px(24)), color::kText, box.title);
  guide_lang::AddText(*dl, Regular(), Px(22), ImVec2(p0.x + Px(32), p0.y + Px(76)), color::kTextDim, guide_lang::Trs(box.body).c_str(), nullptr, wrap);
  message_buttons_.clear();
  float y = p0.y + Px(84) + body.y + Px(20);
  for (size_t i = 0; i < box.buttons.size(); ++i) {
    const ImVec2 b0(p0.x + Px(24), y), b1(p1.x - Px(24), y + Px(52));
    if (int(i) == box.selected) dl->AddRectFilled(b0, b1, color::kGreen, Px(6));
    Text(dl, Regular(), Px(26), ImVec2(b0.x + Px(18), b0.y + Px(10)), color::kText, box.buttons[i]);
    message_buttons_.push_back({b0, b1});
    y += Px(56);
  }
}

void GuideDialog::DrawBusy(ImDrawList* dl) {
  dl->AddRectFilled(ImVec2(0, 0), display_, IM_COL32(0, 0, 0, 110));
  const ImVec2 ts = Measure(Regular(), Px(26), *busy_);
  const float w = std::max(Px(420), ts.x + Px(140)), h = Px(96);
  // The bottom of the game's 16:9 picture, so a tall window never puts it in a black bar.
  const float picture_bottom = std::min(display_.y, (display_.y + display_.x * 9.0f / 16.0f) * 0.5f);
  const ImVec2 p0(std::floor((display_.x - w) * 0.5f), std::floor((display_.y - h) * 0.5f)), p1(p0.x + w, p0.y + h);
  if (!GlassPanel(dl, p0, p1, Px(12), color::kBlade, 0.72f, 1.0f, 0, true, false)) dl->AddRectFilled(p0, p1, color::kBlade, Px(12));
  Spinner(dl, ImVec2(p0.x + Px(52), (p0.y + p1.y) * 0.5f), Px(18), time_, color::kGreenLight);
  Text(dl, Regular(), Px(26), ImVec2(p0.x + Px(92), (p0.y + p1.y) * 0.5f - ts.y * 0.5f), color::kText, *busy_);
}

namespace {
std::mutex g_notices_mutex;
std::vector<std::pair<std::string, std::string>> g_notices;
}

void GuideDialog::DrawToasts(ImDrawList* dl, float dt) {
  {
    std::lock_guard lock(g_notices_mutex);
    // Heavy Weapon's notices carry the game's own icon, read from the player's copy.
    ui::ImageRef icon{};
    if (!g_notices.empty()) {
      std::string root;
      if (const auto setting = REX_SETTINGS().Find("title.game_root")) root = setting.value()->GetText();
      std::ifstream in(rex::string::to_path(root) / "Images" / "title_image.png", std::ios::binary);
      const std::string file{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      if (!file.empty())
        icon = textures_.Picture("hw-title", std::span(reinterpret_cast<const uint8_t*>(file.data()), file.size()));
    }
    for (auto& [line1, line2] : g_notices) {
      Toast toast{.glyph = Glyph::kCheck, .line1 = std::move(line1), .line2 = std::move(line2)};
      toast.icon = icon;
      ShowToast(std::move(toast));
    }
    g_notices.clear();
  }
  achievement_toast_hover_=false;
  achievement_toast_bounds_valid_=false;
  (void)heavy_weapon_toast::Pointer().ConsumeTouchFallback();
  heavy_weapon_toast::Pointer().ClearPresentation();
  if ((config_.streamer_privacy_active && config_.streamer_privacy_active())) {
    for (auto& toast : toasts_) sign_in_friends::Shared().Unqueue(&toast);
    toasts_.clear();
    return;
  }
  PumpSignedInFriends();
  // A queued count belongs to the session that requested it, not the
  // account/controller that happens to own the Guide when it reaches the front.
  while (!toasts_.empty()) {
    const auto& top=toasts_.front();
    if(top.achievement_id &&
       (top.achievement_epoch!=achievement_epoch_.load(std::memory_order_acquire) ||
        (achievement_signed_in_&&!achievement_owner_))) {
      sign_in_friends::Shared().Unqueue(&top);
      toasts_.pop_front();continue;
    }
    const auto queued = sign_in_friends::Shared().Queued(&toasts_.front());
    if (!queued) break;
    const bool current = std::ranges::any_of(backends_, [&](const auto& backend) {
      if (!backend || backend.get() != queued->backend || !backend->signed_in() || !backend->connected() ||
          queued->identity != sign_in_friends::Identity{backend->me().xuid, backend->auth_generation()}) return false;
      return queued->message_ids.empty() || std::ranges::any_of(backend->messages(), [&](const Message& msg) {
        return !msg.sent && msg.unread && std::ranges::find(queued->message_ids, msg.id) != queued->message_ids.end();
      });
    });
    if (current && popups_) break;
    sign_in_friends::Shared().Unqueue(&toasts_.front());
    toasts_.pop_front();
  }
  if (toasts_.empty()) return;
  Toast& t = toasts_.front();
  // Not over the publisher's intro: a sign-in is greeted once the main menu is up.
  if (t.ring_player >= 0 && config_.ready_for_sign_in && !config_.ready_for_sign_in()) return;
  if (t.t == 0.0f) {
    audio::Play(Sound::kNotify);
    if (const auto queued = sign_in_friends::Shared().Queued(&t); queued && !queued->message_ids.empty())
      sign_in_friends::Shared().MailShown(*queued);
  }
  t.t += dt;
  const float life = t.line1 == "Gamer card unavailable" ? 2.4f : kToastTime;
  if (t.t >= life) {
    sign_in_friends::Shared().Unqueue(&t);
    toasts_.pop_front();
    return;
  }
  const float in = Ease(t.t / 0.3f);
  const float out = 1.0f - std::clamp((t.t - (life - 0.4f)) / 0.4f, 0.0f, 1.0f);
  const float a = in * out;
  const float h = Px(76);
  const float text_w = std::max(Measure(Semibold(), Px(24), t.line1).x, Measure(Regular(), Px(20), t.line2).x);
  const float w = std::max(Px(420), text_w + h + Px(48));
  // The bottom of the game's 16:9 picture, so a tall window never puts it in a black bar.
  const float picture_bottom = std::min(display_.y, (display_.y + display_.x * 9.0f / 16.0f) * 0.5f);
  const ImVec2 p0(std::floor((display_.x - w) * 0.5f), std::floor(picture_bottom - Px(150) + (1.0f - in) * Px(30)));
  const ImVec2 p1(p0.x + w, p0.y + h);
  if((!t.achievement_id || t.achievement_epoch==achievement_epoch_.load(std::memory_order_acquire)) && a>0.5f &&
      t.line1 != "Gamer card unavailable" && popups_ && screen_!=Screen::kSignIn && !busy_ && !keyboard_.active() && !external_keyboard_open_) {
    achievement_toast_min_=p0;achievement_toast_max_=p1;
    achievement_toast_bounds_valid_=true;
    const auto remaining=std::chrono::duration<float>(std::min(kToastTime-t.t,0.25f));
    achievement_toast_bounds_expiry_=std::chrono::steady_clock::now()+
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(remaining);
    heavy_weapon_toast::Pointer().Present({ToastIdentity(t),p0.x,p0.y,p1.x,p1.y,achievement_toast_bounds_expiry_});
    const ImVec2 mouse=ImGui::GetIO().MousePos;
    const bool inside=mouse.x>=p0.x&&mouse.x<=p1.x&&mouse.y>=p0.y&&mouse.y<=p1.y;
    const ImVec2 moved=ImGui::GetIO().MouseDelta;
    if(inside&&(moved.x!=0||moved.y!=0||ImGui::IsMouseClicked(ImGuiMouseButton_Left,false)))t.pointed=true;
    achievement_toast_hover_=inside&&t.pointed;
  }
  if (!GlassPanel(dl, p0, p1, h * 0.5f, color::kPopup, 0.6f, a)) {
    Shadow(dl, p0, p1, h * 0.5f, Px(20), a);
    dl->AddRectFilled(p0, p1, WithAlpha(color::kPopup, a), h * 0.5f);
    dl->AddRect(p0, p1, WithAlpha(IM_COL32(255, 255, 255, 30), a), h * 0.5f, 0, Px(1.5f));
  }
  const ImVec2 ic(p0.x + h * 0.5f, p0.y + h * 0.5f);
  const float r = h * 0.5f - Px(9);
  if (t.ring_player >= 0) {
    // A sign-in: the Ring of Light around the gamerpic, the player's quarter lit.
    DrawRing(dl, ic, a, t.ring_player, r + Px(4), Px(3.5f));
  } else {
    dl->AddCircleFilled(ic, r + Px(3), WithAlpha(color::kGreen, a), 40);
  }
  if (t.gamerpic >= 0) {
    Image(dl, textures_.Gamerpic(t.gamerpic), ImVec2(ic.x - r, ic.y - r), ImVec2(ic.x + r, ic.y + r), WithAlpha(color::kWhite, a), r);
  } else if (t.icon) {
    Image(dl, t.icon, ImVec2(ic.x - r, ic.y - r), ImVec2(ic.x + r, ic.y + r), WithAlpha(color::kWhite, a), r);
  } else {
    dl->AddCircleFilled(ic, r, WithAlpha(IM_COL32(40, 48, 58, 255), a), 40);
    DrawGlyph(dl, t.glyph.value_or(Glyph::kInfo), ic, r * 1.3f, WithAlpha(color::kText, a));
  }
  const float text_y = t.line2.empty() ? (h - Measure(Semibold(), Px(24), t.line1).y) * 0.5f : Px(10);
  Text(dl, Semibold(), Px(24), ImVec2(p0.x + h + Px(8), p0.y + text_y), WithAlpha(color::kText, a), t.line1);
  if (!t.line2.empty())
    Text(dl, Regular(), Px(20), ImVec2(p0.x + h + Px(8), p0.y + Px(40)), WithAlpha(color::kTextDim, a), t.line2);
}

void GuideDialog::ShowToast(Toast toast) {
  if (!popups_) return;
  toasts_.push_back(std::move(toast));
}

void GuideDialog::QueueMailToast(int user, std::string sender, std::vector<uint64_t> ids) {
  if (!popups_ || HideNotifications() || sender.empty() || ids.empty()) return;
  const auto& backend = backends_[user];
  if (!backend || !backend->signed_in()) return;
  const sign_in_friends::Identity current{backend->me().xuid, backend->auth_generation()};
  sign_in_friends::Guard guard{backend.get(), current};
  auto& sequence = sign_in_friends::Shared();
  const auto& inbox = backend->messages();
  std::erase_if(ids, [&](uint64_t id) {
    return !sequence.CanQueueMail(guard, id) ||
           std::ranges::none_of(inbox, [&](const Message& msg) {
             return msg.id == id && !msg.sent && msg.unread && sign_in_friends::SameSender(sender, msg.with);
           });
  });
  if (ids.empty()) return;
  ShowToast({.glyph = Glyph::kInvite, .line1 = "Message from " + sender});
  guard.message_ids = std::move(ids);
  sequence.MarkQueued(&toasts_.back(), std::move(guard));
}

bool GuideDialog::OpenMailToast(int user, int controller, float dt) {
  if (!popups_ || closing_ || busy_ || keyboard_.active() || draft_ ||
      user < 0 || user >= live::kMaxUsers || toasts_.empty()) return false;
  const auto& toast = toasts_.front();
  if (toast.t <= 0.0f || toast.t + dt >= kToastTime) return false;
  auto& sequence = sign_in_friends::Shared();
  const auto queued = sequence.Queued(&toast);
  const auto& backend = backends_[user];
  if (!queued || queued->message_ids.empty() || !backend || backend.get() != queued->backend ||
      !backend->signed_in() || !backend->connected() ||
      queued->identity != sign_in_friends::Identity{backend->me().xuid, backend->auth_generation()}) return false;
  const auto& messages = backend->messages();
  const auto found = std::ranges::find_if(messages, [&](const Message& message) {
    return !message.sent && message.unread &&
           std::ranges::find(queued->message_ids, message.id) != queued->message_ids.end();
  });
  if (found == messages.end() || found->with.empty()) return false;
  // Use the current authenticated inbox name for the matching authoritative
  // message ID, never copy a conversations route out of untrusted toast text.
  const std::string sender = found->with;
  sequence.Unqueue(&toast);
  toasts_.pop_front();
  OpenFor(user, controller);
  blade_ = BladeOf(kSocialBlade);
  Push({PageKind::kMessages, "Messages"});
  OpenConversation(sender);  // Existing read semantics apply only upon opening.
  return true;
}

bool GuideDialog::OpenToast(int user, int controller, float dt) {
  return OpenAchievementToast(user, controller) || OpenMailToast(user, controller, dt) ||
         OpenNotificationToast(user, controller);
}

bool GuideDialog::OpenNotificationToast(int user, int controller) {
  if (!popups_ || closing_ || busy_ || keyboard_.active() || draft_ || (config_.streamer_privacy_active && config_.streamer_privacy_active()) ||
      user < 0 || user >= live::kMaxUsers || toasts_.empty()) return false;
  const uint64_t id = toasts_.front().notification_id;
  const auto& backend = backends_[user];
  if (!id || !backend || !backend->signed_in()) return false;
  const auto& list = backend->notifications();
  const auto found = std::ranges::find(list, id, &Notification::id);
  if (found == list.end()) return false;
  const Notification n = *found;
  sign_in_friends::Shared().Unqueue(&toasts_.front());
  toasts_.pop_front();
  achievement_toast_hover_ = false;
  achievement_toast_bounds_valid_ = false;
  OpenFor(user, controller);
  blade_ = BladeOf(kSocialBlade);
  OpenNotification(n);
  return true;
}

void GuideDialog::OnNotification(int user, const Notification& n) {
  if (n.kind == NotificationKind::kMessage) {
    // Worker.Pump can finish two syncs in the same frame; maintain the
    // sign-in/friends/offline batch order before appending fresh live mail.
    PumpSignedInFriends();
    QueueMailToast(user, n.from, {n.id});
    return;
  }
  if (HideNotifications() &&
      (n.kind == NotificationKind::kInvite || n.kind == NotificationKind::kFriendRequest))
    return;
  Toast t;
  t.gamerpic = n.from.empty() ? -1 : n.from_gamerpic;
  if (n.from.empty()) t.glyph = Glyph::kInfo;
  t.line1 = n.from.empty() ? "RexLiveless" : n.from;
  t.line2 = n.text;
  t.notification_id = n.id;
  ShowToast(std::move(t));
}

void Notify(std::string line1, std::string line2) {
  std::lock_guard lock(g_notices_mutex);
  g_notices.emplace_back(std::move(line1), std::move(line2));
}

}  // namespace rexglue_guide
