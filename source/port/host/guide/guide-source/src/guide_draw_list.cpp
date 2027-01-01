// Drawing a page's contents: rows, the gamer card and the gamerpic grid.

#include "../lang/guide_text.h"
#include "../lang/guide_lang.h"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "uno_name_filter.h"
#include "uno_public_profile.h"
#include "uno_name_filter.h"
#include "guide_dialog.h"
#include "imgui.h"
#include "live_stats.h"

#include "uno_gamer_zone.h"

namespace rexglue_guide {

using namespace ui;
using assets::Sound;

namespace {

// Small caps no wider than max_width, cut short with "..." if need be.
std::string FitCaps(std::string text, float max_width) {
  if (CapsWidth(Semibold(), Px(14), text, Px(1.2f)) <= max_width) return text;
  while (text.size() > 1 && CapsWidth(Semibold(), Px(14), text + "...", Px(1.2f)) > max_width) {
    text.pop_back();
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();  // whole UTF-8 characters
  }
  return text + "...";
}

}  // namespace

void GuideDialog::DrawList(ImDrawList* dl, ImVec2 l0, ImVec2 l1, float a) {
  DrawList(dl, list_, Stack(), l0, l1, a, slide_);
}

float GuideDialog::RowHeight(const Row& row, float width) const {
  if (!row.tabs.empty()) return 0;
  if (row.header) return Px(44);
  if (!row.text.empty()) return Regular()->CalcTextSizeA(Px(22), FLT_MAX, width - Px(36), guide_lang::Trs(row.text).c_str()).y + Px(14);
  if (row.picture_aspect > 0.0f) {
    const float h = (width - Px(36)) / row.picture_aspect;
    return (row.picture_height > 0.0f ? std::min(h, Px(row.picture_height)) : h) + Px(12);
  }
  if (row.progress) return Px(76);
  return row.sub.empty() ? Px(56) : Px(72);
}

void GuideDialog::DrawList(ImDrawList* dl, ListView& v, std::vector<Page>& stack, ImVec2 l0, ImVec2 l1, float a,
                           float slide) {
  Page& page = stack.back();
  v.row_hits.clear();
  v.tab_hits.clear();
  v.slider_hits.clear();
  v.inner_hits.clear();
  grid_cells_.clear();
  v.scroll_bar = {};  // (a grid or gallery page has none)
  // Pictures download only once the page stops moving (a list scrolled
  // through would want each row's on the way); until then, what's here.
  if (ImGui::GetIO().MouseWheel != 0.0f) last_wheel_ = time_;
  allow_downloads_ = true;
  const float slide_x = slide * Px(60);
  const float ca = a * (1.0f - std::min(1.0f, std::abs(slide)) * 0.9f);
  dl->PushClipRect(l0, l1, true);

  float y = l0.y;
  if (!v.rows.empty() && !v.rows.front().tabs.empty()) {
    const auto& row = v.rows.front();
    const float width = (l1.x - l0.x - Px(26)) / float(row.tabs.size());
    for (int i = 0; i < int(row.tabs.size()); ++i) {
      const ImVec2 lo{l0.x + Px(13) + i * width, y + Px(3)};
      const ImVec2 hi{lo.x + width - Px(4), lo.y + Px(36)};
      v.tab_hits.push_back({lo, hi});
      const bool selected = row.tab_index == i;
      dl->AddRectFilled(lo, hi, WithAlpha(selected ? color::kGreen : IM_COL32(27, 35, 47, 255), ca), Px(5));
      if (selected && page.tab_focus) dl->AddRect(lo, hi, WithAlpha(color::kText, ca), Px(5), 0, Px(3));
      TextFit(dl, Semibold(), Px(18), {lo.x + Px(8), lo.y + Px(7)}, WithAlpha(color::kText, ca),
              row.tabs[i], width - Px(17));
    }
    y += Px(48);
  }
  if (stack.size() > 1) {
    Text(dl, Light(), Px(30), ImVec2(l0.x + Px(14) + slide_x, y), WithAlpha(color::kText, ca), page.title);
    y += Px(46);
  }
  if (page.kind == PageKind::kGamercard) y = DrawGamercard(dl, ImVec2(l0.x + slide_x, y), l1.x, page, ca);
  if (page.kind == PageKind::kColorEditor) {
    y = DrawColorPreview(dl, ImVec2(l0.x + slide_x, y), l1.x, std::atoi(page.arg.c_str()), ca);
  }
  if (page.kind == PageKind::kAchievements) {
    const std::string summary = AchievementSummary();
    if (!summary.empty()) {
      Caps(dl, Semibold(), Px(14), ImVec2(l0.x + Px(16) + slide_x, y), WithAlpha(color::kTextDim, ca),
           summary + " unlocked", Px(1.2f));
      y += Px(28);
    }
  }
  if (page.kind == PageKind::kCompare) {
    // Over the rows' two columns: you, then them, with each one's score.
    const size_t bar = page.arg.find('|');
    const std::string them = page.arg.substr(0, bar);
    const float column = Px(86), right = l1.x + slide_x - Px(18), size = Px(44);
    for (int i = 0; i < 2; ++i) {
      const float cx = right - column * (1.5f - float(i));
      const int pic = i == 0 ? backend_->me().gamerpic : GamerpicOf(them);
      if (pic >= 0) {
        Image(dl, textures_.Gamerpic(pic), ImVec2(cx - size / 2, y), ImVec2(cx + size / 2, y + size),
              WithAlpha(color::kWhite, ca), Px(4));
      }
      const std::string score = std::to_string(compare_score_[i]) + " G";
      Text(dl, Regular(), Px(18), ImVec2(cx - Measure(Regular(), Px(18), score).x / 2, y + size + Px(2)),
           WithAlpha(color::kTextDim, ca), score);
    }
    TextFit(dl, Semibold(), Px(20), ImVec2(l0.x + Px(16) + slide_x, y + Px(20)), WithAlpha(color::kText, ca), them,
            l1.x - l0.x - column * 2 - Px(40));
    y += size + Px(30);
  }
  if (page.kind == PageKind::kPlayerGame) {
    const std::string summary = PlayerGameSummary(page);
    if (!summary.empty()) {
      Caps(dl, Semibold(), Px(14), ImVec2(l0.x + Px(16) + slide_x, y), WithAlpha(color::kTextDim, ca), summary, Px(1.2f));
      y += Px(28);
    }
  }
  if (page.kind == PageKind::kLeaderboard) {
    const uint32_t total = stats::TopRows(uint32_t(std::strtoul(page.arg.c_str(), nullptr, 10))).total;
    if (total) {
      Caps(dl, Semibold(), Px(14), ImVec2(l0.x + Px(16) + slide_x, y), WithAlpha(color::kTextDim, ca),
           std::to_string(total) + (total == 1 ? " player" : " players"), Px(1.2f));
      y += Px(28);
    }
  }
  if (page.kind == PageKind::kThemes) {
    DrawThemeGallery(dl, ImVec2(l0.x + Px(14) + slide_x, y + Px(8)), l1, page, ca);
    dl->PopClipRect();
    return;
  }
  if (page.kind == PageKind::kGamerpics || page.kind == PageKind::kGamerpicGame) {
    DrawGamerpicGrid(dl, ImVec2(l0.x + Px(14) + slide_x, y + Px(6)), l1.y, page, ca);
    dl->PopClipRect();
    return;
  }

  // Row heights, then scroll so the selection stays in view. Lists rows share
  // what the others leave of the view.
  const float view = l1.y - y;
  std::vector<float> heights;
  float fixed = 0.0f;
  int fills = 0;
  for (const Row& r : v.rows) {
    heights.push_back(r.lists ? 0.0f : RowHeight(r, l1.x - l0.x));
    fixed += heights.back();
    fills += r.lists ? 1 : 0;
  }
  float total = fixed;
  for (size_t i = 0; i < v.rows.size(); ++i) {
    if (!v.rows[i].lists) continue;
    heights[i] = std::max(Px(260), (view - fixed) / float(fills));
    total += heights[i];
  }
  float sel_top = 0.0f;
  for (int i = 0; i < page.selected && i < int(heights.size()); ++i) sel_top += heights[i];
  const float sel_h = page.selected < int(heights.size()) ? heights[page.selected] : 0.0f;
  float follow = page.scroll;
  if (sel_top < follow) follow = sel_top;
  if (sel_top + sel_h > follow + view) follow = sel_top + sel_h - view;
  const float target = ScrollTowards(page, follow, total - view);
  allow_downloads_ = !v.dragging_scroll && time_ - last_wheel_ > 0.25f && std::abs(target - page.scroll) < Px(4);
  if (page.free_scroll && !heights.empty() && (sel_top < target - 1.0f || sel_top + sel_h > target + view + 1.0f)) {
    // Scrolled off by the mouse: the selection moves to the nearest row on
    // screen, so pad and keys go on from what's shown.
    float top = 0.0f;
    int first = -1, last = -1;
    for (int i = 0; i < int(heights.size()); ++i) {
      if (v.rows[size_t(i)].Selectable() && top >= target - 1.0f && top + heights[i] <= target + view + 1.0f) {
        if (first < 0) first = i;
        last = i;
      }
      top += heights[i];
    }
    if (first >= 0) page.selected = sel_top < target ? first : last;
  }

  // Rows scroll under the page's title and header, not over them.
  dl->PushClipRect(ImVec2(l0.x, y), l1, true);
  float ry = y - page.scroll;
  for (size_t i = 0; i < v.rows.size(); ++i) {
    const Row& row = v.rows[i];
    const ImVec2 r0(l0.x + slide_x, ry), r1(l1.x + slide_x, ry + heights[i] - Px(2));
    v.row_hits.push_back({ImVec2(r0.x, std::max(r0.y, y)), ImVec2(r1.x, std::min(r1.y, l1.y))});
    std::pair<ImVec2, ImVec2> slider{};
    if (row.Inner()) DrawInnerRow(dl, v, page, int(i), r0, r1, int(i) == page.selected && !page.tab_focus, ca);
    else if (row.tabs.empty()) DrawRow(dl, row, r0, r1, int(i) == page.selected && !page.tab_focus, ca, &slider);
    v.slider_hits.push_back(slider);
    if (!row.hint.empty() && ca > 0.9f) {
      const auto& hit = v.row_hits.back();
      if (hit.first.y < hit.second.y && ImGui::IsMouseHoveringRect(hit.first, hit.second, false)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + Px(450));
        ImGui::TextUnformatted(row.hint.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
      }
    }
    ry += heights[i];
  }
  v.scroll_bar = {};
  v.scroll_down_hit = {};
  if (total > view) {
    // Scroll bar: its knob is dragged with the mouse (HandleInput), the track
    // clicked to jump.
    const float bar_w = Px(8);
    const float bar_h = std::max(Px(40), view * view / total);
    const float bar_y = y + (view - bar_h) * std::clamp(page.scroll / (total - view), 0.0f, 1.0f);
    const ImVec2 t0(l1.x - bar_w, y), t1(l1.x, l1.y);
    v.scroll_bar = {.hit0 = ImVec2(t0.x - Px(14), t0.y), .hit1 = ImVec2(t1.x + Px(6), t1.y), .top = y,
                   .bottom = l1.y, .knob_y = bar_y, .knob_h = bar_h, .max = total - view, .shown = true};
    const bool hot = v.dragging_scroll || ImGui::IsMouseHoveringRect(v.scroll_bar.hit0, v.scroll_bar.hit1, false);
    dl->AddRectFilled(t0, t1, WithAlpha(IM_COL32(0, 0, 0, 40), ca), bar_w * 0.5f);
    dl->AddRectFilled(ImVec2(t0.x, bar_y), ImVec2(t1.x, bar_y + bar_h),
                      WithAlpha(hot ? color::kGreenLight : color::kTextDim, ca * (hot ? 1.0f : 0.7f)), bar_w * 0.5f);
    if (page.kind == PageKind::kLeaderboard) {
      const ImVec2 lo(l1.x - Px(29), l1.y - Px(33)), hi(l1.x - Px(2), l1.y - Px(2));
      v.scroll_down_hit = {lo, hi};
      dl->AddRectFilled(lo, hi, WithAlpha(color::kBlade, ca), Px(4));
      const float mid = (lo.x + hi.x) * 0.5f;
      dl->AddTriangleFilled(ImVec2(mid - Px(7), lo.y + Px(12)), ImVec2(mid + Px(7), lo.y + Px(12)),
                            ImVec2(mid, lo.y + Px(20)), WithAlpha(color::kText, ca));
    }
    if (v.dragging_scroll && page.kind == PageKind::kGamerpicGames) {
      // Where in the alphabet: the first game in view's initial.
      float top = 0.0f;
      std::string letter;
      for (size_t i = 0; i < v.rows.size(); ++i, top += heights[i - 1]) {
        if (top + heights[i] * 0.5f < page.scroll || i == 0 || !v.rows[i].sub.empty() /* pinned: playing now, the dashboard */ || v.rows[i].label.empty()) continue;
        const unsigned char c = static_cast<unsigned char>(v.rows[i].label[0]);
        letter = std::isalpha(c) ? std::string(1, char(std::toupper(c))) : "#";
        break;
      }
      if (!letter.empty()) {
        const float s = Px(64);
        const ImVec2 b0(t0.x - Px(22) - s, bar_y + bar_h * 0.5f - s * 0.5f), b1(b0.x + s, b0.y + s);
        dl->PushClipRect(ImVec2(0, 0), display_, false);
        dl->AddRectFilled(b0, b1, WithAlpha(color::kGreen, ca), Px(10));
        const ImVec2 ls = Measure(Semibold(), Px(38), letter);
        Text(dl, Semibold(), Px(38), ImVec2((b0.x + b1.x - ls.x) * 0.5f, (b0.y + b1.y - ls.y) * 0.5f),
             WithAlpha(color::kWhite, ca), letter);
        dl->PopClipRect();
      }
    }
  }
  dl->PopClipRect();
  dl->PopClipRect();
  int preview_index = page.selected;
  for (size_t i = 0; i < v.row_hits.size(); ++i) {
    const auto& hit = v.row_hits[i];
    if (v.rows[i].preview && hit.first.y < hit.second.y &&
        ImGui::IsMouseHoveringRect(hit.first, hit.second, false)) preview_index = int(i);
  }
  if (ca > 0.86f && preview_index >= 0 && preview_index < int(v.rows.size())) {
    const auto& row = v.rows[preview_index];
    const float available = display_.x - l1.x - Px(34);
    const float width = std::min(Px(320), available);
    if (row.preview && width >= Px(210)) {
      const ImVec2 start{l1.x + Px(20), l0.y};
      const ImVec2 end{start.x + width, start.y + Px(292)};
      dl->AddRectFilled(start, end, IM_COL32(26, 31, 43, 249), Px(10));
      dl->AddRect(start, end, IM_COL32(108, 127, 148, 230), Px(10));
      Text(dl, Semibold(), Px(20), {start.x + Px(15), start.y + Px(14)}, color::kText, "Preview");
      TextFit(dl, Regular(), Px(18), {start.x + Px(15), start.y + Px(44)}, color::kTextDim,
              row.label, width - Px(30));
      const float size = std::min(width - Px(28), Px(210));
      dl->PushClipRect(start, end, true);
      row.preview(textures_, *dl, start.x + (width - size) / 2, start.y + Px(69), size, true);
      dl->PopClipRect();
      if (row.disabled) {
        Text(dl, Semibold(), Px(16), {start.x + Px(15), end.y - Px(28)}, color::kTextDim, "Locked");
      }
    }
  }
}

void GuideDialog::DrawRow(ImDrawList* dl, const Row& row, ImVec2 r0, ImVec2 r1, bool selected, float a,
                          std::pair<ImVec2, ImVec2>* slider) {
  // Rows that aren't picked.
  if (row.header) {
    Caps(dl, Semibold(), Px(14), ImVec2(r0.x + Px(18), r1.y - Px(24)), WithAlpha(color::kTextDim, a), row.label, Px(1.2f));
    return;
  }
  if (!row.text.empty()) {
    guide_lang::AddText(*dl, Regular(), Px(22), ImVec2(r0.x + Px(18), r0.y + Px(6)), WithAlpha(row.text_color.value_or(color::kTextDim), a),
                guide_lang::Trs(row.text).c_str(), nullptr, r1.x - r0.x - Px(36));
    return;
  }
  if (row.picture_aspect > 0.0f) {
    // As big as fits, keeping its shape, in the middle.
    const float w = r1.x - r0.x - Px(36), h = r1.y - r0.y - Px(10);
    const float pw = std::min(w, h * row.picture_aspect), ph = pw / row.picture_aspect;
    const ImVec2 i0(std::floor(r0.x + Px(18) + (w - pw) * 0.5f), r0.y + Px(4)), i1(i0.x + pw, i0.y + ph);
    if (row.picture) Image(dl, row.picture, i0, i1, WithAlpha(color::kWhite, a), Px(6));
    else dl->AddRectFilled(i0, i1, WithAlpha(IM_COL32(0, 0, 0, 90), a), Px(6));
    return;
  }
  if (row.progress) {
    const float x0 = r0.x + Px(18), x1 = r1.x - Px(18);
    float label_w = x1 - x0;
    if (!row.detail.empty()) {
      const std::string detail = FitCaps(row.detail, (x1 - x0) * 0.5f);
      const float dw = CapsWidth(Semibold(), Px(14), detail, Px(1.2f));
      Caps(dl, Semibold(), Px(14), ImVec2(x1 - dw, r0.y + Px(18)), WithAlpha(color::kTextDim, a), detail, Px(1.2f));
      label_w -= dw + Px(18);
    }
    TextFit(dl, Regular(), Px(26), ImVec2(x0, r0.y + Px(8)), WithAlpha(color::kText, a), row.label, label_w);
    // The track, and how much is done along it; unknown, a quarter of it sweeping across.
    const float bh = Px(10), by = r1.y - Px(24);
    dl->AddRectFilled(ImVec2(x0, by), ImVec2(x1, by + bh), WithAlpha(color::kTextDim, a * 0.35f), bh * 0.5f);
    float f0 = 0.0f, f1 = std::clamp(*row.progress, 0.0f, 1.0f);
    if (*row.progress < 0.0f) {
      const float sweep = std::fmod(time_ * 0.6f, 1.0f) * 1.25f - 0.25f;
      f0 = std::max(sweep, 0.0f);
      f1 = std::min(sweep + 0.25f, 1.0f);
    }
    if (f1 > f0) dl->AddRectFilled(ImVec2(x0 + (x1 - x0) * f0, by), ImVec2(x0 + (x1 - x0) * f1, by + bh), WithAlpha(color::kGreen, a), bh * 0.5f);
    return;
  }
  const bool locked_reward = row.disabled && !row.hint.empty();
  if (selected) {
    const auto highlight = locked_reward ? IM_COL32(64, 70, 77, 255) : color::kGreen;
    dl->AddRectFilled(r0, r1, WithAlpha(highlight, a), Px(6));
    dl->AddRectFilledMultiColor(r0, ImVec2(r1.x, (r0.y + r1.y) * 0.5f), WithAlpha(IM_COL32(255, 255, 255, 26), a),
                                WithAlpha(IM_COL32(255, 255, 255, 26), a), 0, 0);
  }
  const ImU32 text = WithAlpha(row.disabled ? color::kTextDim : color::kText, a);
  const ImU32 dim = WithAlpha(selected && !locked_reward ? color::kSelectedSub : color::kTextDim, a);
  float x = r0.x + Px(18);
  const float h = r1.y - r0.y;
  const float cy = (r0.y + r1.y) * 0.5f;

  if (row.swatch) {
    const float s = Px(30);
    dl->AddRectFilled(ImVec2(x, cy - s * 0.5f), ImVec2(x + s, cy + s * 0.5f), WithAlpha(*row.swatch, a), Px(6));
    dl->AddRect(ImVec2(x, cy - s * 0.5f), ImVec2(x + s, cy + s * 0.5f), WithAlpha(IM_COL32(255, 255, 255, 90), a),
                Px(6), 0, Px(1.5f));
    x += s + Px(16);
  } else if (row.preview) {
    const float size = Px(42);
    if (r1.y >= dl->GetClipRectMin().y && r0.y <= dl->GetClipRectMax().y) {
      const int first = dl->VtxBuffer.Size;
      row.preview(textures_, *dl, x, cy - size / 2, size, false);
      for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        dl->VtxBuffer[i].col = WithAlpha(dl->VtxBuffer[i].col, a * (row.disabled ? 0.48f : 1.0f));
      }
    }
    x += size + Px(12);
  } else if (row.gamerpic >= 0 || row.icon || row.lazy_icon) {
    const float s = row.sub.empty() ? (row.gamerpic >= 0 ? Px(36) : Px(42)) : Px(52);
    const ImVec2 i0(x, cy - s * 0.5f), i1(x + s, cy + s * 0.5f);
    const bool on_screen = r1.y >= dl->GetClipRectMin().y && r0.y <= dl->GetClipRectMax().y;
    bool loading = false;
    const ui::ImageRef tex = row.gamerpic >= 0 ? textures_.Gamerpic(row.gamerpic)
                            : row.icon        ? row.icon
                            : on_screen       ? row.lazy_icon(&loading)
                                              : ui::ImageRef(0);
    if (!tex && loading) Spinner(dl, ImVec2((i0.x + i1.x) * 0.5f, cy), s * 0.28f, time_, WithAlpha(color::kGreenLight, a));
    const ImU32 tint = row.icon_dim ? WithAlpha(IM_COL32(150, 150, 150, 255), a) : WithAlpha(color::kWhite, a);
    Image(dl, tex, i0, i1, tint, row.gamerpic >= 0 ? Px(4) : 0.0f);
    x += s + Px(16);
  }
  // Right side: avatars, glyph, detail.
  float right = r1.x - Px(18);
  for (auto it = row.avatars.rbegin(); it != row.avatars.rend(); ++it) {
    const float s = Px(34);
    Image(dl, textures_.Gamerpic(*it), ImVec2(right - s, cy - s * 0.5f), ImVec2(right, cy + s * 0.5f),
          WithAlpha(color::kWhite, a), s * 0.5f);
    right -= s - Px(8);
  }
  if (!row.avatars.empty()) right -= Px(18);
  if (row.compare) {
    // Their column on the right, yours before it: a trophy, or a dash.
    const float column = Px(86);
    for (const bool has : {row.compare->second, row.compare->first}) {
      const float cx = right - column * 0.5f;
      if (has) {
        DrawGlyph(dl, Glyph::kTrophy, ImVec2(cx, cy), Px(34), WithAlpha(IM_COL32(255, 209, 90, 255), a));
      } else {
        dl->AddRectFilled(ImVec2(cx - Px(9), cy - Px(2)), ImVec2(cx + Px(9), cy + Px(2)), dim);
      }
      right -= column;
    }
  }
  if (row.slider) {
    // Track, the filled part, and a knob at the value.
    const float w = Px(220), bh = Px(8);
    const ImVec2 b0(right - w, cy - bh * 0.5f), b1(right, cy + bh * 0.5f);
    const ImU32 fill = WithAlpha(selected ? color::kWhite : color::kGreen, a);
    dl->AddRectFilled(b0, b1, WithAlpha(selected ? color::kWhite : color::kTextDim, a * 0.35f), bh * 0.5f);
    const float fx = b0.x + w * std::clamp(*row.slider, 0.0f, 1.0f);
    dl->AddRectFilled(b0, ImVec2(fx, b1.y), fill, bh * 0.5f);
    dl->AddCircleFilled(ImVec2(fx, cy), Px(11), fill, 20);
    if (slider) *slider = {ImVec2(b0.x - Px(12), r0.y), ImVec2(b1.x + Px(12), r1.y)};
    right -= w + Px(28);
  }
  if (row.toggle) {
    // A switch: the knob to the right and the track filled when it's on.
    const bool on = *row.toggle;
    const float tw = Px(56), th = Px(30);
    const ImVec2 t0(right - tw, cy - th * 0.5f), t1(right, cy + th * 0.5f);
    const ImU32 track = selected ? color::kWhite : on ? color::kGreen : color::kTextDim;
    dl->AddRectFilled(t0, t1, WithAlpha(track, a * (on ? 1.0f : 0.35f)), th * 0.5f);
    const ImVec2 knob(on ? t1.x - th * 0.5f : t0.x + th * 0.5f, cy);
    dl->AddCircleFilled(knob, th * 0.5f - Px(4), WithAlpha(on && selected ? color::kGreen : color::kWhite, a), 20);
    right -= tw + Px(18);
  }
  if (row.gold_star) {
    const float cx = right - Px(15);
    const ImU32 gold = WithAlpha(IM_COL32(255, 209, 90, 255), a);
    for (int i = 0; i < 10; ++i) {
      const float t0 = -1.5707963f + float(i) * 0.62831853f;
      const float t1 = t0 + 0.62831853f;
      const float r0 = Px(i % 2 ? 5.4f : 12.0f);
      const float r1 = Px(i % 2 ? 12.0f : 5.4f);
      dl->AddTriangleFilled(ImVec2(cx, cy), ImVec2(cx + r0 * std::cos(t0), cy + r0 * std::sin(t0)),
                            ImVec2(cx + r1 * std::cos(t1), cy + r1 * std::sin(t1)), gold);
    }
    right -= Px(35);
  }
  if (row.glyph) {
    DrawGlyph(dl, *row.glyph, ImVec2(right - Px(16), cy), Px(32), text);
    right -= Px(44);
  }
  if (row.unread) {
    dl->AddCircleFilled(ImVec2(right - Px(6), cy), Px(5), WithAlpha(selected ? color::kWhite : color::kGreenLight, a));
    right -= Px(20);
  }
  if (!row.detail.empty()) {
    // (At most half the row, so the label shows.)
    const float arrow = Px(6);
    const std::string detail = FitCaps(row.detail, (r1.x - r0.x) * 0.5f);
    const float dw = CapsWidth(Semibold(), Px(14), detail, Px(1.2f));
    if (row.step) {
      // Arrows either side: left and right change it.
      const ImU32 col = WithAlpha(selected ? color::kWhite : color::kTextDim, a);
      dl->AddTriangleFilled(ImVec2(right - arrow, cy - arrow), ImVec2(right - arrow, cy + arrow), ImVec2(right, cy), col);
      right -= arrow + Px(10);
      const float lx = right - dw - Px(10);
      dl->AddTriangleFilled(ImVec2(lx, cy - arrow), ImVec2(lx, cy + arrow), ImVec2(lx - arrow, cy), col);
    }
    Caps(dl, Semibold(), Px(14), ImVec2(right - dw, cy - Px(8)), dim, detail, Px(1.2f));
    right -= dw + Px(18) + (row.step ? arrow + Px(10) : 0.0f);
  }

