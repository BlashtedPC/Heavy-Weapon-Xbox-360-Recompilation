#pragma once
// Sockets and XNet for titles (net.cpp). Exposed to the rest of the Guide for
// LIVE sessions, the relay and the title server.

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rexglue_guide::net {

// XNADDR as titles see it (36 bytes in guest memory). Addresses are in
// network byte order as stored; port_online is a host-order number.
struct XnAddr {
  uint32_t ina = 0;
  uint32_t ina_online = 0;
  uint16_t port_online = 0;
  uint8_t enet[6] = {};
  uint8_t online[20] = {};

  void Read(const uint8_t* guest);
  void Write(uint8_t* guest) const;
  bool SameMachine(const XnAddr& o) const;  // same instance, by enet + port
  uint64_t Xuid() const;                    // RexLiveless account carried in online[], or 0
};

XnAddr LocalXnAddr();

// Port offset of this instance (System Link ports + offset). Automatic slot
// 0, 10, ... 70 so copies on one PC don't collide.
uint16_t PortOffset();

inline constexpr std::array<uint8_t, 7> kUnoNameplatePrestige{0, 1, 2, 4, 6, 8, 10};
inline constexpr unsigned kUnoNameplateCount = kUnoNameplatePrestige.size() + 4;

struct UnoCosmetics {
  uint8_t level = 1;
  uint8_t badge = 0;
  uint8_t frame = 0;
  uint8_t prestige = 0;
  uint8_t prestige_badge = 0;
  uint8_t country_flag = 0;
  uint8_t nameplate = 0;
};

struct UnoAvatarFrame {
  static constexpr unsigned kSide = 48;
  std::array<uint8_t,kSide*kSide*4> rgba{};
};

void PublishUnoAvatar(std::span<const uint8_t> rgba, unsigned width, unsigned height);
void ClearUnoAvatar();
std::shared_ptr<const UnoAvatarFrame> FindUnoPeerAvatar(uint64_t xuid);

void SetUnoCosmetics(UnoCosmetics appearance);
void SetUnoCosmeticMember(uint64_t xuid, bool present);
std::optional<UnoCosmetics> FindUnoCosmetics(std::string_view gamertag);
std::optional<UnoCosmetics> FindUnoCosmeticsForXuid(uint64_t xuid);
std::string UnoPeerGamertag(uint64_t xuid);
std::optional<uint64_t> UnoPeerXuid(std::string_view gamertag);
// Was this player heard talking just now? 0 asks about this player's own microphone.
bool UnoTalking(uint64_t xuid);
// Has this player's voice chat answered just now?
bool UnoHasVoice(uint64_t xuid);
bool UnoVoiceMuted(uint64_t xuid);
void SetUnoVoiceMuted(uint64_t xuid, bool muted);
bool UnoVideoHidden(uint64_t xuid);
void SetUnoVideoHidden(uint64_t xuid, bool hidden);
void StartUnoPeerFeatures(const std::array<uint8_t, 8>& kid);
void StopUnoPeerFeatures(const std::array<uint8_t, 8>& kid);
void ShutdownUnoPeerFeatures();

// Heavy Weapon: what players in one online match show each other.
struct PlayerCard {
  uint64_t xuid = 0;
  std::string gamertag;
  uint8_t level = 1, prestige = 0;  // prestige 11 is Master Prestige
  uint8_t nameplate = 0, frame = 0, flag = 0;
};
// Ours, sent about once a second to the match's other players while signed in.
void SetPlayerCard(PlayerCard card);
// The others heard from in the last few seconds.
std::vector<PlayerCard> OtherPlayerCards();
void StopPlayerCards();

}  // namespace rexglue_guide::net
