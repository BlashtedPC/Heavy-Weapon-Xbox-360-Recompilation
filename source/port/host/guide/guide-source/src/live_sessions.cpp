// Xbox LIVE sessions and invites, backed by RexLiveless.
//
// Titles create, search and join sessions through XGI messages (app 0xFB)
// sent with XMsgStartIORequest. A host's XSESSION_INFO (session id, its
// XNADDR, key) and the contexts/properties the title advertises go to the
// server; searches come back from it. Peers then talk directly, the same way
// as over System Link (net.cpp).

#include "uno_name_filter.h"
#include "live_sessions.h"
#include "validated_invite_info.h"
#include "uno_online_version.h"
#include "uno_online_wire.h"
#include "hw_recent_players.h"
#include "hw_version_gate.h"
#include <ctime>

#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>
#include "uno_cross_game.h"
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/thread_registry.h>
#include <rex/kernel/object/notification_broadcaster.h>
#include <rex/kernel/heap.h>
#include <rex/logging/log_category.h>
#include <rexglue_guide/guide.h>

#include "guest.h"
#include "http.h"
#include "live.h"
#include "live_stats.h"
#include "net.h"

using namespace rexglue_guide::guest;
using json = nlohmann::json;

namespace rexglue_guide {
namespace sessions {
namespace {

constexpr uint32_t kSuccess = 0;
constexpr uint32_t kIoPending = 997;
constexpr uint32_t kInsufficientBuffer = 122;
constexpr uint32_t kSearchHeaderSize = 8;
constexpr uint32_t kSearchResultSize = 0x5C;
constexpr uint32_t kUnoTitleId = 0x584107F3;
constexpr uint32_t kUnoThemeProperty = 0x20000010;
// An extra binary session property, consumed by the recomp before exposing
// the session to the guest. The original native theme property stays intact.
constexpr uint32_t kUnoDeckFingerprintProperty = 0x6000F7F3;
constexpr uint32_t kDeckUnavailable = 50;  // ERROR_NOT_SUPPORTED

struct UnoDeck {
  uint64_t id = 0;
  std::string fingerprint;