  const float max_w = right - x;
  if (row.sub.empty()) {
    TextFit(dl, Regular(), Px(30), ImVec2(x, cy - Px(19)), text, row.label, max_w);
  } else {
    TextFit(dl, Regular(), Px(27), ImVec2(x, r0.y + h * 0.5f - Px(29)), text, row.label, max_w);
    TextFit(dl, Regular(), Px(19), ImVec2(x, r0.y + h * 0.5f + Px(4)), dim, row.sub, max_w);
  }
}

float GuideDialog::DrawColorPreview(ImDrawList* dl, ImVec2 pos, float right, int element, float a) {
  if (!draft_) return pos.y;
  const ImU32 color = draft_->theme.palette(draft_->dark).colors[std::clamp(element, 0, int(themes::kElementCount) - 1)];
  const ImVec2 c0(pos.x + Px(14), pos.y), c1(right - Px(4), pos.y + Px(84));
  // On a checkerboard, so its opacity shows.
  dl->PushClipRect(c0, c1, true);
  const float cell = Px(14);
  for (int row = 0; c0.y + row * cell < c1.y; ++row) {
    for (int col = 0; c0.x + col * cell < c1.x; ++col) {
      const ImVec2 p(c0.x + col * cell, c0.y + row * cell);
      const ImU32 check = (row + col) % 2 ? IM_COL32(200, 200, 200, 255) : IM_COL32(120, 120, 120, 255);
      dl->AddRectFilled(p, ImVec2(p.x + cell, p.y + cell), WithAlpha(check, a));
    }
  }
  dl->AddRectFilled(c0, c1, WithAlpha(color, a));
  dl->PopClipRect();
  dl->AddRect(c0, c1, WithAlpha(IM_COL32(255, 255, 255, 90), a), 0.0f, 0, Px(1.5f));
  // Dark lettering on light colours, light on dark.
  const float r = float((color >> IM_COL32_R_SHIFT) & 0xFF), g = float((color >> IM_COL32_G_SHIFT) & 0xFF),
              b = float((color >> IM_COL32_B_SHIFT) & 0xFF), alpha = float((color >> IM_COL32_A_SHIFT) & 0xFF);
  const bool light = alpha > 140.0f && (0.299f * r + 0.587f * g + 0.114f * b) > 150.0f;
  const ImU32 ink = WithAlpha(light ? IM_COL32(24, 26, 30, 255) : IM_COL32(250, 250, 252, 255), a);
  Text(dl, Semibold(), Px(30), ImVec2(c0.x + Px(18), (c0.y + c1.y) * 0.5f - Px(19)), ink, themes::Hex(color));
  const std::string mode = draft_->dark ? "Dark Mode" : "Light Mode";
  Caps(dl, Semibold(), Px(14), ImVec2(c1.x - CapsWidth(Semibold(), Px(14), mode, Px(1.2f)) - Px(16), (c0.y + c1.y) * 0.5f - Px(8)),
       ink, mode, Px(1.2f));
  return c1.y + Px(12);
}

