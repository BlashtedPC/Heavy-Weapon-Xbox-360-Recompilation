#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

namespace rexglue_guide::sessions::uno_online_version {
using Version = std::array<unsigned, 3>;
enum class Decision { kAllow, kUpdate, kUnavailable };
inline constexpr std::string_view kUpdateMenu = "uno_online_update_required";
inline constexpr std::string_view kUnavailableMenu = "uno_online_version_unavailable";
inline constexpr std::string_view kUpdateText =
    "Update UNO to the latest version to play online. Use RecompLauncher or download it from GitHub Releases. Offline play is still available.";

inline std::optional<Version> Parse(std::string_view version) {
  if (version.starts_with('v')) version.remove_prefix(1);
  Version parts{};
  for (size_t i = 0; i < parts.size(); ++i) {
    const auto dot = version.find('.');
    if ((i == parts.size() - 1) != (dot == std::string_view::npos)) return {};
    const auto piece = version.substr(0, dot);
    if (piece.empty() || piece.size() > 6 || (piece.size() > 1 && piece.front() == '0') ||
        piece.find_first_not_of("0123456789") != std::string_view::npos) return {};
    const auto result = std::from_chars(piece.data(), piece.data() + piece.size(), parts[i]);
    if (result.ec != std::errc{} || result.ptr != piece.data() + piece.size()) return {};
    if (dot != std::string_view::npos) version.remove_prefix(dot + 1);
  }
  return parts;
}

inline Decision EvaluateRelease(int status, std::string_view body, std::string_view build) {
  const auto current = Parse(build);
  if (status != 200 || !current || body.size() > 512 * 1024) return Decision::kUnavailable;
  const auto release = nlohmann::json::parse(body, nullptr, false);
  if (!release.is_object() || !release.contains("draft") || !release["draft"].is_boolean() ||
      !release.contains("prerelease") || !release["prerelease"].is_boolean() ||
      release["draft"].get<bool>() || release["prerelease"].get<bool>() ||
      !release.contains("tag_name") || !release["tag_name"].is_string()) return Decision::kUnavailable;
  const auto& tag = release["tag_name"].get_ref<const std::string&>();
  const auto published = tag.starts_with('v') ? Parse(tag) : std::nullopt;
  if (!published) return Decision::kUnavailable;
  if (*published <= *current) return Decision::kAllow;
  const auto assets = release.find("assets");
  if (assets == release.end() || !assets->is_array()) return Decision::kUnavailable;
  // Do not force a migration while platform files are still uploading.
  const std::string prefix = "UnoRecomp-" + tag;
  const std::array names{prefix + "-Windows-x64.zip", prefix + "-Linux-x64.zip",
                         prefix + "-android-arm64.apk"};
  unsigned uploaded = 0;
  for (const auto& asset : *assets) {
    if (!asset.is_object() || !asset.contains("name") || !asset["name"].is_string() ||
        !asset.contains("state") || !asset["state"].is_string() || asset["state"] != "uploaded" ||
        !asset.contains("size") || !asset["size"].is_number_unsigned() || asset["size"] == 0) continue;
    for (size_t i = 0; i < names.size(); ++i) if (asset["name"] == names[i]) uploaded |= 1u << i;
  }
  return uploaded == 0b111 ? Decision::kUpdate : Decision::kAllow;
}

inline bool IsOnlineCreate(uint32_t flags, const uint8_t* info) {
  constexpr uint32_t host = 0x01, presence = 0x02, matchmaking = 0x08, peer = 0x20;
  if (!(flags & host) && info && (info[0] & 0xF0) == 0x80) return true;
  // Don't gate local/System Link or the single-player-with-stats flag combination.
  return (flags & matchmaking) || ((flags & (presence | peer)) == (presence | peer));
}
}
