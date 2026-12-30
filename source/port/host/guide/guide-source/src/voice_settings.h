#pragma once
// Voice chat's settings and talk key (voice.h does the talking). None of them is shown in the Guide, which says
// voice chat is Disabled.
#include <rex/settings_registry.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

namespace rexglue_guide::voice {
class Settings final : public rex::SettingOwner {
 public:
  Settings() : SettingOwner("heavy_weapon") {}
  REX_SETTING(bool, voice_chat, false, "Enable online voice chat");
  REX_SETTING(bool, voice_open_mic, false, "Transmit without holding the talk key");
  REX_SETTING(bool, voice_friends_only, false, "Limit voice chat to RexLiveless friends");
  REX_SETTING(rex::i32, voice_chat_volume, 100, "Incoming voice volume", rex::Range{0, 100});
  REX_SETTING(std::string, push_to_talk_key, "T", "Hold this key to transmit voice");
};
inline Settings settings;

// The talk key is read on the UI thread and used on the network thread; a lease, so a stalled UI stops transmitting.
inline std::atomic<std::int64_t> ptt_lease{0};
inline std::int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline void SamplePtt(bool held) { ptt_lease.store(held ? NowMs() : 0, std::memory_order_release); }
inline bool PttHeld() {
  const auto then = ptt_lease.load(std::memory_order_acquire), now = NowMs();
  return then > 0 && now >= then && now - then <= 200;
}
}  // namespace rexglue_guide::voice
