#pragma once
// Tank skins and silent stock music, made from the player's own resources.xpr.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace heavy_weapon::skins {
// A folder to lay over the game's files: the equipped tank skin painted on, mods
// applied and, for custom music, the game's own tracks muted. A mod is a folder in `mods` holding
// files laid out like the game's (or like the names inside resources.xpr, such as
// Images/tank.png); folders are applied in name order, names starting "_" are off. Returns an empty path when nothing applies
// or it cannot be made.
std::filesystem::path Prepare(const std::filesystem::path& game, const std::filesystem::path& cache,
                              std::string_view tank_id, bool mute_stock_music, const std::filesystem::path& mods,
                              std::string_view prompts);
// What Prepare() found in the mod folder.
struct ModFile {
  std::string name, note;  // the path in the folder, and whether it is used
  bool loaded;
};
const std::vector<ModFile>& ModReport();
// "playstation", "switch", "steam", "keyboard" or "xbox" (the game's own): what is connected now.
std::string ConnectedPrompts();
// The A, B, X, Y, LT and RT prompt pictures (RGBA, the game's own size) as `prompts` draws them; empty if unreadable.
std::vector<std::vector<unsigned char>> PromptPictures(const std::filesystem::path& game, std::string_view prompts);
}
