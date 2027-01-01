#include <cstdlib>
#include "../host/guide/guide-source/lang/guide_lang.h"
#include "hw_live_prompts.h"
#include "hw_key_layout.h"
#include <fstream>
#include <SDL3/SDL_hints.h>
#include <rex/app/title_app.h>
#include <rex/gpu/graphics_system.h>
#include <rex/path_settings.h>
#include <rex/ui/ui_system.h>
#include <rexglue_guide/guide.h>
#include <filesystem>
#include <system_error>
#include "generated/default/heavy_weapon_init.h"
#include "HeavyWeaponHud.h"
#include "hw_pointer.h"
#include "HeavyWeaponGuideSettings.h"
#include "hw_recent_players.h"
#include "hw_career_menu.h"
#include "hw_feedback.h"
#include "hw_skins.h"
#include "hw_vr_screen.h"
#include "net.h"
#include <algorithm>
#include <cmath>
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
// The game draws at 1280x720 and the renderer scales that in whole steps, so
// each choice is the first step that covers it.
rex::i32 RenderScale(std::string_view choice) {
  if (choice == "720p") return 1;
  if (choice == "1080p" || choice == "1440p") return 2;
  if (choice == "4k") return 3;
  if (choice == "5k") return 4;
  if (choice == "8k") return 6;
#ifdef _WIN32
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) {
    // The picture keeps 16:9, so the tighter side of the desktop decides.
    const double steps = std::min(mode.dmPelsWidth / 1280.0, mode.dmPelsHeight / 720.0);
    return std::clamp(static_cast<rex::i32>(std::ceil(steps - 0.1)), 1, 6);
  }
#endif
  return 1;
}
class DisplaySettings final : public rex::SettingOwner {
 public:
  DisplaySettings() : SettingOwner("heavy_weapon_display") {}
  REX_SETTING(std::string, render_resolution, "auto",
              "Render resolution: auto (desktop), 720p, 1080p, 1440p, 4k, 5k or 8k", rex::kRequiresRestart);
  REX_SETTING(std::string, button_prompts, "auto",
              "Button pictures in the game: auto, xbox, playstation, switch, steam or keyboard", rex::kRequiresRestart);
  REX_SETTING(bool, vr_enabled, false, "Show the game on a virtual screen in an OpenXR headset",
              rex::kRequiresRestart);
  REX_SETTING(std::string, vr_input_mode, "controller", "VR pointer: controller, hands or gaze",
              rex::kRequiresRestart);
  REX_SETTING(rex::i32, vr_gaze_dwell_ms, 1250, "How long a gaze is held to select, in ms",
              rex::kRequiresRestart);
  REX_SETTING(std::string, language, "system", "Language: system, or a code such as en, ja, de, zh or ar", rex::kRequiresRestart);
};
DisplaySettings display_settings;
// The Guide's language: the player's choice, or Windows'. One the table lacks shows English.
std::string GuideLanguage(const std::string& choice) {
  if (choice != "system") return choice;
#ifdef _WIN32
  wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
  if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH)) {
    std::string locale;  // such as "zh-TW" or "zh-Hant-HK"
    for (const wchar_t* at = name; *at; ++at) locale += char(*at);
    const auto first = locale.find('-'), last = locale.rfind('-');
    const auto country = first == std::string::npos ? std::string() : locale.substr(last + 1);
    return guide_lang::SystemCode(locale.substr(0, first), country);
  }
