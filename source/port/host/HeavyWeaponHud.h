#pragma once

#include <rex/result.h>
#include <filesystem>
#include <string>

namespace rex {
class SettingsRegistry;
namespace ui {
class IUISystem;
}
}

namespace heavy_weapon {

rex::Result<void> RegisterHudSettings(rex::SettingsRegistry& settings);
rex::Result<void> AttachHud(rex::ui::IUISystem& ui, const std::filesystem::path& app_root);
bool MainMenuLoaded();  // the game has shown its main menu; nothing of ours interrupts the intro before that
void StartPlaytime(const std::filesystem::path& user_root);
void StopPlaytime();
void ResetPlaytimeInterval();
struct LocalPlaytimeStatus {
  std::string formatted;
  bool available=false;
  bool write_pending=false;
};
LocalPlaytimeStatus ReadLocalPlaytime();

}  // namespace heavy_weapon

