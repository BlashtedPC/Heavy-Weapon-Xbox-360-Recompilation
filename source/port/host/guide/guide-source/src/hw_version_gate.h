#pragma once
// Online play needs the latest Heavy Weapon release (the same rule as UNO and Full Auto).
#include <string_view>
#include <nlohmann/json.hpp>
#include "uno_online_version.h"

namespace heavy_weapon::version_gate {
using Decision = rexglue_guide::sessions::uno_online_version::Decision;
// This release. The update check compares it with the newest published one, so a
// stale value locks every player out of online play. make_release.py checks it.
inline constexpr std::string_view kBuild = "1.1.0";

inline Decision Evaluate(int status, std::string_view body, std::string_view build = kBuild) {
  using rexglue_guide::sessions::uno_online_version::Parse;
  const auto current = Parse(build);
  if (status == 404) return Decision::kAllow;  // nothing has been released yet
  if (status != 200 || !current || body.size() > 512 * 1024) return Decision::kUnavailable;
  const auto release = nlohmann::json::parse(body, nullptr, false);
  if (!release.is_object() || !release.contains("tag_name") || !release["tag_name"].is_string() ||
      release.value("draft", true) || release.value("prerelease", true)) return Decision::kUnavailable;
  const auto tag = release["tag_name"].get<std::string>();
  const auto published = tag.starts_with('v') ? Parse(tag) : std::nullopt;
  if (!published) return Decision::kUnavailable;
  if (*published <= *current) return Decision::kAllow;
  const auto assets = release.find("assets");
  if (assets == release.end() || !assets->is_array()) return Decision::kUnavailable;
  const auto name = "HeavyWeaponRecomp-" + tag + "-Windows-x64.zip";
  for (const auto& asset : *assets)
    if (asset.is_object() && asset.value("name", std::string()) == name &&
        asset.value("state", std::string()) == "uploaded") return Decision::kUpdate;
  return Decision::kAllow;  // do not force a move while files are still uploading
}
Decision Check();        // cached; asks GitHub at most every few minutes
bool CanUpdate();        // a newer release is known and the updater is present
bool StartUpdate();      // starts the updater; the caller then closes the game
}