#endif
  return "en";
}
// Whether the saved settings or the launch ask for the runtime's "fxaa_extreme". Read here
// because the SDK has not applied them yet: command line, then environment, then config file.
bool AsksForFxaaExtreme(const std::filesystem::path& default_root) {
  std::filesystem::path root = default_root, config;
  std::wstring chosen;
  int count = 0;
  wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
  for (int i = 1; args && i < count; ++i) {
    const std::wstring_view arg(args[i]);
    const auto value = [&](std::wstring_view name) {
      return arg.starts_with(name) ? std::wstring(arg.substr(name.size())) : std::wstring();
    };
    if (auto v = value(L"--app.root="); !v.empty()) root = v;
    if (auto v = value(L"--app.config_file="); !v.empty()) config = v;
    if (auto v = value(L"--gpu.xenos.swap_post_effect="); !v.empty()) chosen = v;
  }
  if (args) LocalFree(args);
  if (chosen.empty()) {
    wchar_t env[32]{};
    if (GetEnvironmentVariableW(L"REX_GPU_XENOS_SWAP_POST_EFFECT", env, 32)) chosen = env;
  }
  if (!chosen.empty()) return chosen == L"fxaa_extreme";
  std::ifstream file(config.empty() ? root / "heavy_weapon.toml" : config);
  for (std::string line; std::getline(file, line);)
    if (line.find("swap_post_effect") != std::string::npos && line.find("fxaa_extreme") != std::string::npos)
      return true;
  return false;
}
class PlaytimeWindowListener final : public rex::ui::IUIEventListener {
 public:
  void OnUIEvent(const rex::ui::UIEvent& event) override {
    using Type=rex::ui::UIEvent::Type;
    if(event.GetType()==Type::kFocus || event.GetType()==Type::kMinimized ||
       event.GetType()==Type::kRestored || event.GetType()==Type::kClosing)
      heavy_weapon::ResetPlaytimeInterval();
  }
  void OnInputEvent(rex::InputEvent&) override {}
};
}
class HeavyWeaponApp : public rex::app::TitleApp {
 public:
  HeavyWeaponApp() : TitleApp("heavy_weapon", GetRecompiledModule()) {}

 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    // Xbox Live Arcade title: unlock the full game for the player's own copy.
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kLock, "kernel.license_mask", "1"));
    // The Guide shows achievements itself; the runtime's own popup would be a second one.
    _putenv_s("REXGLUE_HIDE_BUILTIN_ACHIEVEMENT_TOAST", "1");
    // The SDK console opens on the same key as the Guide; move it out of the way.
    (void)settings.SetText(rex::SettingLayer::kLock, "ui.bind.console", "F10");
    // Wii Remotes (with or without a Nunchuk) are off in SDL unless a game asks. Before gamepads start.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_WII, "1");
    // No VRR setting: the display's variable refresh is used whenever it has it.
    (void)settings.SetText(rex::SettingLayer::kLock, "gpu.d3d12.allow_tearing", "true");
    // The game draws a 16:9 layout; told of another shape (a wide or 4:3 window) it would stretch and
    // the mouse aim would be off. It gets 720p, and other shapes get bars.
    (void)settings.SetText(rex::SettingLayer::kLock, "ui.video_mode_width", "1280");
    (void)settings.SetText(rex::SettingLayer::kLock, "ui.video_mode_height", "720");
    // No HDR or anisotropic filtering: this 2D game gains nothing from either.
    (void)settings.SetText(rex::SettingLayer::kLock, "gpu.d3d12.hdr", "false");
    (void)settings.SetText(rex::SettingLayer::kLock, "gpu.anisotropic_override", "0");
    REX_TRY_VOID(TitleApp::OnConfigure(settings));
    REX_TRY_VOID(settings.Register(display_settings));
    heavy_weapon::feedback::EnableControllerFamilies();
    // The config file and command line load after this, so follow the choice until the
    // renderer starts. Not Lock(): the first lock is final and would ignore the choice.
    const auto apply = [this](const std::string& choice) {
      auto& graphics = GetGraphics().GetSettings();
      for (auto* axis : {&graphics.resolution_scale_x, &graphics.resolution_scale_y})
        if (auto set = axis->SetText(rex::SettingLayer::kRuntime, std::to_string(RenderScale(choice))); !set)
          REXSYS_WARN("{}", set.error().GetDescription());
    };
    apply(display_settings.render_resolution.Get());
    follow_resolution_ = display_settings.render_resolution.OnChange(apply);
    // FXAA is Off or standard. Watched from here, before the config file and command line
    // load, so the runtime's "fxaa_extreme" is replaced before the renderer starts.
    // FXAA is Off or standard. The graphics setting arrives with its plugin, so the runtime's
    // "fxaa_extreme" is replaced now: the value waits for the plugin and outranks the file.
    if (AsksForFxaaExtreme(root.Get()))
      if (auto set = settings.SetText(rex::SettingLayer::kRuntime, "gpu.xenos.swap_post_effect", "fxaa"); !set)
        REXSYS_WARN("{}", set.error().GetDescription());
    REX_TRY_VOID(heavy_weapon::RegisterHudSettings(settings));
    REX_TRY_VOID(heavy_weapon::controls::ApplyDefaults(settings));
    REX_TRY_VOID(settings.Register(heavy_weapon::controller_remap::g_controller_settings));
    return rexglue_guide::RegisterSettings(settings);
  }

  rex::Result<void> OnInit() override {
    REX_TRY_VOID(TitleApp::OnInit());
    follow_resolution_ = {};
    heavy_weapon::pointer::input = &GetInput();
    REXSYS_INFO("Heavy Weapon render resolution: {} ({}x{})", display_settings.render_resolution.Get(),
                1280 * GetGraphics().GetSettings().resolution_scale_x.Get(),
                720 * GetGraphics().GetSettings().resolution_scale_y.Get());
    std::error_code ec;
    const auto app_root=std::filesystem::absolute(root.Get(),ec);
    if(ec || app_root.empty() || !app_root.is_absolute())
      return rex::Err(rex::ErrorCategory::kValidation,"Could not resolve the local Heavy Weapon application path");
    if(const auto fxaa=REX_SETTINGS().Find("gpu.xenos.swap_post_effect"))
      REXSYS_INFO("Heavy Weapon anti-aliasing: {}, waiting for restart: {}", fxaa.value()->GetText(),
                  fxaa.value()->IsRestartPending());
    // Before the title starts: it reads the console language once.
    guide_lang::SetLanguage(GuideLanguage(display_settings.language.Get()));
    // The game ships the first seven console languages; anything else leaves it in English.
    const auto language=guide_lang::XboxLanguage()<=7?std::uint32_t(guide_lang::XboxLanguage()):1u;
    if(const auto set=REX_SETTINGS().SetText("kernel.user_language",std::to_string(language)); !set)
      REXSYS_WARN("Language not applied: {}", set.error().GetDescription());
    REXSYS_INFO("Heavy Weapon language: {} (XLanguage {})", display_settings.language.Get(), language);
    PrepareGameFiles(app_root);
    if(display_settings.vr_enabled.Get())
      heavy_weapon::vr::Launch(display_settings.vr_input_mode.Get(),display_settings.vr_gaze_dwell_ms.Get());
    return heavy_weapon::AttachHud(GetUI(),app_root);
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    REX_TRY_VOID(TitleApp::OnTitleLaunch(title));
    if(!title.IsLoaded() || title.GetTitleID()!=0x58410810)
      return rex::Err(rex::ErrorCategory::kValidation,"Heavy Weapon Guide requires the verified Heavy Weapon title");

    // SDK launcher and standalone already share app.root. Keep credentials
    // outside its portable userdata save allowlist.
    std::error_code ec;
    const auto app_root=std::filesystem::absolute(root.Get(),ec);
    if(ec || app_root.empty() || !app_root.is_absolute())
      return rex::Err(rex::ErrorCategory::kValidation,"Could not resolve the Heavy Weapon profile path");

    using namespace rexglue_guide;
    using namespace heavy_weapon::controller_remap;
    // Capture the saved per-title selection; no remap until a restart or title relaunch.
    auto mapping=std::make_shared<ControllerMapping>(g_controller_settings.controller_mapping_guid.Get(),g_controller_settings.controller_mapping_profile.Get());
    if(mapping->Configured()) {
      controller_mapping_=mapping;
      (void)mapping->ApplyConnected();
      std::weak_ptr<ControllerMapping> weak=mapping;
      auto* ui=&GetUI();
      controller_change_guard_=GetInput().OnConnectionChange([weak,ui](rex::u32,bool){
        ui->PostTask([weak]{if(auto active=weak.lock())(void)active->ApplyConnected();});
      });
    }
    // Rows and blades follow UNO 2.0.1: Game Settings and Custom Music under
    // Settings, My Avatars after Download Content, Cosmetics as the right blade.
    AddMenu({.id="heavy_weapon.game_settings",.title="Game Settings",.place=MenuPlace::kSettingsRow,
        .build=[settings=std::make_shared<heavy_weapon::GuideSettings>()](Menu& menu){settings->Draw(menu);}});
    AddMenu({.id="heavy_weapon.custom_music",.title="Custom Music",.place=MenuPlace::kSettingsRow,
        .build=[muted=stock_music_muted_](Menu& menu){heavy_weapon::career::DrawMusic(menu,muted);}});
    AddMenu({.id="heavy_weapon.progression",.title="Progression",
        .place=MenuPlace::kGamesRow,.build=[](Menu& menu) {
          heavy_weapon::career::DrawProgression(menu);
          const auto local=heavy_weapon::ReadLocalPlaytime();
          menu.Button("Total Time Played",Menu::Look{
              .detail=local.available?local.formatted:"Unavailable",
              .sub="Recorded in this local save (all local profiles)",.disabled=true});
          if(local.write_pending)menu.Text("Local time could not be saved yet. Retrying.",Menu::Tone::kError);
          menu.Text("Focused game and menu time. Local only.",Menu::Tone::kDim);
        }});
    AddMenu({.id="heavy_weapon.download_content",.title="Download Content",
        .place=MenuPlace::kGamesRow,.build=[](Menu& menu) {
          menu.Text("Heavy Weapon has no official gameplay DLC.",Menu::Tone::kDim);
          menu.Text("Files and folders in DLC/Mods are loaded when Heavy Weapon starts. A name starting with _ is left out.",Menu::Tone::kDim);
          const auto& files=heavy_weapon::skins::ModReport();
          if(files.empty())menu.Text("No mods found.",Menu::Tone::kDim);
          for(std::size_t i=0;i<files.size()&&i<100;++i)
            menu.Button(files[i].name+"###mod-"+std::to_string(i),Menu::Look{.sub=files[i].note,.disabled=true});
          if(files.size()>100)menu.Text("And "+std::to_string(files.size()-100)+" more.",Menu::Tone::kDim);
        }});
    AddMenu({.id="heavy_weapon.avatar_unsupported",.title="My Avatars",.place=MenuPlace::kGamesRow,
        .unsupported="This game does not support Xbox 360 avatars."});
    AddMenu({.id="heavy_weapon.cosmetics",.title="Cosmetics",.place=MenuPlace::kRightBlade,
        .build=[](Menu& menu){heavy_weapon::career::DrawCosmetics(menu);}});
    heavy_weapon::recent_players::Store().SetRoot(app_root/"guide");
    REX_TRY_VOID(Install(GetUI(),{.title_name="Heavy Weapon",
        .recent_players=[](std::uint64_t viewer){
          std::vector<RecentPlayer> players;
          for(const auto& e:heavy_weapon::recent_players::Store().List(viewer))players.push_back({e.xuid,e.tag,e.seen});
          return players;
        },
        .data_dir=app_root/"guide",.on_quit=[this]{RequestShutdown();},
        .save_settings=[] { (void)rex::app::SaveSettings(); },
        .build="1.2.0",
        // The sign-in screen waits for the main menu: not over the logos, the intro or the title screen.
        .ready_for_sign_in=[]{return heavy_weapon::MainMenuLoaded();},
        .sign_in_description="Sign in to RexLiveless to add friends and access compatible online features."}));
    guide_installed_=true;
    // The SDK's user root is the same user-selected save location passed by
    // standalone/launcher. It need not identify a RexLiveless account.
    ec.clear();
    const auto configured_user_root=REX_PATHS().user_root.Get();
    const auto user_root=configured_user_root.empty()?std::filesystem::path{}:std::filesystem::absolute(configured_user_root,ec);
    if(!ec && !user_root.empty() && user_root.is_absolute()) {
      heavy_weapon::StartPlaytime(user_root);
      playtime_window_guard_=GetUI().AddEventListener(playtime_window_);
    }
    return rex::Ok();
  }

  void OnTitleExit(rex::kernel::TitleExitReason reason) override {
    // Return to Arcade closes the game instead of showing "The title has exited".
    if(reason==rex::kernel::TitleExitReason::kNormalExit||reason==rex::kernel::TitleExitReason::kHardExit){
      RequestShutdown();return;
    }
    TitleApp::OnTitleExit(reason);
  }

  void OnTitleUnload(rex::kernel::TitleRuntime& title) override {
    heavy_weapon::pointer::input = nullptr;
    controller_change_guard_.Reset();
    controller_mapping_.reset();
    heavy_weapon::music::Stop();
    rexglue_guide::net::StopPlayerCards();
    playtime_window_guard_.Reset();
    heavy_weapon::StopPlaytime();
    if(guide_installed_){rexglue_guide::Shutdown();guide_installed_=false;}
    TitleApp::OnTitleUnload(title);
  }

 private:
  // Progression record, custom music, and the game files with mods and button prompts.
  void PrepareGameFiles(const std::filesystem::path& app_root) {
    using namespace heavy_weapon;
    career::Store().Load(app_root/"career.json");
    career::Store().Visit(career::Now());
    music::Start(app_root/"Music", app_root/"music-choice.txt");
    std::error_code made;
    std::filesystem::create_directories(app_root/"DLC"/"Mods", made);
    stock_music_muted_=music::WantsStockMusicMuted();
    const auto game_setting=REX_SETTINGS().Find("title.game_root");
    if(!game_setting)return;
    const auto game=rex::string::to_path(game_setting.value()->GetText());
    if(game.empty())return;
    const auto chosen=display_settings.button_prompts.Get();
    auto prompts=chosen=="auto"?skins::ConnectedPrompts():chosen;
    // Keyboard players see their own keys on the X, Y and trigger prompts.
    std::string keyboard="keyboard";
    for(const auto* bind:{"hid.keybind_x","hid.keybind_y","hid.keybind_left_trigger","hid.keybind_right_trigger"}){
      const auto set=REX_SETTINGS().Find(bind);
      const auto keys=set?std::string(set.value()->GetText()):std::string();
      keyboard+="|"+heavy_weapon::keys::CapName(keys.substr(0,keys.find(',')));
    }
    // And the two keys that move left and right, for the Change Mode picture.
    keyboard+="|"+heavy_weapon::keys::CapName("A")+"|"+heavy_weapon::keys::CapName("D");
    if(prompts=="keyboard")prompts=keyboard;
    if(chosen=="auto")live_prompts::Start(game,prompts,keyboard);
    const auto overlay=skins::Prepare(game, app_root/"cache", stock_music_muted_,
                                      app_root/"DLC"/"Mods", prompts);
    if(overlay.empty())return;
    if(const auto set=REX_SETTINGS().SetText("title.game_vfs_overlay", rex::string::PathToUTF8(overlay)); !set)
      REXSYS_WARN("Mods not applied: {}", set.error().GetDescription());
    else
      REXSYS_INFO("Game file overlay in use");
  }
  bool stock_music_muted_=false;
  std::shared_ptr<heavy_weapon::controller_remap::ControllerMapping> controller_mapping_;
  rex::ScopeGuard controller_change_guard_;
  PlaytimeWindowListener playtime_window_;
  rex::ScopeGuard playtime_window_guard_;
  bool guide_installed_=false;
  rex::ScopeGuard follow_resolution_;
};

REX_TITLE_APP(HeavyWeaponApp)



