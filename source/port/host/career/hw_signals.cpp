#include <algorithm>
#include "hw_signals.h"

#include <atomic>
#include <bit>
#include <string>

// Addresses in the player's own Heavy Weapon executable (title 58410810).
namespace heavy_weapon::signals {
namespace {
constexpr std::uint32_t kApp = 0x827A5640;       // pointer to the running game
constexpr std::uint32_t kAppBoard = 2628;        // the battlefield, while there is one
constexpr std::uint32_t kAppMenu = 2688;         // the main menu, while it is up
constexpr std::uint32_t kMenuType = 0x82013688;
constexpr std::uint32_t kMenuButtons = 84;      // the menu's eight buttons, one pointer each
constexpr std::uint32_t kAppWidgets = 744;       // the widget manager
constexpr std::uint32_t kFocus = 68;             // the manager's focused widget
constexpr std::uint32_t kDialogButton = 0x82010D00;
constexpr std::uint32_t kLobby = 0x82004b78;
constexpr std::uint32_t kBarButton = 0x82010d00;  // BACK and the like, along the bottom of a screen
constexpr std::uint32_t kLobbyNames = 0x7b4, kNameStride = 0x68;  // in the lobby screen, one for each square
constexpr std::uint32_t kAppTransition = 2772;  // counts down while one screen gives way to the next
constexpr std::uint32_t kLeaderboards = 0x82011fe8, kCustomMatch = 0x82005bb0;  // full of their own rows
constexpr std::uint32_t kHowToPlay = 0x820165d8;
constexpr std::uint32_t kModeMenu = 0x82013040;  // Mission, Survival, Boss Blitz and the like
constexpr std::uint32_t kLiveMenu = 0x82012be0;  // Quick Match, Custom Match, Create Game
constexpr std::uint32_t kAppMission = 3072;
constexpr std::uint32_t kAppMode = 5556;
constexpr std::uint32_t kBoardTanks = 132;       // begin, end of the players' tanks
constexpr std::uint32_t kTankType = 0x8200BE80;  // what a tank object starts with
constexpr std::uint32_t kNetTankType = 0x82008650;  // and in an online match, one tank for each square
std::atomic<int> local_seat{0};  // which of them is this player's
constexpr std::uint32_t kTankScore = 368;    // a double; the screen shows int(it * 10) followed by a 0
constexpr std::uint32_t kTankLives = 296;
constexpr std::uint32_t kAppSounds = 2704;       // one countdown for each sound
}  // namespace

bool Heard(Sound sound) {
  const auto app = Word(kApp).value_or(0);
  return app && std::int32_t(Word(app + kAppSounds + 4 * std::uint32_t(sound)).value_or(0)) > 0;
}

void SetLocalSeat(int seat) { local_seat = seat; }

State Read() {
  State s;
  const auto app = Word(kApp).value_or(0);
  if (!app) return s;
  s.known = true;
  s.mode = int(Word(app + kAppMode).value_or(0));
  const auto menu = Word(app + kAppMenu).value_or(0);
  // The menu stays in memory behind Leaderboards, dialogs and the like. It is in front when one of its own
  // buttons has the focus.
  if (menu && Word(menu).value_or(0) == kMenuType) {
    const auto manager = Word(app + kAppWidgets).value_or(0);
    const auto focus = manager ? Word(manager + kFocus).value_or(0) : 0;
    for (std::uint32_t i = 0; focus && i < 8; ++i) s.menu |= Word(menu + kMenuButtons + 4 * i).value_or(0) == focus;
  }
  bool waiting = false;  // a lobby screen, with or without something over it
  bool main_menu = false, elsewhere = false;  // the menu is up; a screen that is not one of its own is over it
  // In a lobby its screen is in the manager's list of widgets, whatever has the focus.
  if (const auto manager = Word(app + kAppWidgets).value_or(0)) {
    const auto head = Word(manager + 44).value_or(0);
    auto node = Word(head).value_or(0);
    bool dialog = false;  // a warning or "Leave Lobby" over it: nothing of ours is drawn on top
    std::uint32_t lobby = 0;
    for (int n = 0; node && node != head && n < 64; ++n, node = Word(node).value_or(0)) {
      const auto widget = Word(node + 8).value_or(0);
      const auto kind = Word(widget).value_or(0);
      if (kind == kLobby) lobby = widget;
      main_menu |= kind == kMenuType || kind == kModeMenu || kind == kLiveMenu;
      elsewhere |= kind == kLobby || kind == kHowToPlay || kind == kLeaderboards || kind == kCustomMatch;
      s.back_bar |= Word(widget).value_or(0) == kBarButton && Word(widget + 12).value_or(0) >= 420;
      const auto width = Word(widget + 16).value_or(0), height = Word(widget + 20).value_or(0);
      dialog |= width >= 250 && width < 640 && height >= 150 && height < 480;
    }
    // The lobby is there once it has finished coming in, not while the screen before it is still going.
    // Searching for a match uses the same screen with nobody in it: the player is in the lobby once a square has a name.
    const bool settled = lobby && !Word(app + kAppTransition).value_or(0);
    std::array<std::string, 4> seats;
    for (std::uint32_t seat = 0; settled && seat < 4; ++seat)
      for (std::uint32_t i = 0; i < 16; ++i) {
        const auto word = Word(lobby + kLobbyNames + seat * kNameStride + (i & ~3u)).value_or(0);
        const auto letter = char(word >> (24 - 8 * (i & 3)));
        if (letter < ' ') break;
        seats[seat] += letter;
      }
    waiting = std::any_of(seats.begin(), seats.end(), [](const std::string& name) { return !name.empty(); });
    s.lobby = waiting && !dialog;
    if (s.lobby) s.seats = seats;
  }
  const auto board = Word(app + kAppBoard).value_or(0);
  // Only the main menu and what opens from it: not the intro, the map, How to Play, a lobby, a board or a match.
  s.front = main_menu && !elsewhere && !waiting && !board;
  if (!board) return s;
  const auto begin = Word(board + kBoardTanks).value_or(0), end = Word(board + kBoardTanks + 4).value_or(0);
  if (!begin || end <= begin || end - begin > 16) return s;
  auto tank = Word(begin).value_or(0);
  const auto type = Word(tank).value_or(0);
  if (type != kTankType && type != kNetTankType) return s;
  // In an online match the first tank is the host's; this player's is the one for their square.
  const auto seat = std::uint32_t(local_seat.load());
  if (type == kNetTankType && seat < (end - begin) / 4) tank = Word(begin + 4 * seat).value_or(0);
  s.playing = true;
  s.players = int((end - begin) / 4);
  s.mission = int(Word(app + kAppMission).value_or(0));
  const auto high = Word(tank + kTankScore).value_or(0), low = Word(tank + kTankScore + 4).value_or(0);
  const auto points = std::bit_cast<double>(std::uint64_t(high) << 32 | low);
  s.score = points >= 0 && points < 1e12 ? std::int64_t(points * 10) * 10 : 0;
  s.lives = int(Word(tank + kTankLives).value_or(0));
  return s;
}
}  // namespace heavy_weapon::signals