float GuideDialog::DrawGamercard(ImDrawList* dl, ImVec2 pos, float right, const Page& page, float a) {
  const auto& gamertag = page.arg;
  Profile profile;
  std::string status;
  const bool mine = backend_->signed_in() &&
      (page.profile_xuid ? page.profile_xuid == backend_->me().xuid :
                          !gamertag.empty() && gamertag == backend_->me().gamertag);
  if (mine) {
    profile = backend_->me();
    status = "Online";
  } else if (const Friend* f = FindFriend(gamertag); f && (!page.profile_xuid || page.profile_xuid == f->profile.xuid)) {
    profile = f->profile;
    status = f->online ? (f->status.empty() ? "Online" : f->status) : "Last seen " + TimeAgo(f->last_seen);
  } else {
    profile.gamertag = gamertag;
    profile.gamerpic = -1;
  }
  // A known per-row portrait is newer than cached friend data. Only the
  // currently signed-in player's own card should use the local selection.
  if (!mine && page.profile_xuid && page.profile_gamerpic >= 0)
    profile.gamerpic = page.profile_gamerpic;
  if (!mine && !FindFriend(gamertag) && !gamertag.empty() && !names::IsBlockedPlayer(gamertag) &&
      gamertag != names::kBlockedShortName) {
    if (const auto found = PublicProfile(gamertag);
        found && (!page.profile_xuid || found->xuid == page.profile_xuid))
      profile = *found;
  }
  const float s = Px(112), band = Px(48);
  const ImVec2 c0(pos.x + Px(14), pos.y), c1(right - Px(4), pos.y + band + s + Px(20));
  dl->AddRectFilled(c0, c1, WithAlpha(IM_COL32(255, 255, 255, 16), a), Px(8));
  // The gamertag sits on a gold line, as with a 360 Gold membership, ending in
  // the player's whole years on RexLiveless once there's at least one.
  const ImVec2 g1(c1.x, c0.y + band);
  dl->AddRectFilled(c0, g1, WithAlpha(IM_COL32(176, 128, 30, 255), a), Px(8), ImDrawFlags_RoundCornersTop);
  dl->AddRectFilled(ImVec2(c0.x, g1.y - Px(3)), g1, WithAlpha(IM_COL32(245, 205, 96, 255), a));
  int years = 0;
  if (profile.created_at > 0) {
    using namespace std::chrono;
    const year_month_day joined{floor<days>(sys_seconds(seconds(profile.created_at)))};
    const year_month_day today{floor<days>(sys_seconds(seconds(std::time(nullptr))))};
    years = int(today.year()) - int(joined.year());
    const auto anniversary = today.year() / joined.month() / joined.day();
    const auto anniversary_day = anniversary.ok() ? sys_days(anniversary) :
        sys_days(today.year() / joined.month() / last);
    if (sys_days(today) < anniversary_day) --years;
  }
  float name_right = c1.x - Px(14);
  if (years > 0) {
    const std::string value = std::to_string(years);
    name_right -= Measure(Semibold(), Px(30), value).x;
    Text(dl, Semibold(), Px(30), ImVec2(name_right, c0.y + Px(6)), WithAlpha(color::kWhite, a), value);
    name_right -= Px(12);
  }
  TextFit(dl, Semibold(), Px(32), ImVec2(c0.x + Px(12), c0.y + Px(5)), WithAlpha(color::kWhite, a), profile.gamertag,
          name_right - c0.x - Px(12));

  const ImVec2 i0(c0.x + Px(10), g1.y + Px(10));
  if (profile.gamerpic >= 0) {
    Image(dl, textures_.Gamerpic(profile.gamerpic), i0, ImVec2(i0.x + s, i0.y + s), WithAlpha(color::kWhite, a), Px(6));
  } else {
    dl->AddRectFilled(i0, ImVec2(i0.x + s, i0.y + s), WithAlpha(color::kBladeStrip, a), Px(6));
    DrawGlyph(dl, Glyph::kPeople, ImVec2(i0.x + s / 2, i0.y + s / 2), s * 0.55f, WithAlpha(color::kTextDim, a));
  }
  const float tx = i0.x + s + Px(20);
  // Five-star rating from player feedback: empty until RexLiveless collects it.
  for (int star = 0; star < 5; ++star) {
    const ImVec2 c(tx + Px(12) + star * Px(28), i0.y + Px(16));
    ImVec2 points[10];
    for (int k = 0; k < 10; ++k) {
      const float angle = -1.5707963f + k * 0.62831853f, r = k % 2 ? Px(5) : Px(11.5f);
      points[k] = ImVec2(c.x + std::cos(angle) * r, c.y + std::sin(angle) * r);
    }
    dl->AddConcavePolyFilled(points, 10, WithAlpha(IM_COL32(255, 255, 255, 60), a));
  }
  Text(dl, Regular(), Px(20), ImVec2(tx, i0.y + Px(44)), WithAlpha(color::kTextDim, a),
       std::to_string(profile.gamerscore) + " G");
  TextFit(dl, Regular(), Px(20), ImVec2(tx, i0.y + Px(70)), WithAlpha(color::kTextDim, a), status, right - tx - Px(14));
  // The gamer zone, bottom right.
  const int zone = mine ? zones::Load(config_.data_dir, backend_->me().xuid) : zones::Index(profile.zone);
  if (zone > 0) {
    const ImVec2 size = Measure(Semibold(), Px(18), zones::kNames[zone]);
    Text(dl, Semibold(), Px(18), ImVec2(c1.x - size.x - Px(14), i0.y + s - Px(21)),
         WithAlpha(IM_COL32(245, 205, 96, 255), a), zones::kNames[zone]);
  }
  float badge_y = g1.y + Px(12);
  if (!profile.motto.empty()) {
    const ImVec2 ms = Measure(Regular(), Px(18), "\"" + profile.motto + "\"");
    Text(dl, Regular(), Px(18), ImVec2(c1.x - ms.x - Px(14), badge_y), WithAlpha(color::kTextDim, a),
         "\"" + profile.motto + "\"");
    badge_y += ms.y + Px(8);
  }
  // The systems they play on under the motto, the first one played on leftmost.
  const float badge = Px(26), gap = Px(6);
  float bx = c1.x - Px(14) - float(profile.platforms.size()) * (badge + gap) + gap;
  for (const std::string& platform : profile.platforms) {
    PlatformBadge(dl, textures_, platform, ImVec2(bx, badge_y), badge, a);
    bx += badge + gap;
  }
  return c1.y + Px(12);
}

