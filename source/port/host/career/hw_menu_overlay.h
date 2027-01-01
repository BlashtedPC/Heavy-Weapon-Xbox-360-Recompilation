#pragma once
// Main-menu extras, laid out and styled like UNO's: the Heavy Weapon Daily ticker up to the clock; bottom left
// the information panel (Active Matches, welcome message, credits) with the challenges stacked above it. In a
// lobby, the player's rank, flag, nameplate and frame on their tank square.
#include "../guide/guide-source/lang/guide_text.h"
#include "hw_art.h"
#include "hw_career.h"
#include "hw_career_menu.h"
#include "net.h"
#include "../guide/guide-source/lang/guide_lang.h"
#include "../guide/guide-source/src/ui.h"
#include "../guide/guide-source/src/live.h"
#include <rexglue_guide/guide.h>
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace heavy_weapon::menu_overlay {
inline constexpr char kWelcome[] =
    "Welcome to the Heavy Weapon (Xbox 360) Recompilation! Enjoy reliving the golden days of this "
    "Xbox Live classic and be sure to leave feedback!";
inline constexpr char kCreator[] = "Created By: Blashted <3";
inline constexpr char kThanks[] = "Special thanks to the ReXGlue & RexLiveless projects and the RecompLauncher team.";
inline constexpr char kIssueReportLine[] = "Please report any bugs or issues via the GitHub repo's Issues tab.";

// History only: from the game's own credits and from published accounts of PopCap Games.
inline constexpr std::array<std::string_view, 30> kFacts{
    "Heavy Weapon was first released for PC by PopCap Games in 2005.",
    "Heavy Weapon is also known as Heavy Weapon: Atomic Tank.",
    "The game is set in 1984, against the invading armies of the Red Star.",
    "Heavy Weapon's game design is by Josh Langley and Jason Kapalka.",
    "Josh Langley also programmed Heavy Weapon and designed its missions.",
    "The graphics are credited to Josh Langley, Charlie Kothe and Walter Wilson.",
    "Yannis Brown of Groovy Audio is credited with Heavy Weapon's music.",
    "The credits name the Love Theme from Heavy Weapon: (Atomic Tank) by MegaLazer.",
    "Heavy Weapon runs on the PopCap Framework, credited to Brian Fiete.",
    "Heavy Weapon came to Xbox Live Arcade in 2007, with up to four tanks on screen.",
    "The Xbox 360 credits include a CTXM team alongside PopCap and Microsoft's Xbox Live Arcade team.",
    "Heavy Weapon also appeared on PlayStation 3 and Zeebo.",
    "PopCap was founded in 2000 by John Vechey, Brian Fiete and Jason Kapalka.",
    "PopCap was first incorporated as Sexy Action Cool, a phrase from a poster for the film Desperado.",
    "Bejeweled was the first game released under the PopCap name.",
    "The original Bejeweled was released for web browsers in 2000.",
    "Bejeweled entered Computer Gaming World's Hall of Fame in 2002.",
    "Bejeweled 2 arrived in 2004.",
    "In 2005 PopCap acquired Sprout Games of Seattle, the creators of Feeding Frenzy.",
    "In early 2006 PopCap opened PopCap International in Dublin, Ireland.",
    "Peggle was first released for desktop computers in 2007.",
    "In 2007 PopCap bought SpinTop Games of Vancouver, makers of Mystery P.I.",
    "PopCap also bought Chicago studio Retro64 in 2007.",
    "PopCap acquired Gastronaut Studios, the creators of Small Arms, in 2009.",
    "Plants vs. Zombies was first published by PopCap in May 2009.",
    "Zuma's Revenge! was released in 2009.",
    "Bejeweled Blitz arrived in 2009 and Bejeweled 3 in 2010.",
    "In 2011 PopCap started 4th and Battery, a label for edgier games.",
    "Electronic Arts announced it would acquire PopCap in July 2011.",
    "PopCap's home is Seattle, Washington."};
struct Painter {
  ImDrawList* draw;
  ImFont* font;
  float s;
  float Width(std::string_view t, float px) const {
    return font->CalcTextSizeA(px, FLT_MAX, 0, t.data(), t.data() + t.size()).x;
  }
  void Put(float x, float y, float px, ImU32 color, std::string_view t) const {
    guide_lang::AddText(*draw, font, px, {x, y}, color, t.data(), t.data() + t.size());
  }
};
inline constexpr ImU32 kText = IM_COL32(255, 236, 190, 255), kDim = IM_COL32(209, 176, 128, 255),
                       kPanel = IM_COL32(36, 12, 20, 245), kEdge = IM_COL32(209, 154, 79, 132);

inline constexpr ImU32 kGold = IM_COL32(255, 217, 133, 255), kCream = IM_COL32(255, 245, 223, 255),
                       kMuted = IM_COL32(225, 196, 156, 255);
inline void Panel(ImDrawList* draw, ImVec2 a, ImVec2 b, float round) {
  draw->AddRectFilled(a, b, kPanel, round);
  draw->AddRect(a, b, kEdge, round);
}

// What one player shows in their lobby square.
struct Look {
  unsigned level = 1, prestige = 0, nameplate = 0, frame = 0, flag = 0;  // prestige 11 is Master Prestige
};
inline bool SameName(std::string_view a, std::string_view b) {  // the game and the cards keep at most 15 letters
  a = a.substr(0, 15), b = b.substr(0, 15);
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
    return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
  });
}
// The lobby's four squares in the game's 1280x720 picture: each player's frame round their square, their nameplate
// behind their name, their rank bottom right and their country flag above it.
inline void DrawSpeaker(ImDrawList& draw, ImVec2 lo, float u) {  // 17 x 17 units
  const ImVec2 hi{lo.x + 17 * u, lo.y + 17 * u};
  draw.AddRectFilled(lo, hi, IM_COL32(14, 12, 24, 235), 4 * u);
  draw.AddRect(lo, hi, IM_COL32(110, 232, 120, 255), 4 * u, 0, 1.4f * u);
  const auto at = [&](float x, float y) { return ImVec2{lo.x + x * u, lo.y + y * u}; };
  draw.AddRectFilled(at(3, 6), at(5.5f, 11), IM_COL32_WHITE);
  const ImVec2 cone[]{at(5.5f, 6), at(9, 3), at(9, 14), at(5.5f, 11)};
  draw.AddConvexPolyFilled(cone, 4, IM_COL32_WHITE);
  for (const float radius : {2.5f, 5.0f}) {
    draw.PathArcTo(at(9.5f, 8.5f), radius * u, -0.85f, 0.85f, 8);
    draw.PathStroke(IM_COL32(110, 232, 120, 255), 0, 1.3f * u);
  }
}

