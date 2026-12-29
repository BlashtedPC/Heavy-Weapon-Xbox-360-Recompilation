// Built against the Discord Social SDK and kept out of the game executable.
#include "hw_discord_api.h"
#define DISCORDPP_IMPLEMENTATION
#include <discordpp.h>
#include <atomic>
#include <memory>

namespace {
struct Client {
  discordpp::Client sdk;
  std::shared_ptr<std::atomic_bool> failed = std::make_shared<std::atomic_bool>(false);
};
void* Create(std::uint64_t id) {
  try {
    auto* c = new Client;
    c->sdk.SetApplicationId(id);
    return c;
  } catch (...) { return nullptr; }
}
void Pump(void* p) { try { discordpp::RunCallbacks(); } catch (...) { static_cast<Client*>(p)->failed->store(true); } }
void Publish(void* p, const char* details, const char* state) {
  auto& c = *static_cast<Client*>(p);
  try {
    discordpp::Activity activity;
    activity.SetType(discordpp::ActivityTypes::Playing);
    activity.SetName("Heavy Weapon");
    if (details && *details) activity.SetDetails(std::string(details));
    if (state && *state) activity.SetState(std::string(state));
    // No account, party, URL, secret or join capability.
    c.sdk.UpdateRichPresence(std::move(activity), [weak = std::weak_ptr(c.failed)](discordpp::ClientResult result) {
      if (auto f = weak.lock(); f && !result.Successful()) f->store(true);
    });
  } catch (...) { c.failed->store(true); }
}
void Clear(void* p) { try { static_cast<Client*>(p)->sdk.ClearRichPresence(); } catch (...) {} }
bool Failed(void* p) { return static_cast<Client*>(p)->failed->exchange(false); }
const HwDiscordProvider api{sizeof(HwDiscordProvider), 1, Create, Pump, Publish, Clear, Failed};
}  // namespace

extern "C" __declspec(dllexport) const HwDiscordProvider* HwGetDiscordProvider() { return &api; }
