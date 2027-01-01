// The game's own speaker on each lobby square, fed by our voice chat. The game picks one of four pictures for it
// (quiet, talking, muted, no voice) by asking its player object, which knows nothing of our voice chat and so always
// answered "no voice". Here that choice is replaced as the picture is drawn.
#include "generated/default/heavy_weapon_funcs.h"
#include "net.h"
#include "../guide/guide-source/src/live.h"
#include "../guide/guide-source/src/voice_settings.h"

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>

namespace {
constexpr std::uint32_t kLobbyNames = 0x7b4, kNameStride = 0x68, kSpeakerImage = 2400;
enum Frame : std::uint32_t { kQuiet = 0, kTalking = 1, kMuted = 2 };

std::uint32_t Word(const std::uint8_t* base, std::uint32_t address) {
  if (address < 0x40000000 || address >= 0x90000000 || (address & 3)) return 0;
  // Physical memory from 0xE0000000 up sits one page further along on the host.
  return _byteswap_ulong(*reinterpret_cast<const std::uint32_t*>(base + address + (address >= 0xE0000000u ? 0x1000u : 0u)));
}

thread_local std::uint32_t t_lobby = 0;  // set while the game is drawing its lobby squares
}  // namespace

extern "C" REX_FUNC(sub_820D4AB8) {
  const std::uint32_t before = t_lobby;
  t_lobby = Word(base, ctx.r3.u32 + 28);
  __imp__sub_820D4AB8(ctx, base);
  t_lobby = before;
}

// Draws one picture of a strip: r3 is the strip, r8 which picture. In the lobby's drawing r22 holds the square.
extern "C" REX_FUNC(sub_821632B8) {
  const std::uint32_t lobby = t_lobby, seat = ctx.r22.u32;
  if (lobby && seat < 4 && ctx.r3.u32 == Word(base, lobby + kSpeakerImage) &&
      rexglue_guide::voice::settings.voice_chat.Get()) {
    std::string name;
    for (std::uint32_t i = 0; i < 16; ++i) {
      const auto letter = char(Word(base, lobby + kLobbyNames + seat * kNameStride + (i & ~3u)) >> (24 - 8 * (i & 3)));
      if (letter < ' ') break;
      name += letter;
    }
    const auto account = rexglue_guide::live::Snapshot();
    namespace net = rexglue_guide::net;
    if (account.signed_in && name == account.me.gamertag) {
      ctx.r8.u64 = net::UnoTalking(0) ? kTalking : kQuiet;
    } else {
      std::optional<std::uint64_t> xuid;
      for (const auto& card : net::OtherPlayerCards())
        if (card.gamertag == name) xuid = card.xuid;
      if (!xuid) return __imp__sub_821632B8(ctx, base);
      if (net::UnoVoiceMuted(*xuid))
        ctx.r8.u64 = kMuted;
      else if (net::UnoHasVoice(*xuid))
        ctx.r8.u64 = net::UnoTalking(*xuid) ? kTalking : kQuiet;
    }
  }
  __imp__sub_821632B8(ctx, base);
}