inline void DrawLobby(ImFont* font, bool cosmetics, const std::array<std::string, 4>& seats) {
  const auto* view = ImGui::GetMainViewport();
  auto* draw = ImGui::GetBackgroundDrawList();
  const float k = std::min(view->Size.x / 1280.f, view->Size.y / 720.f);
  const auto at = [&](float x, float y) {
    return ImVec2{view->Pos.x + (view->Size.x - 1280 * k) / 2 + x * k, view->Pos.y + (view->Size.y - 720 * k) / 2 + y * k};
  };
  const auto record = career::Store().Snapshot();
  const auto account = rexglue_guide::live::Snapshot();
  const auto others = rexglue_guide::net::OtherPlayerCards();
  for (std::size_t seat = 0; seat < seats.size(); ++seat) {
    const auto& name = seats[seat];
    if (name.empty()) continue;
    static constexpr float kLeft[]{249, 453, 660, 866};  // of each square's name box
    const float left = kLeft[seat];
    Look look;
    bool known = false;
    if (account.signed_in && SameName(name, account.me.gamertag)) {
      look = {unsigned(record.level), unsigned(record.master ? career::kMaxPrestige + 1 : record.prestige),
              career::IndexOf(record.equipped[1]), career::IndexOf(record.equipped[2]), unsigned(record.flag)};
      known = true;
    } else {
      for (const auto& c : others)
        if (SameName(name, c.gamertag)) look = {c.level, c.prestige, c.nameplate, c.frame, c.flag}, known = true;
    }
    if (!known) continue;  // a player without the port: the game's own square
    if (cosmetics) {
      const auto& frame = career::AtIndex(career::Slot::kFrame, look.frame);
      art::Frame(draw, at(left - 13, 108), at(left + 180, 311), 10 * k, frame.id, frame.color, frame.accent);
      const auto& plate = career::AtIndex(career::Slot::kNameplate, look.nameplate);
      const ImVec2 from = at(left, 272), to = at(left + 166, 303);
      float name_px = 21 * k;
      auto name_size = font->CalcTextSizeA(name_px, FLT_MAX, 0, name.c_str());
      // A name too long to sit between the badges gets the whole plate: smaller down to a readable size, then narrower.
      const bool badges = name_size.x <= 122 * k;
      const float room = (badges ? 108.f : 156.f) * k;
      if (name_size.x > room) {
        name_px = std::max(15.5f * k, name_px * room / name_size.x);
        name_size = font->CalcTextSizeA(name_px, FLT_MAX, 0, name.c_str());
      }
      art::Plate(draw, from, to, plate.id, plate.color, plate.accent, badges);
      const float narrow = std::min(1.f, room / name_size.x), centre = (from.x + to.x) / 2;
      const int first = draw->VtxBuffer.Size;
      const ImVec2 middle{(from.x + to.x - name_size.x) / 2, (from.y + to.y - name_size.y) / 2};
      guide_lang::AddText(*draw, font, name_px, {middle.x + 1.5f * k, middle.y + 1.5f * k}, IM_COL32(0, 0, 0, 220), name.c_str());
      guide_lang::AddText(*draw, font, name_px, middle, IM_COL32_WHITE, name.c_str());
      for (int v = first; v < draw->VtxBuffer.Size; ++v)
        draw->VtxBuffer[v].pos.x = centre + (draw->VtxBuffer[v].pos.x - centre) * narrow;
      career::DrawFlag(draw, look.flag, at(left + 126, 200), 34 * k);
    }
    const bool master = look.prestige > unsigned(career::kMaxPrestige);
    const std::string text = master ? "Master"
        : (look.prestige ? "P" + std::to_string(look.prestige) + "  " : std::string()) + "Lv " + std::to_string(look.level);
    const float px = 17.f * k, high = 17 * k;
    const auto size = font->CalcTextSizeA(px, FLT_MAX, 0, text.c_str());
    const float half = std::max(high, size.x / 2 + 9 * k);
    const ImVec2 middle{std::min(at(left + 159, 0).x, at(left + 165, 0).x - half), at(0, 248).y};  // bottom right; the game's ping bars are top right
    draw->AddRectFilled({middle.x - half, middle.y - high}, {middle.x + half, middle.y + high}, kPanel, high);
    draw->AddRect({middle.x - half, middle.y - high}, {middle.x + half, middle.y + high},
                  master ? IM_COL32(160, 232, 255, 255) : kGold, high, 0, 2.5f * k);
    guide_lang::AddText(*draw, font, px, {middle.x - size.x / 2, middle.y - size.y / 2}, kCream, text.c_str());
  }
}

