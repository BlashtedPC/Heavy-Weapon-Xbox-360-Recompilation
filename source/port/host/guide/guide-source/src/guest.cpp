#include "guest.h"

#include <map>
#include <string>
#include <string_view>

#include <rex/kernel/export.h>

namespace rexglue_guide::guest {
namespace {

using rex::kernel::ExportModule;

struct ExportLocation {
  ExportModule module;
  uint16_t ordinal;
};

std::string_view ImportName(std::string_view name) {
  constexpr std::string_view prefix = "__imp__";
  if (name.starts_with(prefix)) name.remove_prefix(prefix.size());
  return name;
}

}  // namespace

Func Original(const char* name) {
  if (!name) return nullptr;
  static const auto locations = [] {
    std::map<std::string, ExportLocation, std::less<>> exports;
    for (auto module : {ExportModule::kXAM, ExportModule::kXboxkrnl}) {
      for (const auto& entry : rex::kernel::GetExports(module)) {
        if (entry.type != rex::kernel::ExportType::kFunction) continue;
        exports.try_emplace(std::string(ImportName(entry.name)), ExportLocation{module, entry.ordinal});
      }
    }
    return exports;
  }();
  const auto location = locations.find(ImportName(name));
  if (location == locations.end()) return nullptr;
  const auto* entry = rex::kernel::FindByOrdinal(location->second.module, location->second.ordinal);
  return entry && entry->type == rex::kernel::ExportType::kFunction ? entry->fn : nullptr;
}

}  // namespace rexglue_guide::guest
