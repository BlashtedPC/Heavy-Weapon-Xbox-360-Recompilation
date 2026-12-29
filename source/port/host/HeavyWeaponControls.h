#pragma once
// Heavy Weapon fictional game input settings. Uses the SDK's existing keyboard
// and mouse pad; never emulates or writes the physical controller's state.
#include <rex/hid/input_system.h>
#include <rex/settings_registry.h>
#include <rex/app/app.h>
#include <array>
#include <string>
#include <string_view>
#include <vector>
#include <algorithm>

namespace heavy_weapon::controls {
struct Binding {std::string_view key,label,defaults;};
inline constexpr std::array<Binding,24> kBindings{{
 {"hid.keybind_lstick_left","Move left (left stick)","A"},
 {"hid.keybind_lstick_right","Move right (left stick)","D"},
 {"hid.keybind_lstick_up","Left stick up","W"},
 {"hid.keybind_lstick_down","Left stick down","S"},
 {"hid.keybind_rstick_up","Aim up (right stick)","Up"},
 {"hid.keybind_rstick_down","Aim down (right stick)","Down"},
 {"hid.keybind_rstick_left","Aim left (right stick)","Left"},
 {"hid.keybind_rstick_right","Aim right (right stick)","Right"},
 {"hid.keybind_a","Accept (A button)","Return"},
 {"hid.keybind_b","Back (B button)","Escape"},
 {"hid.keybind_x","X button","L"},{"hid.keybind_y","Y button","V"},
 {"hid.keybind_start","Start / Pause","P"},{"hid.keybind_back","Back / Select","Z,Tab"},
 {"hid.keybind_left_shoulder","Left bumper","1"},{"hid.keybind_right_shoulder","Right bumper","3"},
 {"hid.keybind_left_trigger","Left trigger","Q,I"},{"hid.keybind_right_trigger","Right trigger","E,O"},
 {"hid.keybind_lstick_press","Left stick press","F"},{"hid.keybind_rstick_press","Right stick press","K"},
 {"hid.keybind_dpad_up","D-pad up","Shift+Up"},{"hid.keybind_dpad_down","D-pad down","Shift+Down"},
 {"hid.keybind_dpad_left","D-pad left","Shift+Left"},{"hid.keybind_dpad_right","D-pad right","Shift+Right"},
}};
inline std::string_view Trim(std::string_view v) {
 while(!v.empty()&&(v.front()==' '||v.front()=='\t'))v.remove_prefix(1);
 while(!v.empty()&&(v.back()==' '||v.back()=='\t'))v.remove_suffix(1);
 return v;
}
struct Parsed {std::vector<rex::InputSource> sources;std::string error;};
inline Parsed Parse(std::string_view text,std::string_view reserved="Backtick") {
 Parsed result;
 if(text.size()>96||std::any_of(text.begin(),text.end(),[](unsigned char c){return c<32||c>126;})){
  result.error="Use at most 96 printable characters.";return result;
 }
 text=Trim(text);if(text.empty())return result;
 const auto guide=rex::ParseInputSource(reserved);
 while(true) {
  const auto comma=text.find(',');const auto item=Trim(text.substr(0,comma));
  if(item.empty()||result.sources.size()>=2){result.error="Enter one or two inputs separated by a comma.";break;}
  const auto input=rex::ParseInputSource(item);
  if(!input||input->type!=rex::InputSourceType::kKey||input->code==0){result.error="Use keyboard keys or mouse buttons, not pad or wheel inputs.";break;}
  if(rex::InputSourceToString(*input).empty()){result.error="The SDK cannot name that input.";break;}
  if(guide&&input->code==guide->code){result.error="That key is reserved for the RexLiveless Guide.";break;}
  if(std::any_of(result.sources.begin(),result.sources.end(),[&](const auto& old){return rex::IsSameInput(old,*input);})){result.error="That input is already in this row.";break;}
  result.sources.push_back(*input);
  if(comma==std::string_view::npos)break;
  text.remove_prefix(comma+1);
 }
 if(!result.error.empty())result.sources.clear();
 return result;
}
inline std::string Format(const std::vector<rex::InputSource>& sources) {
 std::string out;
 for(const auto& item:sources){if(!out.empty())out+=',';out+=rex::InputSourceToString(item);}
 return out;
}
inline rex::Result<void> ApplyDefaults(rex::ISettingsRegistry& settings) {
 // Title layer only. File/command-line/runtime choices have precedence.
 REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle,"hid.mnk_mode","true"));
 for(const auto& item:kBindings)REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle,item.key,item.defaults));
 return rex::Ok();
}
inline std::string ReservedGuideKey(rex::ISettingsRegistry& settings) {
 const auto setting=settings.Find("rexliveless.guide_key");
 return setting?(*setting)->GetText():"Backtick";
}
inline std::string ApplyBinding(rex::ISettingsRegistry& settings,rex::hid::IBindingSet& bindings,const Binding& item,std::string_view requested,std::string_view reserved) {
 const auto row=bindings.FindBySetting(item.key);
 if(!row)return "This SDK binding is unavailable.";
 const auto parsed=Parse(requested,reserved);
 if(!parsed.error.empty())return parsed.error;
 for(const auto& source:parsed.sources)
  if(!bindings.FindConflicts(*row,source).empty())return "That input is assigned to another game action. Clear that row first.";
 const auto canonical=Format(parsed.sources);
 // Explicit runtime layer makes the edit persist even during an SDK app lifecycle callback.
 if(!settings.SetText(rex::SettingLayer::kRuntime,item.key,canonical)||Format(bindings.GetSources(*row))!=canonical)return "The SDK did not accept that binding.";
 return {};
}
} // namespace heavy_weapon::controls