// UNO's ticker: history facts scrolling left, with a feedback reminder about once a minute.
inline void Ticker(const Painter& p, ImVec2 start, ImVec2 end, float scale, std::int64_t day) {
  struct Item { std::string_view label, text; float start, label_width, end; };
  static std::deque<Item> items;
  static float distance = 0, tail = 0;
  static double visible = 0, next_feedback = 60, last = -1;
  static std::size_t next = 0;
  static std::int64_t shown_day = -1;
  if (end.x - start.x < 240 * scale) return;
  if (shown_day != day) {
    shown_day = day;
    next = std::size_t(day) * 7;
    items.clear();
    distance = tail = 0;
  }
  // Timed by the system's clock: the overlay's own frame clock need not keep real time.
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  const double elapsed = now - last;
  last = now;
  if (elapsed > 0 && elapsed < 0.5) {
    visible += elapsed;
    distance += float(elapsed * 34);
  }
  constexpr float kSize = 11;
  const float px = kSize * scale, y = start.y + (end.y - start.y - px) / 2;
  constexpr std::string_view kTitle = "HEAVY WEAPON DAILY";
  const float label_x = start.x + 9 * scale, clip = label_x + p.Width(kTitle, px) + 11 * scale;
  const float width = (end.x - clip - 6 * scale) / scale;
  while (!items.empty() && items.front().end < distance) items.pop_front();
  while (tail < distance + width) {
    std::string_view label = "FACT", text;
    if (visible >= next_feedback) {
      label = "FEEDBACK";
      text = "Leave feedback on RecompLauncher or GitHub!";
      next_feedback += 60;
    } else {
      // A step of 7 walks all 30 facts before any repeats.
      text = kFacts[next % kFacts.size()];
      next += 7;
    }
    const float label_width = p.Width(label, kSize), item_end = tail + label_width + 8 + p.Width(text, kSize);
    items.push_back({label, text, tail, label_width, item_end});
    tail = item_end + 42;
  }
  Panel(p.draw, start, end, 5 * scale);
  p.Put(label_x, y, px, kGold, kTitle);
  p.draw->AddLine({clip - 5 * scale, start.y + 4 * scale}, {clip - 5 * scale, end.y - 4 * scale}, IM_COL32(209, 154, 79, 105));
  p.draw->PushClipRect({clip, start.y}, {end.x - 6 * scale, end.y}, true);
  // Text is snapped to whole pixels, which makes slow scrolling judder: move what was drawn by the rest.
  const auto slide = [&](float x, ImU32 color, std::string_view text) {
    const int first = p.draw->VtxBuffer.Size;
    p.Put(x, y, px, color, text);
    const float rest = x - std::trunc(x);
    for (int i = first; i < p.draw->VtxBuffer.Size; ++i) p.draw->VtxBuffer[i].pos.x += rest;
  };
  for (const auto& item : items) {
    const float x = clip + (item.start - distance) * scale;
    slide(x, kGold, item.label);
    slide(x + (item.label_width + 8) * scale, kCream, item.text);
  }
  p.draw->PopClipRect();
}

