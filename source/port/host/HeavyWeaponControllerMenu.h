#pragma once
#include "HeavyWeaponControllerRemap.h"
#include <rexglue_guide/guide.h>
#include <rex/app/app.h>
namespace heavy_weapon::controller_remap {
inline void DrawControllerMap(rexglue_guide::Menu& menu) {
 using Tone=rexglue_guide::Menu::Tone;
 auto& settings=g_controller_settings;
 auto save=[&]{return rex::app::SaveSettings().has_value();};
 const auto choice=settings.controller_mapping_profile.Get();
 std::vector<std::string> names{"Standard","Swap left and right sticks","Swap X and Y","Swap bumpers","Swap triggers"};
 int index=0;const auto found=std::find(kProfiles.begin(),kProfiles.end(),choice);if(found!=kProfiles.end())index=static_cast<int>(found-kProfiles.begin());
 menu.Text("Optional per-controller SDL layout. Changes take effect on the next game launch. A/B, Guide, Start, Back and D-pad stay on the normal mapping.",Tone::kDim);
 if(menu.Choice("Controller action swap",&index,names)){
  if(index>=0&&static_cast<std::size_t>(index)<kProfiles.size()&&settings.controller_mapping_profile.SetText(rex::SettingLayer::kRuntime,kProfiles[index])&&save())menu.Text("Saved for next launch.",Tone::kDim);
  else menu.Text("Could not persist controller choice.",Tone::kError);
 }
 auto guid=settings.controller_mapping_guid.Get();
 if(menu.TextField("Selected controller GUID",&guid,32)){
  const auto normalized=NormalizeGuid(guid);
  if(!guid.empty()&&normalized.empty())menu.Text("Invalid 32-digit controller GUID; stock layout unchanged.",Tone::kError);
  else if(settings.controller_mapping_guid.SetText(rex::SettingLayer::kRuntime,normalized)&&save())menu.Text("Saved for next launch.",Tone::kDim);
  else menu.Text("Could not persist controller choice.",Tone::kError);
 }
 if(!SDL_WasInit(SDL_INIT_GAMEPAD)){menu.Text("No SDL controller active.",Tone::kDim);return;}
 int n=0;SDL_JoystickID* ids=SDL_GetGamepads(&n);
 if(ids&&n>0&&n<=64){
  std::vector<std::string> all;for(int i=0;i<n;++i)all.push_back(Guid(ids[i]));
  for(int i=0;i<n;++i){
   const auto& id=all[static_cast<std::size_t>(i)];if(id.empty())continue;
   const auto* raw=SDL_GetGamepadNameForID(ids[i]);std::string name=raw?raw:"SDL controller";
   if(name.size()>80)name.resize(80);for(char& c:name)if(static_cast<unsigned char>(c)<32)c=' ';
   const bool ambiguous=std::count(all.begin(),all.end(),id)!=1;
   if(menu.Button(("Use "+name+"###hw-controller-"+std::to_string(ids[i])),rexglue_guide::Menu::Look{.sub=ambiguous?"Identical GUID on multiple devices; cannot select safely.":(id==guid?"Selected for next launch":id),.disabled=ambiguous})){
    if(settings.controller_mapping_guid.SetText(rex::SettingLayer::kRuntime,id)&&save())menu.Text("Saved for next launch.",Tone::kDim);
    else menu.Text("Could not persist controller choice.",Tone::kError);
   }
  }
 } else menu.Text("No uniquely selectable controller available.",Tone::kDim);
 SDL_free(ids);
 menu.Text("An ambiguous, disconnected, unsupported or non-SDL controller remains on the stock layout.",Tone::kDim);
}
}
