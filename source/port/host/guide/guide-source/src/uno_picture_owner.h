#pragma once
#include <cstdint>
namespace rexglue_guide::uno_picture {
enum class Route { kMissing, kSelf, kRemote };
constexpr Route ForOwner(uint64_t owner, uint64_t signed_in) {
  return !owner ? Route::kMissing : owner == signed_in ? Route::kSelf : Route::kRemote;
}
constexpr bool IsCurrent(uint64_t requested_xuid, int requested_id, uint64_t current_xuid, int current_id) {
  return requested_xuid && requested_xuid == current_xuid && requested_id == current_id;
}
}