// A challenge card with a progress bar, its bottom edge at `bottom`. Returns its top.
inline float Challenge(const Painter& p, float left, float bottom, float width, float scale, const std::string& title,
                       std::string_view objective, const char* note, std::int64_t done, std::int64_t target) {
  const float pad = 7 * scale, gap = 3 * scale, title_px = 11 * scale, body_px = 10 * scale, wrap = width - 2 * pad;
  const auto tall = [&](float px, std::string_view t) {
    return p.font->CalcTextSizeA(px, FLT_MAX, wrap, t.data(), t.data() + t.size()).y;
  };
  const float height = 2 * pad + tall(title_px, title) + tall(body_px, objective) + tall(body_px, note) + body_px + 4 * gap;
  const ImVec2 start{left, bottom - height};
  Panel(p.draw, start, {left + width, bottom}, 5 * scale);
  const float x = start.x + pad;
  float y = start.y + pad;
  const auto line = [&](float px, ImU32 color, std::string_view t) {
    guide_lang::AddText(*p.draw, p.font, px, {x, y}, color, t.data(), t.data() + t.size(), wrap);
    y += tall(px, t) + gap;
  };
  line(title_px, kGold, title);
  line(body_px, kCream, objective);
  line(body_px, kMuted, note);
  y += gap;
  target = std::max<std::int64_t>(target, 1);
  done = std::clamp<std::int64_t>(done, 0, target);
  const auto count = std::to_string(done) + "/" + std::to_string(target);
  const float count_x = left + width - pad - p.Width(count, body_px);
  const float bar_end = count_x - 6 * scale, bar_y = y + 3 * scale;
  if (bar_end > x) {
    p.draw->AddRectFilled({x, bar_y}, {bar_end, bar_y + 4 * scale}, IM_COL32(80, 48, 49, 255), 2 * scale);
    if (done) p.draw->AddRectFilled({x, bar_y}, {x + (bar_end - x) * float(done) / float(target), bar_y + 4 * scale}, kGold, 2 * scale);
  }
  p.Put(count_x, y, body_px, kGold, count);
  return start.y;
}

