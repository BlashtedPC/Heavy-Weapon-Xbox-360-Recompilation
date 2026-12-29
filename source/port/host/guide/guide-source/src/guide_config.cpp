// System Settings > Config: the game's settings, as the SDK
// settings overlay has them, by category.

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <rex/settings_registry.h>

#include "audio.h"
#include "guide_dialog.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {

// Whether `category` is `parent` or inside it ("gpu.d3d12" is in "gpu").
bool Within(const std::string& category, const std::string& parent) {
  if (parent.empty()) return true;
  return category == parent ||
         (category.size() > parent.size() && category.compare(0, parent.size(), parent) == 0 &&
          category[parent.size()] == '.');
}

std::string LastPart(const std::string& path) {
  const size_t separator = path.rfind('.');
  return separator == std::string::npos ? path : path.substr(separator + 1);
}

bool IsNumber(rex::SettingType type) {
  using enum rex::SettingType;
  return type == kI32 || type == kI64 || type == kU32 || type == kU64 || type == kF64;
}

double ReadNumber(std::string_view text, double fallback) {
  double value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value)
             ? value
             : fallback;
}

// A value as shown on its row.
std::string Shown(rex::SettingType type, const std::string& value) {
  if (type == rex::SettingType::kBool) return value == "true" ? "On" : "Off";
  if ((type == rex::SettingType::kString || type == rex::SettingType::kPath) && value.empty())
    return "None";
  return value;
}

}  // namespace

// The settings in `page.arg`'s category: its subcategories first, then its
// own settings, then Reset.
void GuideDialog::ConfigRows(std::vector<Row>& rows, Page& page) {
  const std::string& here = page.arg;
  std::map<std::string, int> subcategories;  // path below `here` -> settings in it
  std::vector<const rex::SettingBase*> settings;
  for (const auto* f : rex::GetSettingsRegistry().Enumerate()) {
    if (!config_.show_setting || !config_.show_setting(f->GetName())) continue;
    const auto& category = f->GetOwner().GetScope();
    if (!Within(category, here)) continue;
    if (category == here) {
      settings.push_back(f);
    } else {
      const size_t from = here.empty() ? 0 : here.size() + 1;
      const size_t separator = category.find('.', from);
      ++subcategories[category.substr(0, separator)];
    }
  }

  for (const auto& [path, count] : subcategories) {
    rows.push_back({.label = LastPart(path),
                    .detail = std::to_string(count) + (count == 1 ? " setting" : " settings"),
                    .activate = [this, path] { Push({PageKind::kConfig, LastPart(path), path}); }});
  }

  std::vector<std::string> reset_names;
  std::sort(settings.begin(), settings.end(), [](const auto* a, const auto* b) {
    return a->GetName() < b->GetName();
  });
  for (const auto* f : settings) {
    const auto name = f->GetName();
    const auto value = f->GetText();
    const auto type = f->GetType();
    const auto& c = f->GetConstraints();
    Row row{.label = f->GetHelp().empty() ? name : f->GetHelp(), .detail = Shown(type, value)};
    row.sub = name;
    if (c.mode == rex::SettingMode::kRequiresRestart) row.sub += "  -  applies after a restart";
    if (f->IsFrozen() || c.mode == rex::SettingMode::kInitOnly || c.key_chord) {
      row.sub += "  -  read only here";
      row.disabled = true;
      rows.push_back(std::move(row));
      continue;
    }
    reset_names.push_back(name);
    if (type == rex::SettingType::kBool) {
      row.activate = [this, name, value] { ChangeSetting(name, value == "true" ? "false" : "true"); };
    } else if (!c.allowed.empty()) {
      // Each press takes the next one.
      row.activate = [this, name, value, allowed = c.allowed] {
        auto it = std::find(allowed.begin(), allowed.end(), value);
        ChangeSetting(name, it == allowed.end() || ++it == allowed.end() ? allowed.front() : *it);
      };
    } else if (IsNumber(type) && c.min && c.max && *c.max > *c.min) {
      const double lo = *c.min, hi = *c.max;
      const bool whole = type != rex::SettingType::kF64;
      row.slider = float(std::clamp((ReadNumber(value, lo) - lo) / (hi - lo), 0.0, 1.0));
      row.slider_step = whole && hi - lo <= 50.0 ? float(1.0 / (hi - lo)) : 0.02f;
      row.set_slider = [this, name, lo, hi, whole](float t) {
        const double v = lo + (hi - lo) * std::clamp(double(t), 0.0, 1.0);
        ChangeSetting(name, whole ? std::format("{:.0f}", std::round(v)) : std::format("{:.3f}", v), false);
      };
    } else {
      // Anything else is typed in.
      row.activate = [this, name, value, label = row.label] {
        OpenKeyboard({label, name, value, false, 256, [this, name](std::optional<std::string> text) {
                        if (text) ChangeSetting(name, *text);
                      }});
      };
    }
    rows.push_back(std::move(row));
  }

  if (!reset_names.empty()) {
    rows.push_back({.label = "Reset to Defaults", .activate = [this, names = std::move(reset_names)] {
                      ShowMessage({"Reset to Defaults", "Put every setting on this page back to its default?",
                                   {"Reset", "Cancel"}, 0, [this, names](int i) {
                                     if (i != 0) return;
                                     bool changed = false;
                                     for (const auto& name : names) {
                                       if (rex::GetSettingsRegistry().Reset(name)) changed = true;
                                     }
                                     if (changed) SaveSettings();
                                   }});
                    }});
  }
  if (rows.empty()) rows.push_back({.label = "No settings here", .disabled = true});
}

void GuideDialog::ChangeSetting(const std::string& name, const std::string& value, bool notify) {
  auto& settings = rex::GetSettingsRegistry();
  if (!settings.SetText(name, value)) {
    if (notify) ShowMessage({"Config", "That value isn't allowed for " + name + ".", {"OK"}});
    return;
  }
  SaveSettings();
  const auto setting = settings.Find(name);
  if (notify && setting && (*setting)->IsRestartPending()) {
    const auto& help = (*setting)->GetHelp();
    ShowToast({.glyph = Glyph::kInfo, .line1 = "Restart to apply", .line2 = help.empty() ? name : help});
  }
}

void GuideDialog::SaveSettings() {
  settings_dirty_ = true;
  settings_changed_at_ = time_;
}

// Once changes settle (a slider is let go), and at shutdown. Without the app's
// config file (Config::config_file) they last until the game is closed.
void GuideDialog::FlushSettings(bool now) {
  if (!settings_dirty_ || (!now && (time_ - settings_changed_at_ < 0.5f || list_.dragging_slider >= 0))) return;
  if (config_.save_settings) {
    config_.save_settings();
  } else if (!config_.config_file.empty()) {
    if (!rex::GetSettingsRegistry().Save(config_.config_file)) {
      settings_changed_at_ = time_;
      return;
    }
  }
  settings_dirty_ = false;
}

}  // namespace rexglue_guide