  bool operator==(const UnoDeck&) const = default;
};
std::mutex g_uno_deck_mutex;
std::map<uint64_t, std::string> g_uno_mounted_decks;

UnoDeck MountedUnoDeck(uint64_t id) {
  std::lock_guard lock(g_uno_deck_mutex);
  const auto it = g_uno_mounted_decks.find(id);
  return it == g_uno_mounted_decks.end() ? UnoDeck{} : UnoDeck{id, it->second};
}

// A context or property the title set with XUserSetContext/PropertyEx.
struct Attr {
  bool context = false;
  uint8_t type = 0;      // XUSER_DATA type (property id >> 28)
  uint8_t value[8] = {};  // big-endian union value as the title gave it
  std::vector<uint8_t> data;  // wide string / binary payload
};

struct Session {
  bool host = false;
  uint8_t info[60] = {};  // XSESSION_INFO: XNKID, host XNADDR, XNKEY
  uint32_t flags = 0;
  uint32_t slots_public = 0, slots_private = 0;
  int filled_public = 0, filled_private = 0;
  std::map<uint64_t, bool> uno_members;  // XUID -> private slot
  std::optional<UnoDeck> uno_joined_deck;
  bool match_started = false;
  bool match_ended = false;
  bool launcher_win_recorded = false;
  bool season_result_recorded = false;
  bool uno_summary_seen = false;
  std::optional<bool> uno_outcome;
  uint64_t uno_player = 0;
};

std::mutex g_mutex;
std::function<bool(uint64_t, std::optional<bool>)> g_uno_match_result;
std::optional<uint32_t> g_active_uno_match;

void TryRecordUnoSeason(Session& s) {
  if (s.uno_summary_seen && !s.season_result_recorded && g_uno_match_result && s.uno_player) {
    s.season_result_recorded = g_uno_match_result(s.uno_player, s.uno_outcome);
  }
}
std::map<uint32_t, Attr> g_attrs;
std::map<uint32_t, Session> g_sessions;  // by session handle
std::string g_hosted_id;                 // hex XNKID of the session we host
std::map<std::string, std::vector<uint8_t>> g_qos;  // XNetQosListen data by hex XNKID

struct Invite {
  bool pending = false;
  uint64_t inviter = 0;
  uint8_t info[60] = {};
};
Invite g_invite;

std::string Hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789ABCDEF";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += d[p[i] >> 4];
    s += d[p[i] & 15];
  }
  return s;
}

std::vector<uint8_t> Unhex(const std::string& s) {
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(uint8_t(std::stoul(s.substr(i, 2), nullptr, 16)));
  return out;
}

std::string TitleId() {
  char t[9];
  std::snprintf(t, sizeof(t), "%08X", REX_RUNTIME()->GetTitleID());
  return t;
}

http::Response Api(const LiveSnapshot& s, const std::string& method, const std::string& path,
                   const json& body = nullptr) {
  if (!s.signed_in || s.token.empty()) return {};
  http::Endpoint endpoint{s.server_host, s.server_port, s.server_tls};
  return http::Request(endpoint, method, path, body.is_null() ? "" : body.dump(), s.token, "application/json", 5000);
}

http::Response Api(const std::string& method, const std::string& path, const json& body = nullptr) {
  return Api(live::Snapshot(), method, path, body);
}


// Heavy Weapon uses its own update and compatibility flow; the UNO release API and
// card-game online rule prompt are not part of this title.

bool CompatibleUnoRules(const json& session) {
  const auto info = session.find("info");
  if (info == session.end() || !info->is_string()) return false;
  const auto& text = info->get_ref<const std::string&>();
  if (text.size() != 120 || text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
    return false;
  const auto bytes = Unhex(text);
  net::XnAddr host;
  host.Read(bytes.data() + 8);
  return uno_online_wire::IsOnlineKid(bytes[0]) && host.Xuid() &&
         uno_online_wire::HasCurrentRules(host.online);
}

// Missing native metadata is treated as a legacy standard lobby. Malformed
// or duplicate deck metadata never qualifies as standard.
std::optional<UnoDeck> CompatibleUnoDeck(const json& session, bool is_uno) {
  if (!is_uno) return UnoDeck{};
  if (!session.is_object() || !CompatibleUnoRules(session)) return std::nullopt;
  std::optional<uint64_t> deck;
  std::optional<std::string> fingerprint;
  const auto properties = session.value("properties", json::array());
  if (!properties.is_array()) return std::nullopt;
  for (const auto& property : properties) {
    if (!property.is_object() || !property.contains("id") ||
        !property["id"].is_number_unsigned()) return std::nullopt;
    const auto id = property["id"].get<uint64_t>();
    if (id == kUnoThemeProperty) {
      if (!property.contains("value") || !property["value"].is_string()) return std::nullopt;
      const auto& value = property["value"].get_ref<const std::string&>();
      if (deck || value.size() != 16 ||
          value.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return std::nullopt;
      const auto bytes = Unhex(value);
      deck = Load64(bytes.data());
    } else if (id == kUnoDeckFingerprintProperty) {
      if (!property.contains("data") || !property["data"].is_string()) return std::nullopt;
      const auto& value = property["data"].get_ref<const std::string&>();
      if (fingerprint || value.size() != 32 ||
          value.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return std::nullopt;
      fingerprint = value;
      std::transform(fingerprint->begin(), fingerprint->end(), fingerprint->begin(),
                     [](char c) { return c >= 'A' && c <= 'F' ? char(c + ('a' - 'A')) : c; });
    }
  }
  if (!deck.value_or(0)) return fingerprint ? std::nullopt : std::optional(UnoDeck{});
  if (!fingerprint || (*deck >> 32) != kUnoTitleId) return std::nullopt;
  // TU5 can request the official deck from the host if the guest has no
  // local copy. Match the known deck ID and pack fingerprint before allowing
  // that path without the unofficial-deck opt-in.
  if (!sessions::OfficialUnoDeckName(*deck, *fingerprint).empty()) return UnoDeck{*deck, *fingerprint};

  if (MountedUnoDeck(*deck).fingerprint != *fingerprint) {
    return std::nullopt;
  }
  return UnoDeck{*deck, *fingerprint};
}

std::optional<UnoDeck> FetchCompatibleUnoDeck(const uint8_t* info) {
  const auto r = Api("GET", "/api/sessions/" + Hex(info, 8));
  if (r.status == 200) {
    try {
      return CompatibleUnoDeck(json::parse(r.body).at("session"), true);
    } catch (const std::exception&) {
    }
  }
  return std::nullopt;
}

uint32_t RejectUnoDeck() {
  rexglue_guide::ShowMenu("uno_online_deck_error", true);
  return kDeckUnavailable;
}

json AttrsJson(bool contexts) {
  json list = json::array();
  for (const auto& [id, a] : g_attrs) {
    if (a.context != contexts) continue;
    if (contexts) {
      list.push_back({{"id", id}, {"value", Load32(a.value)}});
    } else {
      list.push_back({{"id", id}, {"type", a.type}, {"value", Hex(a.value, 8)}, {"data", Hex(a.data.data(), a.data.size())}});
    }
  }
  return list;
}

// Registers (or refreshes) the hosted session with the server. Call with
// g_mutex held.
// Lobbies this device published and has not deleted yet, one "xuid id" per line. The server never expires a lobby and
// does not show an account its own, so one left behind by a crash can only be found again here.
std::mutex g_lobby_file_mutex;
std::filesystem::path g_lobby_file;

std::set<std::pair<std::string, std::string>> ReadLobbyFile() {
  std::set<std::pair<std::string, std::string>> lobbies;
  std::ifstream in(g_lobby_file);
  for (std::string xuid, id; in >> xuid >> id;)
    if (id.size() == 16 && id.find_first_not_of("0123456789ABCDEFabcdef") == std::string::npos) lobbies.emplace(xuid, id);
  return lobbies;
}

void NoteLobby(uint64_t xuid, const std::string& id, bool listed) {
  std::lock_guard lock(g_lobby_file_mutex);
  if (g_lobby_file.empty()) return;
  auto lobbies = ReadLobbyFile();
  const std::pair entry{std::to_string(xuid), id};
  if (listed ? !lobbies.insert(entry).second : !lobbies.erase(entry)) return;
  std::ofstream out(g_lobby_file, std::ios::trunc);
  for (const auto& [owner, lobby] : lobbies) out << owner << ' ' << lobby << '\n';
}

void DeleteLobby(const LiveSnapshot& account, const std::string& id) {
  const auto gone = Api(account, "DELETE", "/api/sessions/" + id);
  if (gone.status == 200 || gone.status == 204 || gone.status == 404) NoteLobby(account.me.xuid, id, false);
  REXSYS_INFO("RexLiveless: removed lobby {} ({})", id, gone.status);
}

// Deletes this account's remembered lobbies other than the one it hosts now.
void DeleteOldLobbies(const std::string& hosting) {
  const auto account = live::Snapshot();
  if (!account.signed_in || account.token.empty()) return;
  std::set<std::pair<std::string, std::string>> lobbies;
  {
    std::lock_guard lock(g_lobby_file_mutex);
    lobbies = ReadLobbyFile();
  }
  for (const auto& [owner, id] : lobbies)
    if (id != hosting && owner == std::to_string(account.me.xuid)) DeleteLobby(account, id);
}

void PublishLocked(const Session& s) {
  // UNO has a single advertised lobby per host. Do not revive a superseded
  // local lobby when the guest later modifies or leaves its old handle.
  if (REX_RUNTIME()->GetTitleID() == kUnoTitleId &&
      s.host && g_hosted_id != Hex(s.info, 8)) return;
  json body = {{"id", Hex(s.info, 8)},
               {"title_id", TitleId()},
               {"info", Hex(s.info, 60)},
               {"flags", s.flags},
               {"slots_public", s.slots_public},
               {"slots_private", s.slots_private},
               {"filled_public", s.filled_public},
               {"filled_private", s.filled_private},
               {"properties", AttrsJson(false)},
               {"contexts", AttrsJson(true)}};
  if (REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
    const auto it = g_attrs.find(kUnoThemeProperty);
    if (it != g_attrs.end()) {
      const auto deck = MountedUnoDeck(Load64(it->second.value));
      if (deck.id && Load64(it->second.value) == deck.id) {
        // Binary payload containing the 128-bit pack fingerprint.
        body["properties"].push_back({{"id", kUnoDeckFingerprintProperty}, {"type", 6},
                                       {"value", "0000000000000000"}, {"data", deck.fingerprint}});
      }
    }
  }
  if (REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
    REXSYS_INFO("UNO slots {}: public {}/{} private {}/{}",
                 Hex(s.info, 8), s.filled_public, s.slots_public,
                 s.filled_private, s.slots_private);
  }
  const auto r = Api("POST", "/api/sessions", body);
  if (r.status != 200) REXSYS_WARN("RexLiveless: couldn't publish session ({} {})", r.status, r.error);
  else if (s.host) NoteLobby(live::Snapshot().me.xuid, Hex(s.info, 8), true);
}

void Complete(PPCContext& ctx, uint32_t overlapped, uint32_t result) {
  if (overlapped) {
    auto* dispatcher = REX_INTERFACE(rex::kernel::IOverlappedDispatcher);
    if(!dispatcher) return Return(ctx, result);
    dispatcher->Complete(overlapped, {.result=result});
    return Return(ctx, kIoPending);
  }
  // The title reads GetLastError after a call with no OVERLAPPED. A stale value
  // there makes a successful join look failed.
  if (auto* threads = REX_INTERFACE(rex::kernel::IThreadRegistry))
    threads->GetCallingThread()->SetLastError(result);
  Return(ctx, result);
}

// ----------------------------------------------------------- XGI handlers --

// One lobby per host. A lobby left behind (the game closed or killed while
// hosting) stays listed on the server, so keep only the first one listed (the newest) for each
// host. `hosting` is the lobby this device hosts now, if any; this account's
// other listed lobbies are leftovers, deleted when `remove_leftovers` is set.
json OneLobbyPerHost(const json& sessions, const std::string& hosting, bool remove_leftovers) {
  json kept = json::array();
  if (!sessions.is_array()) return kept;
  const auto account = live::Snapshot();
  std::set<uint64_t> hosts;
  for (const json& entry : sessions) {
    if (!entry.is_object()) continue;
    const auto host = entry.find("host");
    uint64_t xuid = 0;
    if (host != entry.end() && host->is_object()) {
      const auto field = host->find("xuid");
      if (field != host->end() && field->is_string())
        xuid = std::strtoull(field->get_ref<const std::string&>().c_str(), nullptr, 16);
    }
    if (xuid && account.signed_in && xuid == account.me.xuid) {
      const auto raw = entry.find("info");
      if (raw == entry.end() || !raw->is_string()) continue;
      const auto info = Unhex(raw->get_ref<const std::string&>());
      if (info.size() != 60) continue;
      if (const auto id = Hex(info.data(), 8); id != hosting) {
        if (remove_leftovers) {
          const auto gone = Api("DELETE", "/api/sessions/" + id);
          REXSYS_INFO("RexLiveless: removed a leftover lobby {} ({})", id, gone.status);
        }
        continue;
      }
    }
    if (xuid) {
      if (!hosts.insert(xuid).second) continue;
    }
    kept.push_back(entry);
  }
  return kept;
}

uint32_t SessionCreate(const uint8_t* buf) {
  const uint32_t handle = Load32(buf + 0);
  const uint32_t flags = Load32(buf + 4);
  Session s;
  s.flags = flags;
  s.slots_public = Load32(buf + 8);
  s.slots_private = Load32(buf + 0xC);
  uint8_t* info = At(Load32(buf + 0x14));
  uint8_t* nonce = At(Load32(buf + 0x18));
  std::random_device rd;
  std::mt19937_64 rng(rd());
  if (flags & 1) {  // XSESSION_CREATE_HOST
    s.host = true;
    const uint64_t kid = rng(), key0 = rng(), key1 = rng();
    std::memcpy(s.info, &kid, 8);
    s.info[0] = uint8_t((s.info[0] & 0x0F) | 0x80);  // online peer session id
    net::LocalXnAddr().Write(s.info + 8);
    std::memcpy(s.info + 0x2C, &key0, 8);
    std::memcpy(s.info + 0x34, &key1, 8);
    if (info) std::memcpy(info, s.info, 60);
    if (nonce) Store64(nonce, rng());
  } else if (info) {
    std::memcpy(s.info, info, 60);
    if ((s.info[0] & 0xF0) == 0x80 && REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
      s.uno_joined_deck = FetchCompatibleUnoDeck(s.info);
      if (!s.uno_joined_deck) return RejectUnoDeck();
    }
  }
  std::lock_guard lock(g_mutex);
  if (s.host) {
    const auto next_id = Hex(s.info, 8);
    const auto previous_id = g_hosted_id;
    g_hosted_id = next_id;
    PublishLocked(s);
    DeleteOldLobbies(next_id);
    if (!previous_id.empty() && previous_id != next_id) {
      const auto retired = Api("DELETE", "/api/sessions/" + previous_id);
      if (retired.status != 200 && retired.status != 204 && retired.status != 404) {
        REXSYS_WARN("RexLiveless: couldn't remove a replaced lobby ({})", retired.status);
      }
    }
    const auto listed = Api("GET", "/api/sessions?title_id=" + TitleId());
    const json body = json::parse(listed.body, nullptr, false);
    if (listed.status == 200 && body.is_object())
      OneLobbyPerHost(body.value("sessions", json::array()), next_id, true);
  }
  g_sessions[handle] = s;
  REXSYS_INFO("RexLiveless: XSessionCreate {} flags {:08X} session {}", s.host ? "host" : "join", flags, Hex(s.info, 8));
  return kSuccess;
}

uint32_t SessionModify(const uint8_t* buf) {
  std::lock_guard lock(g_mutex);
  auto it = g_sessions.find(Load32(buf));
  if (it == g_sessions.end()) return kSuccess;
  it->second.flags = Load32(buf + 4);
  it->second.slots_public = Load32(buf + 8);
  it->second.slots_private = Load32(buf + 0xC) & 0xFFFF;
  if (it->second.host) PublishLocked(it->second);
  return kSuccess;
}

// XGI session membership carries either online XUIDs or local user indices.
// A seat refresh may report users already present. Count identities, not calls.
const uint8_t* UnoMemberArray(uint32_t address, uint32_t size) {
  if (!address || !size || size - 1 > UINT32_MAX - address) return nullptr;
  auto* memory=REX_GUEST_MEMORY(); if(!memory)return nullptr;
  auto bytes=memory->GetReadOnlySpan(address,size);
  return bytes?reinterpret_cast<const uint8_t*>(bytes->data()):nullptr;
}

bool UpdateUnoMembers(Session& s, const uint8_t* buf, int sign) {
  const uint32_t count = Load32(buf + 4);
  const uint32_t xuids_ptr = Load32(buf + 8), locals_ptr = Load32(buf + 12);
  const uint32_t private_ptr = Load32(buf + 16);
  if (!count || count > 64 || bool(xuids_ptr) == bool(locals_ptr)) return false;
  const auto* xuids = UnoMemberArray(xuids_ptr, count * 8);
  const auto* locals = UnoMemberArray(locals_ptr, count * 4);
  const auto* private_slots = UnoMemberArray(private_ptr, count * 4);
  if ((xuids_ptr && !xuids) || (locals_ptr && !locals) ||
      (sign > 0 && private_ptr && !private_slots)) return false;

  for (uint32_t i = 0; i < count; ++i) {
    uint64_t xuid = 0;
    if (xuids) {
      xuid = Load64(xuids + i * 8);
    } else {
      const auto user = Load32(locals + i * 4);
      if (user >= rexglue_guide::live::kMaxUsers) continue;
      const auto account = live::Snapshot(static_cast<int>(user));
      if (account.signed_in) xuid = account.me.xuid;
    }
    if (!xuid || xuid == UINT64_MAX) continue;
    if (sign < 0) {
      if (const auto member = s.uno_members.find(xuid); member != s.uno_members.end()) {
        if (member->second) --s.filled_private;
        else --s.filled_public;
        s.uno_members.erase(member);
      }

    } else if (!s.uno_members.contains(xuid)) {
      const bool use_private = private_slots && Load32(private_slots + i * 4) &&
                               static_cast<uint32_t>(s.filled_private) < s.slots_private;
      s.uno_members.emplace(xuid, use_private);

      if (use_private) ++s.filled_private;
      else ++s.filled_public;
    }
  }
  return true;
}

uint32_t RequireLatestVersion(std::string* error = nullptr) {
  using heavy_weapon::version_gate::Decision;
  const auto decision = heavy_weapon::version_gate::Check();
  if (decision == Decision::kAllow) return kSuccess;
  const char* text = decision == Decision::kUpdate
      ? "Update Heavy Weapon to the latest version to play online: Guide > Settings > Preferences > Update and Restart, "
        "RecompLauncher or GitHub Releases. Offline play is still available."
      : "Couldn't check for Heavy Weapon updates. Try online again shortly. Offline play is still available.";
  if (error) {
    *error = text;
  } else {
    REXSYS_WARN("{}", text);
    if (decision == Decision::kUpdate) Notify("A newer version of Heavy Weapon is available", "Update and Restart");
    else Notify("Couldn't Check for Updates", "");
  }
  return decision == Decision::kUpdate ? 1150 : 1231;
}

// Remembers who was in a session with this player, for Social > Recent Players.
void RecordRecentPlayers(const uint8_t* buf) {
  const uint32_t count = Load32(buf + 4);
  const uint32_t xuids_ptr = Load32(buf + 8);
  if (!count || count > 64 || !xuids_ptr) return;
  const auto* xuids = UnoMemberArray(xuids_ptr, count * 8);
  const auto account = live::Snapshot();
  if (!xuids || !account.signed_in) return;
  for (uint32_t i = 0; i < count; ++i) {
    const uint64_t peer = Load64(xuids + i * 8);
    std::string tag = sessions::HostGamertag(peer);
    if (tag.empty()) tag = "Player";
    heavy_weapon::recent_players::Store().Observe(account.me.xuid, peer, tag, std::time(nullptr));
  }
}

uint32_t SessionMembers(const uint8_t* buf, int sign) {
  if (sign > 0) RecordRecentPlayers(buf);
  std::lock_guard lock(g_mutex);
  auto it = g_sessions.find(Load32(buf));
  if (it == g_sessions.end()) return kSuccess;
  if (REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
    if (!UpdateUnoMembers(it->second, buf, sign)) {
      REXSYS_WARN("UNO ignored an invalid session membership update");
      return 87;  // ERROR_INVALID_PARAMETER
    }
  } else {
    const int count = int(Load32(buf + 4));
    it->second.filled_public = std::max(0, it->second.filled_public + sign * count);
  }
  if (it->second.host) PublishLocked(it->second);
  return kSuccess;
}

uint32_t SetSessionMatchState(const uint8_t* buf, bool started) {
  std::lock_guard lock(g_mutex);
  const auto it = g_sessions.find(Load32(buf));
  if (it == g_sessions.end()) return kSuccess;
  auto& session = it->second;
  if (started && (!session.match_started || session.match_ended)) {
    if (session.uno_joined_deck) {
      const auto deck = FetchCompatibleUnoDeck(session.info);
      if (deck != session.uno_joined_deck) return RejectUnoDeck();
    }
    session.match_started = true;
    session.match_ended = false;
    session.launcher_win_recorded = false;
    session.season_result_recorded = false;
    session.uno_summary_seen = false;
    session.uno_outcome.reset();
    session.uno_player = 0;
    if (REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
      if ((session.info[0] & 0xF0) == 0x80) {
        const auto profile = live::Snapshot();
        session.uno_player = profile.signed_in ? profile.me.xuid : 0;
        g_active_uno_match = Load32(buf);
      }
      std::array<uint8_t, 8> kid;
      std::copy_n(session.info, kid.size(), kid.begin());

    }
  } else if (!started && session.match_started) {
    session.match_ended = true;
    if (REX_RUNTIME()->GetTitleID() == 0x584107F3) {
      std::array<uint8_t, 8> kid;
      std::copy_n(session.info, kid.size(), kid.begin());

    }
  }
  return kSuccess;
}

uint32_t WriteSessionStats(const uint8_t* buf) {
  // Heavy Weapon posts only its native statistics. It has no UNO season/round
  // contract; title-specific progression requires verified Heavy Weapon results.
  return stats::WriteStats(buf);
}

// XSessionMigrateHost: {session, XSESSION_INFO*, user index}. The host left and
// another player takes over. The new host passes its own user index, gets the
// session info to hand to the others and lists the lobby; the others pass no
// user and the info they were given. The session ID and key stay the same.
uint32_t SessionMigrate(const uint8_t* buf) {
  std::lock_guard lock(g_mutex);
  const auto it = g_sessions.find(Load32(buf));
  uint8_t* info = At(Load32(buf + 4));
  if (it == g_sessions.end() || !info) return kSuccess;
  auto& session = it->second;
  const bool online = (session.info[0] & 0xF0) == 0x80;
  if (Load32(buf + 8) < rexglue_guide::live::kMaxUsers) {
    session.host = true;
    net::LocalXnAddr().Write(session.info + 8);
    std::memcpy(info, session.info, 60);
    if (online) {
      g_hosted_id = Hex(session.info, 8);
      PublishLocked(session);
    }
    REXSYS_INFO("RexLiveless: this device now hosts session {}", Hex(session.info, 8));
  } else {
    if (session.host && g_hosted_id == Hex(session.info, 8)) {
      g_hosted_id.clear();
    }
    session.host = false;
    std::memcpy(session.info, info, 60);
    REXSYS_INFO("RexLiveless: session {} has a new host", Hex(session.info, 8));
  }
  return kSuccess;
}

uint32_t SessionDelete(const uint8_t* buf) {
  std::lock_guard lock(g_mutex);
  auto it = g_sessions.find(Load32(buf));
  if (it == g_sessions.end()) return kSuccess;
  if (it->second.host) {
    DeleteLobby(live::Snapshot(), Hex(it->second.info, 8));
    if (g_hosted_id == Hex(it->second.info, 8)) g_hosted_id.clear();
  }
  if (REX_RUNTIME()->GetTitleID() == 0x584107F3) {
    std::array<uint8_t, 8> kid;
    std::copy_n(it->second.info, kid.size(), kid.begin());

  }
  if (g_active_uno_match == Load32(buf)) g_active_uno_match.reset();
  g_sessions.erase(it);
  return kSuccess;
}

void CaptureContext(const uint8_t* buf) {
  Attr a;
  a.context = true;
  Store32(a.value, Load32(buf + 20));
  std::lock_guard lock(g_mutex);
  g_attrs[Load32(buf + 16)] = a;
}

void CaptureProperty(const uint8_t* buf) {
  const uint32_t id = Load32(buf + 16);
  const uint32_t size = Load32(buf + 20);
  const uint8_t* value = At(Load32(buf + 24));
  Attr a;
  a.type = uint8_t(id >> 28);
  if (value) {
    if (a.type == 4 || a.type == 6) a.data.assign(value, value + std::min<uint32_t>(size, 0x400));
    else std::memcpy(a.value, value, std::min<uint32_t>(size, 8));
  }
  std::lock_guard lock(g_mutex);
  g_attrs[id] = a;
}

// XUserGetContext: this title passes XUSER_CONTEXT* at +0x14.
uint32_t GetContext(const uint8_t* buf) {
  uint8_t* context = At(Load32(buf + 0x14));
  if (!context) return kSuccess;
  std::lock_guard lock(g_mutex);
  auto it = g_attrs.find(Load32(context));
  Store32(context + 4, it != g_attrs.end() && it->second.context ? Load32(it->second.value) : 0);
  return kSuccess;
}

// Guest memory for search results' properties, contexts and strings: after
// the results in the title's buffer while it lasts, then the system heap.
struct ResultSpace {
  uint64_t next, end;
  uint32_t Alloc(uint32_t size) {
    if (!size) return 0;
    const auto aligned_size = (uint64_t(size) + 7) & ~uint64_t{7};
    if (next + aligned_size <= end) {
      const auto p = static_cast<uint32_t>(next);
      next += aligned_size;
      return p;
    }
    return REX_RUNTIME()->GetGuestHeap().SystemHeapAlloc(size);
  }
};

bool SearchBufferWritable(uint32_t ptr, uint32_t size) {
  if (size < kSearchHeaderSize || size - 1 > UINT32_MAX - ptr) return false;
  auto* memory=REX_GUEST_MEMORY(); return memory && bool(memory->GetWritableSpan(ptr,size));
}

// One XSESSION_SEARCHRESULT (0x5C) from a server session, with its properties
// and contexts, and any the search filtered on that the host didn't set.
bool WriteSearchResult(const json& s, uint32_t res_ptr, ResultSpace& space, const uint8_t* filter_props,
                       uint32_t num_props, const uint8_t* filter_ctx, uint32_t num_ctx);

// Lays results out in the title's buffer: header {count, results}, the
// XSESSION_SEARCHRESULTs (0x5C each), then their properties and contexts.
uint32_t SessionSearch(const uint8_t* buf) {
  const uint32_t max_results = Load32(buf + 8);
  const uint32_t num_props = Load16(buf + 12), num_ctx = Load16(buf + 14);
  const uint8_t* filter_props = At(Load32(buf + 16));
  const uint8_t* filter_ctx = At(Load32(buf + 20));
  const uint32_t out_ptr = Load32(buf + 28);
  const uint32_t out_size = Load32(buf + 24);
  if (!out_ptr) return kSuccess;
  if (!SearchBufferWritable(out_ptr, out_size)) return kInsufficientBuffer;
  auto* out = At(out_ptr);
  Store32(out, 0);
  Store32(out + 4, 0);

  const auto r = Api("GET", "/api/sessions?title_id=" + TitleId());
  json sessions = json::array();
  if (r.status == 200) {
    try {
      sessions = json::parse(r.body).value("sessions", json::array());
    } catch (...) {
    }
  }
  {
    std::string hosting;
    {
      std::lock_guard lock(g_mutex);
      hosting = g_hosted_id;
    }
    DeleteOldLobbies(hosting);
    sessions = OneLobbyPerHost(sessions, hosting, true);
  }
  const auto capacity = (out_size - kSearchHeaderSize) / kSearchResultSize;
  const auto inspected = std::min({sessions.size(), size_t(max_results), size_t(capacity)});
  const uint32_t results_ptr = out_ptr + kSearchHeaderSize;
  ResultSpace space{uint64_t(results_ptr) + inspected * kSearchResultSize, uint64_t(out_ptr) + out_size};
  uint32_t count = 0;
  if (sessions.is_array()) {
    for (size_t i = 0; i < sessions.size() && count < inspected; ++i) {
      try {
        if (!CompatibleUnoDeck(sessions[i], REX_RUNTIME()->GetTitleID() == kUnoTitleId)) {
          REXSYS_INFO("RexLiveless: search skipped a lobby with other rules or deck");
          continue;
        }
        if (WriteSearchResult(sessions[i], results_ptr + count * kSearchResultSize, space,
                              filter_props, num_props, filter_ctx, num_ctx)) ++count;
      } catch (const std::exception& error) {
        REXSYS_WARN("RexLiveless: skipping an invalid matchmaking result: {}", error.what());
      }
    }
  }
  Store32(out, count);
  Store32(out + 4, count ? results_ptr : 0);
  REXSYS_INFO("RexLiveless: XSessionSearchEx -> {} session(s) of {} listed (HTTP {})", count,
               sessions.is_array() ? sessions.size() : size_t{0}, r.status);
  return kSuccess;
}

// XSessionSearchByID: {user, XNKID (8, unaligned at +4), results buffer size,
// XSESSION_SEARCHRESULT_HEADER*}. Joining a friend's game (Nuts & Bolts finds
// the session its presence named this way): the session from the server, or
// no results when it has ended.
uint32_t SessionSearchById(const uint8_t* buf) {
  const std::string id = Hex(buf + 4, 8);
  const uint32_t out_size = Load32(buf + 12);
  const uint32_t out_ptr = Load32(buf + 16);
  if (!out_ptr) return kSuccess;
  if (!SearchBufferWritable(out_ptr, out_size)) return kInsufficientBuffer;
  auto* out = At(out_ptr);
  Store32(out, 0);
  Store32(out + 4, 0);

  json session;
  const auto r = Api("GET", "/api/sessions/" + id);
  if (r.status == 200) {
    try {
      session = json::parse(r.body).at("session");
    } catch (...) {
    }
  }
  if (!session.is_object()) {
    REXSYS_INFO("RexLiveless: XSessionSearchByID {} -> not found ({} {})", id, r.status, r.error);
    return kSuccess;
  }
  if (out_size < kSearchHeaderSize + kSearchResultSize) return kInsufficientBuffer;
  const uint32_t results_ptr = out_ptr + kSearchHeaderSize;
  ResultSpace space{uint64_t(results_ptr) + kSearchResultSize, uint64_t(out_ptr) + out_size};
  try {
    if (!CompatibleUnoDeck(session, REX_RUNTIME()->GetTitleID() == kUnoTitleId) ||
        !WriteSearchResult(session, results_ptr, space, nullptr, 0, nullptr, 0)) return kSuccess;
  } catch (const std::exception& error) {
    REXSYS_WARN("RexLiveless: skipping an invalid matchmaking result: {}", error.what());
    return kSuccess;
  }
  Store32(out, 1);
  Store32(out + 4, results_ptr);
  REXSYS_INFO("RexLiveless: XSessionSearchByID {} -> found", id);
  return kSuccess;
}

bool WriteSearchResult(const json& s, uint32_t res_ptr, ResultSpace& space, const uint8_t* filter_props,
                       uint32_t num_props, const uint8_t* filter_ctx, uint32_t num_ctx) {
  auto alloc = [&](uint32_t size) { return space.Alloc(size); };
  {
    uint8_t* res = At(res_ptr);
    std::memset(res, 0, 0x5C);
    const auto info = Unhex(s.value("info", ""));
    if (info.size() != 60) return false;
    std::memcpy(res, info.data(), info.size());
    const uint32_t pub = s.value("slots_public", 0u), priv = s.value("slots_private", 0u);
    const uint32_t fpub = s.value("filled_public", 0u), fpriv = s.value("filled_private", 0u);
    Store32(res + 0x3C, pub > fpub ? pub - fpub : 0);
    Store32(res + 0x40, priv > fpriv ? priv - fpriv : 0);
    Store32(res + 0x44, fpub);
    Store32(res + 0x48, fpriv);
    if (REX_RUNTIME()->GetTitleID() == kUnoTitleId) {
      REXSYS_INFO("UNO search slots {}: public {}/{} private {}/{}",
                   Hex(info.data(), 8), fpub, pub, fpriv, priv);
    }

    // Properties: the host's, then the system ones titles expect, then any
    // the search filtered on that the host didn't set.
    struct Prop {
      uint32_t id;
      uint8_t type;
      uint8_t value[8];
      std::vector<uint8_t> data;
    };
    std::vector<Prop> props;
    auto has = [&](uint32_t id) {
      for (auto& p : props) if (p.id == id) return true;
      return false;
    };
    for (const json& p : s.value("properties", json::array())) {
      const auto id = p.value("id", 0u);
      if (id == kUnoDeckFingerprintProperty && REX_RUNTIME()->GetTitleID() == kUnoTitleId) continue;
      Prop prop{id, uint8_t(p.value("type", 0)), {}, Unhex(p.value("data", ""))};
      const auto v = Unhex(p.value("value", ""));
      std::memcpy(prop.value, v.data(), std::min<size_t>(v.size(), 8));
      props.push_back(std::move(prop));
    }
    const json host = s.value("host", json::object());
    if (!has(0x40008109)) {  // GAMER_HOSTNAME
      Prop p{0x40008109, 4, {}, {}};
      for (char c : names::IsBlockedPlayer(host.value("gamertag", std::string())) ? std::string(names::kBlockedShortName) : host.value("gamertag", std::string("Player"))) {
        p.data.push_back(0);
        p.data.push_back(uint8_t(c));
      }
      p.data.push_back(0);
      p.data.push_back(0);
      props.push_back(p);
    }
    if (!has(0x20008107)) {  // GAMER_PUID
      Prop p{0x20008107, 2, {}, {}};
      Store64(p.value, std::strtoull(host.value("xuid", std::string("0")).c_str(), nullptr, 16));
      props.push_back(p);
    }
    for (uint32_t f = 0; filter_props && f < num_props && f < 32; ++f) {
      const uint8_t* fp = filter_props + f * 0x18;
      const uint32_t id = Load32(fp);
      if (!id || has(id)) continue;
      Prop p{id, fp[8], {}, {}};
      std::memcpy(p.value, fp + 0x10, 8);
      props.push_back(p);
    }
    // Titles read these without checking they exist.
    for (uint32_t id : {0x10000010u, 0x20000002u, 0x10000003u}) {
      if (!has(id)) props.push_back({id, uint8_t(id >> 28), {}, {}});
    }
    const uint32_t props_ptr = alloc(uint32_t(props.size()) * 0x18);
    if (!props_ptr) return false;
    for (size_t p = 0; p < props.size(); ++p) {
      uint8_t* dst = At(props_ptr + uint32_t(p) * 0x18);
      std::memset(dst, 0, 0x18);
      Store32(dst, props[p].id);
      dst[8] = props[p].type;
      if (props[p].type == 4 || props[p].type == 6) {
        const uint32_t data_ptr = alloc(std::max<uint32_t>(2, uint32_t(props[p].data.size())));
        if (!data_ptr) return false;
        if (!props[p].data.empty()) {
          std::memcpy(At(data_ptr), props[p].data.data(), props[p].data.size());
        }
        Store32(dst + 0x10, uint32_t(props[p].data.size()));
        Store32(dst + 0x14, data_ptr);
      } else {
        std::memcpy(dst + 0x10, props[p].value, 8);
      }
    }
    Store32(res + 0x4C, uint32_t(props.size()));
    Store32(res + 0x54, props_ptr);

    std::vector<std::pair<uint32_t, uint32_t>> contexts;
    for (const json& c : s.value("contexts", json::array())) contexts.push_back({c.value("id", 0u), c.value("value", 0u)});
    for (uint32_t f = 0; filter_ctx && f < num_ctx && f < 32; ++f) {
      const uint32_t id = Load32(filter_ctx + f * 8);
      bool found = false;
      for (auto& c : contexts) found |= c.first == id;
      if (!found) contexts.push_back({id, Load32(filter_ctx + f * 8 + 4)});
    }
    const uint32_t ctx_ptr = alloc(uint32_t(contexts.size()) * 8);
    if (!ctx_ptr && !contexts.empty()) return false;
    for (size_t c = 0; c < contexts.size(); ++c) {
      Store32(At(ctx_ptr + uint32_t(c) * 8), contexts[c].first);
      Store32(At(ctx_ptr + uint32_t(c) * 8 + 4), contexts[c].second);
    }
    Store32(res + 0x50, uint32_t(contexts.size()));
    Store32(res + 0x58, ctx_ptr);
  }
  return true;
}

}  // namespace

void RegisterUnoMatchResult(std::function<bool(uint64_t, std::optional<bool>)> callback) {
  std::lock_guard lock(g_mutex);
  g_uno_match_result = std::move(callback);
}

void NotifyUnoGameSummary() {
  std::lock_guard lock(g_mutex);
  if (!g_active_uno_match) return;
  const auto it = g_sessions.find(*g_active_uno_match);
  if (it == g_sessions.end() || !it->second.match_started) return;
  auto& session = it->second;
  if ((session.info[0] & 0xF0) != 0x80) return;
  session.uno_summary_seen = true;
  TryRecordUnoSeason(session);
}

void SetLobbyFolder(const std::filesystem::path& folder) {
  std::lock_guard lock(g_lobby_file_mutex);
  g_lobby_file = folder / "hosted_lobbies.txt";
}

void RemoveHostedLobby() { DeleteOldLobbies({}); }

std::string HostedSessionId() {
  std::lock_guard lock(g_mutex);
  return g_hosted_id;
}

std::string OtherGameOfInvite(const std::string& session_id, const std::string& inviter_playing) {
  const auto upper = [](std::string text) {
    for (char& c : text) c = char(std::toupper(static_cast<unsigned char>(c)));
    return text;
  };
  const auto account = live::Snapshot();
  if (session_id.empty() || !account.signed_in || !account.connected) return {};
  const auto r = Api(account, "GET", "/api/sessions/" + session_id);
  if (r.status != 200) return {};
  std::string title;
  try {
    title = json::parse(r.body).at("session").value("title_id", "");
  } catch (...) {
    return {};
  }
  // A server that doesn't say: the friend list says what the inviter plays.
  if (title.empty()) title = inviter_playing;
  return title.empty() || upper(title) == upper(TitleId()) ? std::string() : upper(title);
}

void ResumeCrossGameInvite() {
  const auto account = live::Snapshot();
  if (!account.signed_in || !account.connected) return;
  const auto invite = cross_game::Take(TitleId(), account.me.xuid);
  if (!invite) return;
  std::string error;
  if (!AcceptInvite(invite->session, invite->inviter, &error))
    REXSYS_WARN("RexLiveless: couldn't join the invite from another game ({})", error);
}

std::string OwnTitleId() { return TitleId(); }

bool AcceptInvite(const std::string& session_id, uint64_t inviter, std::string* error) {
  if (RequireLatestVersion(error)) return false;
  if (!ValidInviteSessionId(session_id)) {
    if (error) *error = "The invite was damaged.";
    return false;
  }
  const auto r = Api("GET", "/api/sessions/" + session_id);
  if (r.status != 200) {
    if (error) *error = r.status == 404 ? "That game has ended." : "Couldn't reach RexLiveless.";
    return false;
  }
  try {
    const auto session = json::parse(r.body).at("session");
    if (REX_RUNTIME()->GetTitleID() == kUnoTitleId && !CompatibleUnoRules(session)) {
      if (error) *error = "This lobby is on a different UNO version. Ask the host to update via RecompLauncher or GitHub Releases.";
      return false;
    }
    if (!CompatibleUnoDeck(session, REX_RUNTIME()->GetTitleID() == kUnoTitleId)) {
      if (error) *error = "This lobby's deck is unavailable. For unofficial decks, install the exact same deck in DLC and restart UNO.";
      return false;
    }
    const auto info = DecodeInviteSessionInfo(session_id, session.value("info", ""));
    if (!info) {
      if (error) *error = "The invite was damaged.";
      return false;
    }
    std::lock_guard lock(g_mutex);
    g_invite = {};
    g_invite.pending = true;
    g_invite.inviter = inviter;
    std::memcpy(g_invite.info, info->data(), info->size());
  } catch (...) {
    if (error) *error = "The invite was damaged.";
    return false;
  }
  // XN_LIVE_INVITE_ACCEPTED for user 0; the title then asks for the details.
  REX_RUNTIME()->GetNotificationBroadcaster().BroadcastNotification(0x02000002, 0);
  return true;
}

// XInviteGetAcceptedInfo: arg list entry 1 points at the title's XINVITE_INFO.
bool FillAcceptedInvite(uint32_t args_ptr) {
  const uint8_t* args = At(args_ptr);
  if (!args) return false;
  uint8_t* out = At(uint32_t(Load64(args + 16 + 8)));
  std::lock_guard lock(g_mutex);
  if (!out || !g_invite.pending) return false;
  std::memset(out, 0, 0x54);
  Store64(out + 0x00, live::Snapshot().me.xuid);
  Store64(out + 0x08, g_invite.inviter);
  Store32(out + 0x10, REX_RUNTIME()->GetTitleID());
  std::memcpy(out + 0x14, g_invite.info, 60);
  Store32(out + 0x50, 1);  // fFromGameInvite
  return true;
}

void PublishQos(const uint8_t kid[8], std::vector<uint8_t> data) {
  const std::string id = Hex(kid, 8);
  {
    // A copy here, so a joiner in this same process (tests) finds it at once.
    std::lock_guard lock(g_mutex);
    g_qos[id] = data;
    // Members of a session listen too; only the host's data is published.
    if (id != g_hosted_id) return;
  }
  std::thread([id, data = std::move(data)] {
    const auto r = Api("POST", "/api/sessions/" + id + "/qos", {{"data", Hex(data.data(), data.size())}});
    if (r.status != 200) REXSYS_WARN("RexLiveless: couldn't publish QoS data for {} ({} {})", id, r.status, r.error);
  }).detach();
}

bool FetchQos(const uint8_t kid[8], std::vector<uint8_t>* data) {
  const std::string id = Hex(kid, 8);
  {
    std::lock_guard lock(g_mutex);
    if (auto it = g_qos.find(id); it != g_qos.end()) {
      *data = it->second;
      return true;
    }
  }
  const auto r = Api("GET", "/api/sessions/" + id);
  if (r.status != 200) return false;
  try {
    *data = Unhex(json::parse(r.body).at("session").value("qos", ""));
  } catch (...) {
    return false;
  }
  return !data->empty();
}

namespace {

// XSESSION_CREATE flags that decide whether friends join through presence.
constexpr uint32_t kCreateUsesPresence = 0x00000002;
constexpr uint32_t kCreateJoinViaPresenceDisabled = 0x00000200;
constexpr auto kJoinableRefresh = std::chrono::seconds(5);
constexpr auto kSessionCountMaxAge = 3 * kJoinableRefresh;

std::mutex g_joinable_mutex;
std::map<uint64_t, std::array<uint8_t, 8>> g_joinable;  // host XUID -> XNKID
std::map<uint64_t, std::string> g_host_gamertags;       // host XUID -> gamertag
std::chrono::steady_clock::time_point g_joinable_at;
bool g_joinable_listing = false;
std::optional<size_t> g_listed_session_count;
std::optional<uint64_t> g_players_in_matches;
std::string g_listed_title;
uint64_t g_listing_user = 0;

std::optional<uint64_t> PlayersInMatches(const json& entries) {
  uint64_t players = 0;
  for (const auto& entry : entries) {
    const auto filled_public = entry.find("filled_public");
    const auto filled_private = entry.find("filled_private");
    if (filled_public == entry.end() || !filled_public->is_number_unsigned() ||
        filled_private == entry.end() || !filled_private->is_number_unsigned() ||
        *filled_public > UINT32_MAX || *filled_private > UINT32_MAX) {
      return std::nullopt;
    }

    const auto occupied = filled_public->get<uint64_t>() + filled_private->get<uint64_t>();
    // A hosted session may be published before its host's join updates the slots.
    const auto host = entry.find("host");
    const bool has_host = host != entry.end() && host->is_object() && host->contains("xuid");
    players += std::max(occupied, uint64_t(has_host));
  }
  return players;
}

// UNO can only keep one advertised lobby per hosting account. Count the
// host once even if the service still has listings for superseded sessions.
// If host identity is missing, fall back to the session ID, not the row count.
size_t CountUnoMatches(const json& entries) {
  std::set<std::string> sessions;
  std::set<uint64_t> hosts;
  std::set<std::string> anonymous_sessions;
  // Process identified hosts first so a duplicate row without a host does
  // not count the same session again.
  for (const auto& entry : entries) {
    if (!entry.is_object()) continue;
    const auto info_field = entry.find("info");
    if (info_field == entry.end() || !info_field->is_string()) continue;
    const auto& raw = info_field->get_ref<const std::string&>();
    if (raw.size() != 120 || raw.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) continue;
    const auto info = Unhex(raw);
    if (info.size() != 60) continue;
    const auto session = Hex(info.data(), 8);
    if (session == "0000000000000000") continue;
    uint64_t xuid = 0;
    const auto host = entry.find("host");
    if (host != entry.end() && host->is_object()) {
      const auto xuid_field = host->find("xuid");
      if (xuid_field != host->end() && xuid_field->is_string()) {
        const auto& value = xuid_field->get_ref<const std::string&>();
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), xuid, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) xuid = 0;
      }
    }
    if (xuid) {
      if (sessions.insert(session).second) hosts.insert(xuid);
    } else {
      anonymous_sessions.insert(session);
    }
  }
  size_t count = hosts.size();
  for (const auto& session : anonymous_sessions) {
    if (!sessions.contains(session)) ++count;
  }
  return count;
}

void RefreshJoinable(std::string title, LiveSnapshot account) {
  std::map<uint64_t, std::array<uint8_t, 8>> joinable;
  std::map<uint64_t, std::string> gamertags;
  std::optional<size_t> listed_session_count;
  std::optional<uint64_t> players_in_matches;
  const auto r = Api(account, "GET", "/api/sessions?title_id=" + title);
  if (r.status == 200) {
    try {
      auto body = json::parse(r.body);
      const auto entries = body.find("sessions");
      if (entries != body.end() && entries->is_array()) {
        std::string hosting;
        {
          std::lock_guard lock(g_mutex);
          hosting = g_hosted_id;
        }
        *entries = OneLobbyPerHost(*entries, hosting, false);
        listed_session_count = title == "584107F3" ? CountUnoMatches(*entries) : entries->size();
        if (title == "584107F3" && *listed_session_count != entries->size()) {
          REXLOG_DEBUG("UNO active matches: {} distinct, {} raw listings",
                        *listed_session_count, entries->size());
        }
        players_in_matches = PlayersInMatches(*entries);
      }
      for (const json& s : body.value("sessions", json::array())) {
        const json host = s.value("host", json::object());
        const uint64_t xuid = std::strtoull(host.value("xuid", std::string("0")).c_str(), nullptr, 16);
        if (xuid && host.contains("gamertag")) gamertags[xuid] = names::IsBlockedPlayer(host.value("gamertag", std::string())) ? std::string(names::kBlockedShortName) : host.value("gamertag", std::string());
        if (!CompatibleUnoDeck(s, title == "584107F3")) continue;
        // A server that leaves the flags out: every listed session counts.
        const uint32_t flags = s.value("flags", kCreateUsesPresence);
        if (!(flags & kCreateUsesPresence) || (flags & kCreateJoinViaPresenceDisabled)) continue;
        const auto info = Unhex(s.value("info", ""));
        if (!xuid || info.size() < 8) continue;
        std::array<uint8_t, 8> kid{};
        std::memcpy(kid.data(), info.data(), kid.size());
        joinable[xuid] = kid;
      }
    } catch (...) {
    }
  }
  std::lock_guard lock(g_joinable_mutex);
  g_joinable = std::move(joinable);
  g_host_gamertags = std::move(gamertags);
  g_listed_session_count = listed_session_count;
  g_players_in_matches = players_in_matches;
  g_listed_title = std::move(title);
  g_listing_user = account.me.xuid;
  g_joinable_at = std::chrono::steady_clock::now();
  g_joinable_listing = false;
}

// With g_joinable_mutex held.
void RefreshJoinableIfStaleLocked() {
  if (!g_joinable_listing && std::chrono::steady_clock::now() - g_joinable_at >= kJoinableRefresh) {
    if (!REX_RUNTIME()) return;
    g_joinable_listing = true;
    std::thread(RefreshJoinable, TitleId(), live::Snapshot()).detach();
  }
}

}  // namespace

std::string_view OfficialUnoDeckName(uint64_t id, std::string_view fingerprint) {
  struct Official { uint64_t id; std::string_view fingerprint; std::string_view name; };
  constexpr Official decks[] = {
      {0x584107F300000002ull, "a6440c76c098fb17c1481e6d3d22bdb4", "35th Anniversary Deck Pack"},
      {0x584107F300000003ull, "aebd33f15ed5e783ba3f79b3bdf7436d", "Project Gotham Racing 3 Deck"},
      {0x584107F300000004ull, "4c73ae6039ede1a4d203fc9cbd59f54d", "Kameo Deck"},
      {0x584107F30CCF0001ull, "813d524c1fbecb1911952b756fbc976f", "Street Fighter II Deck"},
  };
  for (const auto& deck : decks) {
    if (id == deck.id && fingerprint == deck.fingerprint) return deck.name;
  }
  return {};
}

std::optional<unsigned> UnoProgressionDeck(uint64_t native_id) {
  if (!native_id) return 0u; // TU5 uses zero for the Standard deck.
  UnoDeck deck;
  {
    std::lock_guard lock(g_mutex);
    if (g_active_uno_match) {
      if (const auto it = g_sessions.find(*g_active_uno_match); it != g_sessions.end() &&
          it->second.uno_joined_deck && it->second.uno_joined_deck->id == native_id)
        deck = *it->second.uno_joined_deck;
    }
  }
  if (!deck.id) deck = MountedUnoDeck(native_id);
  if (OfficialUnoDeckName(deck.id, deck.fingerprint).empty()) return {};
  switch (deck.id) {
    case 0x584107F300000002ull: return 1u;
    case 0x584107F300000003ull: return 2u;
    case 0x584107F300000004ull: return 3u;
    case 0x584107F30CCF0001ull: return 4u;
  }
  return {};
}

void SetUnoMountedDeck(uint64_t id, std::string fingerprint) {
  std::lock_guard lock(g_uno_deck_mutex);
  g_uno_mounted_decks.insert_or_assign(id, std::move(fingerprint));
}

bool UnoLocalDeckConflictsWithHost(uint64_t id) {
  if (!id) return false;
  std::lock_guard lock(g_mutex);
  const auto local = MountedUnoDeck(id);
  if (local.id != id) return false;
  return std::any_of(g_sessions.begin(), g_sessions.end(), [&](const auto& entry) {
    const auto& deck = entry.second.uno_joined_deck;
    return deck && deck->id == id && deck->fingerprint != local.fingerprint;
  });
}

void RefreshFriendSessions() {
  std::lock_guard lock(g_joinable_mutex);
  RefreshJoinableIfStaleLocked();
}

std::string HostGamertag(uint64_t xuid) {
  std::lock_guard lock(g_joinable_mutex);
  RefreshJoinableIfStaleLocked();
  auto it = g_host_gamertags.find(xuid);
  return it == g_host_gamertags.end() ? std::string() : it->second;
}

bool FriendJoinableSession(uint64_t xuid, uint8_t kid[8]) {
  std::lock_guard lock(g_joinable_mutex);
  RefreshJoinableIfStaleLocked();
  auto it = g_joinable.find(xuid);
  if (it == g_joinable.end()) return false;
  std::memcpy(kid, it->second.data(), it->second.size());
  return true;
}

}  // namespace sessions