// Where the game's 16:9 picture sits in the window. Everything we draw stays inside it, never in the bars.
struct PictureRect { ImVec2 pos, size; };
inline PictureRect Picture() {
  const auto* view = ImGui::GetMainViewport();
  const float k = std::min(view->Size.x / 1280.f, view->Size.y / 720.f);
  const ImVec2 size{1280 * k, 720 * k};
  return {{view->Pos.x + (view->Size.x - size.x) / 2, view->Pos.y + (view->Size.y - size.y) / 2}, size};
}

// Outside the lobby: who is talking, down the left of the picture.
inline void DrawTalkers(ImFont* font) {
  const auto picture = Picture();
  const float k = picture.size.y / 720.f;
  auto* draw = ImGui::GetForegroundDrawList();
  const auto account = rexglue_guide::live::Snapshot();
  float y = picture.pos.y + picture.size.y * .42f;
  const auto row = [&](std::uint64_t xuid, const std::string& name) {
    if (!rexglue_guide::net::UnoTalking(xuid)) return;
    const float x = picture.pos.x + 12 * k;
    DrawSpeaker(*draw, {x, y}, 1.4f * k);
    guide_lang::AddText(*draw, font, 19 * k, {x + 31 * k, y + 3.5f * k}, IM_COL32(0, 0, 0, 230), name.c_str());
    guide_lang::AddText(*draw, font, 19 * k, {x + 30 * k, y + 2.5f * k}, IM_COL32_WHITE, name.c_str());
    y += 30 * k;
  };
  if (account.signed_in) row(0, account.me.gamertag);
  for (const auto& c : rexglue_guide::net::OtherPlayerCards()) row(c.xuid, c.gamertag);
}


