#pragma once
#include "HeavyWeaponControls.h"
#include "hw_key_layout.h"
#include <rexglue_guide/guide.h>
namespace heavy_weapon::controls {
inline void DrawControls(rexglue_guide::Menu& menu,std::string& status) {
 using Tone=rexglue_guide::Menu::Tone;
 auto* input=REX_INPUT();if(!input){menu.Text("Input settings unavailable.",Tone::kError);return;}
 auto& settings=REX_SETTINGS();auto& config=input->GetSettings();auto& bindings=input->GetKeyBindings();
 auto save=[&]{auto saved=rex::app::SaveSettings();status=saved?"Saved.":"Applied for this session; saving failed.";};
 bool enabled=config.mnk_mode.Get();
 if(menu.Toggle("Keyboard and mouse as controller",&enabled)){
  if(config.mnk_mode.SetText(rex::SettingLayer::kRuntime,enabled?"true":"false"))save();else status="SDK refused this setting.";
 }
 bool mouse=config.mnk_mouse.Get();
 if(menu.Toggle("Relative mouse as right stick",&mouse)){
  if(config.mnk_mouse.SetText(rex::SettingLayer::kRuntime,mouse?"true":"false"))save();else status="SDK refused this setting.";
 }
 menu.Text("WASD moves; arrows aim by default. Relative mouse mode captures the pointer; it is not absolute cursor aiming.",Tone::kDim);
 menu.Text("Mouse buttons send their assigned gamepad actions, not native menu hit tests. Physical controllers keep their normal gamepad mapping.",Tone::kDim);
 menu.Text("Enter one or two SDK key names (for example Return,LMB); leave blank to clear. The Guide shortcut is reserved.",Tone::kDim);
 const auto reserved=ReservedGuideKey(settings);
 for(const auto& item:kBindings) {
  const auto row=bindings.FindBySetting(item.key);if(!row)continue;
  auto text=keys::ToLayout(Format(bindings.GetSources(*row)));
  if(menu.TextField(item.label,&text,96)){
   status=ApplyBinding(settings,bindings,item,keys::FromLayout(text),reserved);if(status.empty())save();
  }
 }
 if(!status.empty())menu.Text(status,status=="Saved."?Tone::kDim:Tone::kError);
}
} // namespace heavy_weapon::controls

