#pragma once
#include <cstdint>
#include <optional>
namespace rexglue_guide::heavy_weapon_achievement_time {
// Original title timestamps are Windows FILETIME. An unknown, pre-epoch,
// or future timestamp cannot prove an unlock time to the account service.
inline constexpr std::optional<std::int64_t> VerifiedUnixTime(std::uint64_t ft, std::int64_t now) noexcept {
  constexpr std::uint64_t ticks_per_second=10000000;
  constexpr std::uint64_t epoch=11644473600;
  const auto seconds=ft/ticks_per_second;
  if (seconds<=epoch||now<=0)return {};
  const auto unix_seconds=static_cast<std::int64_t>(seconds-epoch);
  if(unix_seconds>now)return {};
  return unix_seconds;
}
}