struct Parts { bool ticker, challenges, matches, credits, back_bar; };
inline void Draw(ImFont* font, float clock_width, const Parts& show) {
  const auto picture = Picture();
  auto* draw = ImGui::GetBackgroundDrawList();
  const float left = picture.pos.x, top = picture.pos.y;
  const float right = left + picture.size.x, bottom = top + picture.size.y;
  // The clock's scale, size and height, so the ticker lines up with it.
  const float hud = std::clamp(picture.size.y / 540.f, 0.3f, 4.f);
  const Painter p{draw, font, hud};
  const auto today = career::Now();
  const float bar = 0.85f * hud;  // the clock's smaller scale
  // Up to the clock, or to the screen's edge when both clock and FPS are hidden.
  const float ticker_end = right - 16 * bar - (clock_width > 0 ? clock_width + 8 * bar : 0);
  if (show.ticker) Ticker(p, {left + 16 * bar, top + 10 * bar}, {ticker_end, top + 10 * bar + 21 * bar}, bar, today.day);

  // Information panel, laid out as in Full Auto (matches, welcome with the bug-report line, then the credits
  // under a rule), but in the bottom-left corner.
  const float viewport_scale = std::clamp(std::min(picture.size.y / 1080.f, picture.size.x / 1920.f), 0.25f, 3.f);
  const float scale = 0.9f * 0.72f * 1.2f * 1.2f * 1.2f * viewport_scale;  // 10% under Full Auto's size
  const float margin = 24 * viewport_scale, pad = 13 * scale, gap = 7 * scale, width = 426 * scale;
  const float px = 18 * scale, wrap = width - 2 * pad;
  ImFont* const regular = rexglue_guide::ui::Regular() ? rexglue_guide::ui::Regular() : font;
  ImFont* const semibold = rexglue_guide::ui::Semibold() ? rexglue_guide::ui::Semibold() : font;
  const auto account = rexglue_guide::GetOnlineActivity();
  // Challenges and Active Matches follow the chosen language; the welcome, credits and ticker stay English.
  using guide_lang::Trs;
  const std::string matches = account.matches ? Trs("Active Matches: " + std::to_string(*account.matches))
      : Trs("Active Matches: {}").substr(0, Trs("Active Matches: {}").find("{}")) +
        Trs(account.signed_in ? "Unavailable" : "Not Signed In");
  const std::string welcome = std::string(kWelcome) + " " + kIssueReportLine + (today.holiday() ? "\nHappy Holidays!" : "");
  struct Line { std::string text; ImFont* font; ImU32 color; bool divider = false; };
  std::vector<Line> lines;
  if (show.matches) lines.push_back({matches, semibold, kGold});
  if (show.credits) {
    lines.push_back({welcome, regular, kCream});
    lines.push_back({kCreator, semibold, kGold, true});
    lines.push_back({kThanks, regular, kMuted});
  }
  const auto tall = [&](const Line& l) { return l.font->CalcTextSizeA(px, FLT_MAX, wrap, l.text.c_str()).y; };
  float height = lines.empty() ? 0 : 2 * pad + gap * float(lines.size() - 1);
  for (const auto& l : lines) height += tall(l);
  // Above the game's BACK bar on the screens that have one.
  const float base = show.back_bar ? std::min(bottom - margin, picture.pos.y + picture.size.y * 0.855f) : bottom - margin;
  const ImVec2 start{left + margin, base - height}, end{left + margin + width, base};
  if (!lines.empty()) Panel(draw, start, end, 9 * scale);
  float y = start.y + pad;
  for (const auto& l : lines) {
    if (l.divider) draw->AddLine({start.x + pad, y - gap / 2}, {end.x - pad, y - gap / 2}, IM_COL32(167, 112, 65, 130));
    guide_lang::AddText(*draw, l.font, px, {start.x + pad, y}, l.color, l.text.c_str(), nullptr, wrap);
    y += tall(l) + gap;
  }

  // Challenges above it: a running weekend challenge, then the season's.
  if (!show.challenges) return;
  const auto record = career::Store().Snapshot();
  const float small = 0.9f * hud, card = 136 * small;  // the cards are 10% smaller too
  float edge = lines.empty() ? end.y : start.y - gap;
  const auto progress = [](const career::Goal& g, const career::Tally& t) {
    return g.missions ? std::pair<std::int64_t, std::int64_t>{t.missions, g.missions}
         : g.games ? std::pair<std::int64_t, std::int64_t>{t.games, g.games}
                   : std::pair<std::int64_t, std::int64_t>{t.points, g.points};
  };
  if (today.weekend_window()) {
    const auto& goal = career::WeekendGoal(today);
    const bool current = record.weekend_id == today.weekend_id();
    const auto [done, target] = progress(goal, current ? record.weekend : career::Tally{});
    edge = Challenge(p, start.x, edge, card, small, Trs("Weekend Challenge"), Trs(goal.text),
                     Trs(current && record.weekend_done ? "Complete" : "Live now, until midnight").c_str(), done, target) - 5 * hud;
  }
  {
    const auto& goal = career::SeasonGoal(today);
    const bool current = record.season_id == today.season_id();
    const auto [done, target] = progress(goal, current ? record.season : career::Tally{});
    // The goal reads "Winter: score ...": the season names the card.
    const std::string whole = Trs(goal.text);
    const auto english = goal.text.substr(0, goal.text.find(": "));
    const auto colon = whole.find(':');
    std::string objective(whole.substr(whole.find_first_not_of(": ", colon)));
    if (!objective.empty()) objective[0] = char(std::toupper(static_cast<unsigned char>(objective[0])));
    const auto title = Trs(std::string(english) + " Challenge " + std::to_string(today.season_id() / 4));
    const float top = Challenge(p, start.x, edge, card, small, title, objective,
              Trs(current && record.season_done ? "Reward unlocked" : "Unlock: Seasonal reward").c_str(), done, target);
    // As UNO: pointing at the season's card says how long it runs.
    if (!rexglue_guide::IsOpen() && ImGui::IsMouseHoveringRect({start.x, top}, {start.x + card, edge}, false)) {
      static constexpr const char* kDates[]{"March 1 to May 31", "June 1 to August 31", "September 1 to November 30",
                                            "December 1 to the end of February"};
      const auto dates = Trs(kDates[std::size_t(today.season())]), reward = Trs("Unlock a seasonal reward.");
      ImGui::PushFont(rexglue_guide::ui::Regular() ? rexglue_guide::ui::Regular() : font, 11 * small);
      ImGui::SetTooltip("%s\n%s", dates.c_str(), reward.c_str());
      ImGui::PopFont();
    }
  }
}
}  // namespace heavy_weapon::menu_overlay
