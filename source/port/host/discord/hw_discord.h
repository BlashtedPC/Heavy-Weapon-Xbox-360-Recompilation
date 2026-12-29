#pragma once
// Discord Rich Presence: what the player is doing, in two short lines.
#include "hw_discord_api.h"
#include "hw_signals.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace heavy_weapon::discord {
constexpr std::uint64_t kApplicationId = 1587163978205888785ULL;

struct Activity {
  std::string details, state;
  bool operator==(const Activity&) const = default;
};

inline Activity Describe(const signals::State& s) {
  if (!s.known) return {"Playing Heavy Weapon", ""};
  if (s.menu) return {"At the Main Menu", "Choosing a game mode"};
  if (!s.playing) return {"In the Menus", ""};
  // No score: the game's stored score trails the one on screen.
  if (s.mode == 1) return {"Playing Missions", "Mission " + std::to_string(s.mission + 1)};
  if (s.mode == 3) return {"Playing Survival", "Holding out against the onslaught"};
  return {"In Battle", ""};
}

class Presence {
 public:
  Presence() = default;
  Presence(const Presence&) = delete;
  Presence& operator=(const Presence&) = delete;
  ~Presence() { Clear(); }

  // Called every frame from the UI thread.
  void Tick(bool enabled, const signals::State& s) {
    const auto now = std::chrono::steady_clock::now();
    const bool trace = std::getenv("HW_DISCORD_TRACE") != nullptr;
    if (client_) api_->pump(client_);
    if (!enabled) { Clear(); return; }
    const auto next = Describe(s);
    if (trace && !(next == traced_)) {
      traced_ = next;
      REXSYS_INFO("Discord status: {} | {}", next.details, next.state);
    }
    // Private test runs never reach a real Discord account.
    if (std::getenv("REXLIVELESS_MOCK") || !Load(now)) return;
    const bool failed = api_->failed(client_);
    // A new scene goes out quickly; other changes wait longer.
    const bool scene = next.details != sent_.details;
    const auto wait = scene ? std::chrono::seconds(4) : std::chrono::seconds(15);
    if (now - sent_at_ < wait) return;
    if (next == sent_ && !failed && now - sent_at_ < std::chrono::minutes(1)) return;
    api_->publish(client_, next.details.c_str(), next.state.c_str());
    sent_ = next;
    sent_at_ = now;
  }

 private:
  void Clear() {
    if (!client_ || sent_.details.empty()) return;
    api_->clear(client_);
    api_->pump(client_);
    sent_ = {};
    sent_at_ = {};
  }
  bool Load(std::chrono::steady_clock::time_point now) {
    if (client_) return true;
#ifdef _WIN32
    if (now < retry_) return false;
    retry_ = now + std::chrono::minutes(1);
    wchar_t exe[32768]{};
    const auto length = GetModuleFileNameW(nullptr, exe, 32768);
    if (!length || length >= 32768) return false;
    std::wstring path(exe, length);
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"heavy_weapon_discord_provider.dll";
    // Never unloaded: a Discord callback may still finish later.
    const auto module = LoadLibraryExW(path.c_str(), nullptr,
                                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module) return false;
    // The Discord library's own unload waits for a thread Windows has already
    // ended, which leaves the game running with no window. Runs after the app
    // has shut down and saved, before libraries are unloaded.
    std::atexit([] { std::fflush(nullptr); TerminateProcess(GetCurrentProcess(), 0); });
    const auto entry = reinterpret_cast<HwDiscordProviderEntry>(GetProcAddress(module, "HwGetDiscordProvider"));
    const auto* api = entry ? entry() : nullptr;
    if (!api || api->version != 1 || api->size != sizeof(HwDiscordProvider)) return false;
    api_ = api;
    client_ = api->create(kApplicationId);
    return client_ != nullptr;
#else
    (void)now;
    return false;
#endif
  }

  const HwDiscordProvider* api_ = nullptr;
  void* client_ = nullptr;
  Activity sent_, traced_;
  std::chrono::steady_clock::time_point sent_at_{}, retry_{};
};

inline bool SettingOn(const char* name, bool fallback) {
  const auto found = REX_SETTINGS().Find(name);
  return found ? found.value()->GetText() == "true" : fallback;
}
}  // namespace heavy_weapon::discord
