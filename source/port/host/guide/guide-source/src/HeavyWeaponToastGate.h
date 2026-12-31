#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace rexglue_guide::heavy_weapon_toast {
using Clock=std::chrono::steady_clock;
struct Identity {
  std::uint32_t id=0;
  std::uint64_t epoch=0;
  bool operator==(const Identity&) const=default;
};
struct Presentation {
  Identity identity;
  float left=0, top=0, right=0, bottom=0;
  Clock::time_point expiry{};
};
inline constexpr bool OriginalId(std::uint32_t id) {
  // The verified title 58410810 original registry has exactly IDs 1-12.
  // The actual achievement manager is still the authority for details/unlock.
  return id >= 1 && id <= 12;
}
template <typename Records, typename IsUnlocked>
auto FindOriginalEarned(const Records& records, std::uint32_t id, IsUnlocked is_unlocked) {
  if (!OriginalId(id) || !is_unlocked(id)) return records.end();
  return std::ranges::find_if(records,[&](const auto& row){return row.id==id;});
}

// UI-thread state only. Exact rendered identity and time, not whichever
// notification happens to be frontmost when dispatch catches up.
class PointerGate {
 public:
  void Present(Presentation p) {
    if (p.identity.id == 0 || OriginalId(p.identity.id)) shown_=p;  // 0: a pop-up that is no achievement
    else shown_.reset();
  }
  void ClearPresentation() { shown_.reset(); }
  void CancelPending() { pending_.reset(); pending_touch_=false; }
  void Reset() { shown_.reset(); CancelPending(); held_=false; touch_.reset(); raw_touch_seen_=false; }
  [[nodiscard]] bool Matches(Identity id, Clock::time_point now) const {
    return shown_ && (id.id == 0 || OriginalId(id.id)) && shown_->identity==id && now<shown_->expiry;
  }
  [[nodiscard]] bool Hit(Identity current, float x, float y, Clock::time_point now) const {
    return Matches(current,now) && x>=shown_->left && x<=shown_->right &&
          y>=shown_->top && y<=shown_->bottom;
  }
  [[nodiscard]] bool SawRawTouch() const { return raw_touch_seen_; }
  [[nodiscard]] bool Press(Identity current, float x, float y, bool allowed, Clock::time_point now) {
    if (held_) return true; // repeat down is never a second activation.
    if (!allowed || !Matches(current,now) || !(x>=shown_->left && x<=shown_->right &&
          y>=shown_->top && y<=shown_->bottom)) return false;
    held_=true;
    pending_=*shown_; pending_touch_=false;
    return true;
  }
  [[nodiscard]] bool Held() const { return held_; }
  [[nodiscard]] bool Release() {
    if (!held_) return false;
    held_=false; return true;
  }
  // SDK touch events go straight to ImGui, not the stock guest button queue.
  // A quick down+up can occur before any ImGui frame, so retain the presented
  // identity on native touch-down and dispatch it once. No secondary contact.
  void TouchDown(std::uint32_t finger, float x, float y, Clock::time_point now) {
    raw_touch_seen_=true;
    if (touch_) return;
    touch_=finger;
    if (held_ || !shown_ || now>=shown_->expiry ||
        !(x>=shown_->left && x<=shown_->right && y>=shown_->top && y<=shown_->bottom)) return;
    pending_=*shown_; pending_touch_=true;
  }
  void TouchMove(std::uint32_t finger, float x, float y) {
    if (!touch_ || *touch_!=finger || !pending_touch_ || !pending_) return;
    if (!(x>=pending_->left && x<=pending_->right && y>=pending_->top && y<=pending_->bottom)) CancelPending();
  }
  void TouchEnd(std::uint32_t finger, bool cancelled) {
    if (!touch_ || *touch_!=finger) return;
    touch_.reset();
    if (cancelled && pending_touch_) CancelPending();
  }
  [[nodiscard]] bool ConsumeTouchFallback() {
    const bool seen=raw_touch_seen_; raw_touch_seen_=false; return seen;
  }
  [[nodiscard]] bool Take(Identity current, bool allowed, Clock::time_point now) {
    if (!pending_) return false;
    auto request=*pending_; CancelPending();
    return allowed && request.identity==current && now<request.expiry && Matches(current,now);
  }
 private:
  std::optional<Presentation> shown_, pending_;
  bool held_=false, pending_touch_=false, raw_touch_seen_=false;
  std::optional<std::uint32_t> touch_;
};
inline PointerGate& Pointer() {
  // Single installed Guide on UI thread. No guest state or thread lock held.
  static thread_local PointerGate gate;
  return gate;
}
} // namespace rexglue_guide::heavy_weapon_toast
