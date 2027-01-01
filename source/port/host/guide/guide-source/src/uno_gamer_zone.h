#pragma once
// Gamer zones, as on the 360. The player's choice is kept on this device and
// sent with the profile; other players' zones show once the server returns them.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>

namespace rexglue_guide::zones {
inline constexpr const char* kNames[] = {"None", "Recreation", "Pro", "Family", "Underground"};
inline constexpr int kCount = 5;
inline int Index(const std::string& name) {
  for (int i = 1; i < kCount; ++i)
    if (name == kNames[i]) return i;
  return 0;
}
inline std::map<uint64_t, int>& Cache() {
  static std::map<uint64_t, int> cache;
  return cache;
}
inline std::filesystem::path File(const std::filesystem::path& dir, uint64_t xuid) {
  return dir / ("gamer_zone_" + std::to_string(xuid) + ".txt");
}
// UI thread only.
inline int Load(const std::filesystem::path& dir, uint64_t xuid) {
  if (const auto it = Cache().find(xuid); it != Cache().end()) return it->second;
  std::string name;
  std::ifstream(File(dir, xuid)) >> name;
  return Cache()[xuid] = Index(name);
}
inline void Save(const std::filesystem::path& dir, uint64_t xuid, int zone) {
  Cache()[xuid] = zone;
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  std::ofstream(File(dir, xuid), std::ios::trunc) << kNames[zone];
}
}  // namespace rexglue_guide::zones