void GuideDialog::DrawGamerpicGrid(ImDrawList* dl, ImVec2 pos, float bottom, Page& page, float a) {
  constexpr int kCols = 5;
  const float s = Px(104), gap = Px(16), pitch = s + gap;
  const int count = GridCount(page);
  if (page.kind == PageKind::kGamerpicGame && count == 0) {
    std::string error;
    const std::vector<std::string>* ids = GameGamerpicIds(page.arg, &error);
    const bool loading = !ids && error.empty();
    if (loading) Spinner(dl, ImVec2(pos.x + Px(16), pos.y + Px(22)), Px(12), time_, WithAlpha(color::kGreenLight, a));
    Text(dl, Regular(), Px(22), ImVec2(pos.x + (loading ? Px(40) : Px(4)), pos.y + Px(8)), WithAlpha(color::kTextDim, a),
         loading ? "Loading..." : !ids ? error : "This game has no gamerpics");
    return;
  }
  const int rows = (count + kCols - 1) / kCols;
  const float fit = (bottom - pos.y + gap) / pitch;  // rows the view holds, part ones too
  const int visible = std::max(1, int(fit));
  const int sel_row = page.selected / kCols;
  float follow = page.scroll;
  if (sel_row < follow) follow = float(sel_row);
  if (sel_row >= follow + visible) follow = float(sel_row - visible + 1);
  const float target = ScrollTowards(page, follow, float(rows) - fit);
  allow_downloads_ = time_ - last_wheel_ > 0.25f && std::abs(target - page.scroll) < 0.05f;
  if (page.free_scroll) page.selected = KeepInGrid(page.selected, count, kCols, target, fit);
  for (int i = 0; i < count; ++i) {
    const ImVec2 i0(pos.x + (i % kCols) * pitch, pos.y + (float(i / kCols) - page.scroll) * pitch);
    const ImVec2 i1(i0.x + s, i0.y + s);
    grid_cells_.push_back({i0, i1});
    if (i1.y < pos.y - pitch || i0.y > bottom) continue;
    if (i == page.selected) {
      dl->AddRectFilled(ImVec2(i0.x - Px(6), i0.y - Px(6)), ImVec2(i1.x + Px(6), i1.y + Px(6)),
                        WithAlpha(color::kGreen, a), Px(8));
    }
    // (Only the ones on screen: a game gamerpic downloads when it's drawn.)
    bool loading = false;
    if (const ui::ImageRef picture = GridPicture(page, i, &loading)) {
      Image(dl, picture, i0, i1, WithAlpha(color::kWhite, a), Px(5));
    } else {
      dl->AddRectFilled(i0, i1, WithAlpha(IM_COL32(255, 255, 255, 24), a), Px(5));
      if (loading) Spinner(dl, ImVec2((i0.x + i1.x) * 0.5f, (i0.y + i1.y) * 0.5f), Px(14), time_, WithAlpha(color::kGreenLight, a));
    }
  }
}

}  // namespace rexglue_guide