OnlineActivity GetOnlineActivity() {
  const auto account = live::Snapshot();
  // A saved profile with no server connection is not signed in as far as matches go.
  const bool online = account.signed_in && account.connected;
  OnlineActivity result{.signed_in = online};
  if (!online || !REX_RUNTIME()) return result;

  const auto title = sessions::TitleId();
  std::lock_guard lock(sessions::g_joinable_mutex);
  sessions::RefreshJoinableIfStaleLocked();
  if (sessions::g_listing_user == account.me.xuid && sessions::g_listed_title == title &&
      std::chrono::steady_clock::now() - sessions::g_joinable_at < sessions::kSessionCountMaxAge) {
    result.matches = sessions::g_listed_session_count;
    result.players_in_matches = sessions::g_players_in_matches;
  }
  return result;
}

std::optional<uint32_t> TitleValue(uint32_t id) {
  std::lock_guard lock(sessions::g_mutex);
  const auto it = sessions::g_attrs.find(id);
  if (it == sessions::g_attrs.end()) return std::nullopt;
  return Load32(it->second.value);
}

}  // namespace rexglue_guide

using namespace rexglue_guide::sessions;

// XMsgStartIORequest(app, message, overlapped, buffer, length)
extern "C" REX_FUNC(__imp__XMsgStartIORequest) {
  const uint32_t app = ctx.r3.u32, message = ctx.r4.u32, overlapped = ctx.r5.u32;
  const uint8_t* buf = At(ctx.r6.u32);
  const bool signed_in = rexglue_guide::live::Snapshot().signed_in;
  if (app == 0xFB && buf) {
    switch (message) {
      case 0x000B0006:  // XUserSetContextEx: remember for advertising
        CaptureContext(buf);
        break;
      case 0x000B0007:  // XUserSetPropertyEx
        CaptureProperty(buf);
        break;
      case 0x000B0041:  // XUserGetContext
        return Complete(ctx, overlapped, GetContext(buf));
      case 0x000B0010:
        if (signed_in) {
          if (uno_online_version::IsOnlineCreate(Load32(buf + 4), nullptr)) {
            if (const auto result = RequireLatestVersion()) return Complete(ctx, overlapped, result);
          }
          return Complete(ctx, overlapped, SessionCreate(buf));
        }
        break;
      case 0x000B0011:
        if (signed_in) return Complete(ctx, overlapped, SessionDelete(buf));
        break;
      case 0x000B0012:
        if (signed_in) return Complete(ctx, overlapped, SessionMembers(buf, 1));
        break;
      case 0x000B0013:
        if (signed_in) return Complete(ctx, overlapped, SessionMembers(buf, -1));
        break;
      case 0x000B0018:
        if (signed_in) return Complete(ctx, overlapped, SessionModify(buf));
        break;
      case 0x000B0014:  // start
      case 0x000B0015:  // end
        if (signed_in) {
          return Complete(ctx, overlapped, SetSessionMatchState(buf, message == 0x000B0014));
        }
        break;
      case 0x000B001E:  // migrate host
        if (signed_in) return Complete(ctx, overlapped, SessionMigrate(buf));
        break;
      case 0x000B001C:
        if (signed_in) {
          if (const auto result = RequireLatestVersion()) return Complete(ctx, overlapped, result);
          return Complete(ctx, overlapped, SessionSearch(buf));
        }
        break;
      case 0x000B001B:  // XSessionSearchByID
        if (signed_in) {
          if (const auto result = RequireLatestVersion()) return Complete(ctx, overlapped, result);
          return Complete(ctx, overlapped, SessionSearchById(buf));
        }
        break;
      case 0x000B0021:  // XUserReadStats
        if (signed_in) return Complete(ctx, overlapped, rexglue_guide::stats::ReadStats(buf));
        break;
      case 0x000B0025:  // XSessionWriteStats
        if (signed_in) return Complete(ctx, overlapped, WriteSessionStats(buf));
        break;
      default:
        break;
    }
  }
  if (app == 0xFC && message == 0x00050002 && signed_in) {
    // XInviteSend from the title. The marshaled arguments aren't decoded yet;
    // invites go out from the Guide instead.
    REXSYS_INFO("RexLiveless: XInviteSend buffer {:08X} length {}", ctx.r6.u32, ctx.r7.u32);
    return Complete(ctx, overlapped, 0);
  }
  CallOriginal("__imp__XMsgStartIORequest", ctx, base);
}
