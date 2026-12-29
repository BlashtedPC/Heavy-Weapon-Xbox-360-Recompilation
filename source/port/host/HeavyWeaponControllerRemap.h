#pragma once
// Optional per-process, per-connection SDL gamepad action swaps for the game.
// Only transforms the SDK's existing mapping for an explicitly selected GUID.
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include <utility>
#include <span>
#include <rex/settings_registry.h>
namespace heavy_weapon::controller_remap {
class ControllerSettings final:public rex::SettingOwner {
 public:
 ControllerSettings():SettingOwner("heavy_weapon"){}
 REX_SETTING(std::string,controller_mapping_guid,"","Controller hardware GUID selected for the optional local action swap");
 REX_SETTING(std::string,controller_mapping_profile,"standard","Optional SDL controller action swap (restart applies saved choice)");
};
inline ControllerSettings g_controller_settings;
inline constexpr std::array<std::string_view,5> kProfiles{"standard","swap_sticks","swap_xy","swap_bumpers","swap_triggers"};
inline std::string NormalizeGuid(std::string_view text) {
 if(text.size()!=32)return {};
 std::string out; bool nonzero=false;
 for(unsigned char c:text){if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return {}; c=static_cast<unsigned char>(std::tolower(c));out+=static_cast<char>(c);nonzero|=c!='0';}
 return nonzero?out:std::string{};
}
inline std::string Guid(SDL_JoystickID id) {
 char buf[33]{};SDL_GUIDToString(SDL_GetJoystickGUIDForID(id),buf,sizeof(buf));return NormalizeGuid(buf);
}
inline bool KnownProfile(std::string_view p){return std::find(kProfiles.begin(),kProfiles.end(),p)!=kProfiles.end();}
inline std::vector<std::string> Split(std::string_view text){
 std::vector<std::string> out;
 while(true){auto comma=text.find(',');out.emplace_back(text.substr(0,comma));if(comma==std::string_view::npos)break;text.remove_prefix(comma+1);}return out;
}
inline bool Axis(std::string_view v){
 if(v.starts_with('+')||v.starts_with('-'))v.remove_prefix(1);
 if(!v.starts_with('a'))return false;v.remove_prefix(1);if(v.ends_with('~'))v.remove_suffix(1);
 return !v.empty()&&v.size()<=3&&std::all_of(v.begin(),v.end(),[](char c){return c>='0'&&c<='9';});
}
inline bool Button(std::string_view v){
 if(!v.starts_with('b'))return false;v.remove_prefix(1);return !v.empty()&&v.size()<=3&&std::all_of(v.begin(),v.end(),[](char c){return c>='0'&&c<='9';});
}
inline std::optional<std::string> Compose(std::string_view raw,std::string_view selected,std::string_view profile){
 if(profile=="standard"||!KnownProfile(profile)||NormalizeGuid(selected).empty()||raw.size()>4096)return std::nullopt;
 if(std::any_of(raw.begin(),raw.end(),[](unsigned char c){return c<32||c==127;}))return std::nullopt;
 auto fields=Split(raw);if(fields.size()<4||NormalizeGuid(fields[0])!=NormalizeGuid(selected)||fields[1].empty())return std::nullopt;
 auto find=[&](std::string_view name)->std::optional<std::size_t>{
   std::optional<std::size_t> found;
   for(std::size_t i=2;i<fields.size();++i){auto colon=fields[i].find(':');if(colon==std::string::npos)continue;
    // SDL output half-axes cannot safely be swapped as whole axes.
    auto field=std::string_view(fields[i]).substr(0,colon);if(field.starts_with('+')||field.starts_with('-')){field.remove_prefix(1);if(field==name)return std::nullopt;}
    if(field==name){if(found)return std::nullopt;found=i;}}
   return found;
 };
 auto swap=[&](std::string_view a,std::string_view b,bool axes_only,bool buttons_only){
   auto i=find(a),j=find(b);if(!i||!j)return false;
   auto va=fields[*i].substr(a.size()+1),vb=fields[*j].substr(b.size()+1);if(va==vb)return false;
   auto valid=[&](std::string_view x){return axes_only?Axis(x):buttons_only?Button(x):(Axis(x)||Button(x));};
   if(!valid(va)||!valid(vb))return false;
   fields[*i]=std::string(a)+':'+vb;fields[*j]=std::string(b)+':'+va;return true;
 };
 bool ok=false;
 if(profile=="swap_sticks")ok=swap("leftx","rightx",true,false)&&swap("lefty","righty",true,false);
 else if(profile=="swap_xy")ok=swap("x","y",false,true);
 else if(profile=="swap_bumpers")ok=swap("leftshoulder","rightshoulder",false,true);
 else if(profile=="swap_triggers")ok=swap("lefttrigger","righttrigger",false,false);
 if(!ok)return std::nullopt;
 std::string output;for(std::size_t i=0;i<fields.size();++i){if(i)output+=',';output+=fields[i];}return output;
}
inline std::string ReadMapping(SDL_JoystickID id){char* text=SDL_GetGamepadMappingForID(id);if(!text)return {};std::string out(text);SDL_free(text);return out;}
// One selected controller model, only when it names exactly one connected
// instance. Ambiguous or unsupported devices remain stock. No global hint/db.
class ControllerMapping final {
 public:
 ControllerMapping(std::string_view guid,std::string_view profile):guid_(NormalizeGuid(guid)),profile_(profile){}
 ~ControllerMapping(){Restore();}
 ControllerMapping(const ControllerMapping&)=delete;ControllerMapping& operator=(const ControllerMapping&)=delete;
 bool Configured()const noexcept{return !guid_.empty()&&KnownProfile(profile_)&&profile_!="standard";}
 void Restore() noexcept {
  if(active_){if(SDL_WasInit(SDL_INIT_GAMEPAD)&&SDL_IsGamepad(active_)){if(!SDL_SetGamepadMapping(active_,original_.c_str()))(void)SDL_SetGamepadMapping(active_,nullptr);}active_=0;original_.clear();}
 }
 bool ApplyExplicit(std::span<const SDL_JoystickID> devices){
  if(!Configured()||!SDL_WasInit(SDL_INIT_GAMEPAD)){Restore();return false;}
  SDL_JoystickID match=0;
  for(auto id:devices)if(id&&SDL_IsGamepad(id)&&Guid(id)==guid_){if(match){Restore();return false;}match=id;}
  if(match==active_&&match)return true;
  Restore();if(!match)return false;
  auto original=ReadMapping(match);auto updated=Compose(original,guid_,profile_);if(!updated)return false;
  if(!SDL_SetGamepadMapping(match,updated->c_str()))return false;
  // SDL owns parsing. Preserve original exact stock mapping for rollback.
  active_=match;original_=std::move(original);return true;
 }
 bool ApplyConnected(){
  if(!Configured()||!SDL_WasInit(SDL_INIT_GAMEPAD)){Restore();return false;}
  int count=0;auto* ids=SDL_GetGamepads(&count);if(!ids||count<0||count>64){SDL_free(ids);Restore();return false;}
  bool result=ApplyExplicit({ids,static_cast<std::size_t>(count)});SDL_free(ids);return result;
 }
 private:
 std::string guid_,profile_,original_;SDL_JoystickID active_=0;
};
} // namespace


