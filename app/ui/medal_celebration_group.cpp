// SPDX-License-Identifier: GPL-3.0-or-later
// More than three medals at once: they stand together, the highest tier first, each with its tier's
// name, the achievement's and what it was for. What does not fit is counted, never cut. Under them
// "See all in Medals" opens the Medals page, a touch target of its own.
#include "medal_celebration.hpp"

#include "icon_audit.hpp"
#include "kit_colour.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "medal_celebration_paint.hpp"
#include "medal_draw.hpp"
#include "medal_wall_layout.hpp"
#include "tap.hpp"
#include "tokens_celebration.hpp"
#include "tokens_popup.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace etude::app::ui {

namespace {

constexpr const char* kSeeAll = "See all in Medals";

float see_all_size(const Kit& k, const CelebrationType& type) {
    return k.s(tok::popup_type(tok::kLabel, type.step, tok::PopupText::Button));
}

} // namespace

float MedalCelebration::see_all_width(const Kit& k, const CelebrationType& type) const {
    return std::ceil(
        std::max(k.s(tok::kHit),
                 label_width(k.regular, see_all_size(k, type), kSeeAll) + 2.0f * k.s(tok::kS3)));
}

void MedalCelebration::draw_see_all(Kit& k, ImDrawList* dl, const CelebrationType& type,
                                    const Box& hit) {
    // While it fades in it is no control: a tap there skips the moment like any other.
    State st;
    if (pose().fade >= 1.0f) {
        const bool pressed = press_area(k, "##medal-see-all", hit);
        st = item_state(k, false);
        audit::note("##medal-see-all", {hit.x0, hit.y0}, {hit.x1, hit.y1}, InkKind::Target);
        see_all_hit_ = hit;
        see_all_ = tapped(pressed);
    }
    const float face_h = k.s(tok::kFace);
    const Box face{hit.x0, hit.cy() - face_h * 0.5f, hit.x1, hit.cy() + face_h * 0.5f};
    draw_state(k, dl, "##medal-see-all", face, hit, st, Idle::Fill, face_h * 0.5f);
    label_at(k, dl, k.regular, see_all_size(k, type), face, LabelAlign::Centre,
             state_ink(st, col::kAccent), kSeeAll);
}

void MedalCelebration::draw_middle_group(Kit& k, ImDrawList* dl, ImVec2 display, float ceiling,
                                         float keys_top) {
    const CelebrationType type = celebration_type(k, display.x);
    const float grow = type.step > 0 ? celebrate_tok::kWideGrow : 1.0f;
    const float named = type.member;
    const int n = static_cast<int>(medals_.size());
    const int fit = std::max(
        1, static_cast<int>((display.x - 2.0f * type.pad) / k.s(celebrate_tok::kGroupCell)));
    const float room = keys_top - ceiling;
    int columns = 0;
    int shown = 0;
    int rows = 0;
    float cell = 0.0f;
    float words_h = 0.0f;
    float d = 0.0f;
    float row_h = 0.0f;
    float h = 0.0f;
    const float foot_h = k.s(tok::kHit); // the hint and the pill
    // Two rows at most, their medals shrunk to the room; where two still do not fit, one row and
    // the rest counted. A few stand in one.
    for (int most_rows = 2; most_rows >= 1; --most_rows) {
        const int wanted = n <= 4 || most_rows == 1 ? n : (std::min(n, 8) + 1) / 2;
        columns = std::min({fit, 4, wanted});
        shown = std::min(n, columns * most_rows);
        rows = (shown + columns - 1) / columns;
        // A column grows past its own width to keep what a medal was for on one line.
        float widest = 0.0f;
        for (int i = 0; i < shown; ++i) {
            const std::string& brief = briefs_[briefs_.size() - 1 - static_cast<std::size_t>(i)];
            widest = std::max(widest, label_width(k.regular, type.small, brief.c_str()));
        }
        cell = std::min((display.x - 2.0f * type.pad) / static_cast<float>(columns),
                        std::max(k.s(celebrate_tok::kGroupCell) *
                                     (type.step > 0 ? celebrate_tok::kWideCellGrow : 1.0f),
                                 widest + type.line + k.s(tok::kS2)));
        const float around = lines_height(type.big, 1) + type.line + foot_h;
        // Each cell holds the tier's name, the achievement's and what it was for, on as many lines
        // as the longest takes.
        std::size_t name_lines = 1;
        std::size_t brief_lines = 1;
        for (int i = 0; i < shown; ++i) {
            const std::size_t at = medals_.size() - 1 - static_cast<std::size_t>(i);
            name_lines = std::max(
                name_lines, wrapped_count(k.regular, named,
                                          etude::achievement_info(medals_[at].achievement).name,
                                          cell - type.line));
            brief_lines = std::max(
                brief_lines, wrapped_count(k.regular, type.small, briefs_[at], cell - type.line));
        }
        words_h =
            lines_height(named, 1 + name_lines) + lines_height(type.small, brief_lines) + type.line;
        const float free =
            (room - 2.0f * type.pad - around) / static_cast<float>(rows) - words_h - type.line;
        // One row on a screen this short may go down to the smallest disc a group shows.
        d = std::clamp(free / wall_tok::kLargeH,
                       k.s(most_rows > 1 ? celebrate_tok::kGroupMedalMin : celebrate_tok::kRowMedal),
                       k.s(celebrate_tok::kGroupMedal) * grow);
        row_h = d * wall_tok::kLargeH + type.line + words_h;
        h = around + static_cast<float>(rows) * row_h;
        if (h <= room) {
            break;
        }
    }
    const float y0 = std::floor(ceiling + std::max(0.0f, room - h) * 0.5f);
    const float half = cell * static_cast<float>(columns) * 0.5f;
    shadow(k, dl, {display.x * 0.5f - half, y0, display.x * 0.5f + half, y0 + h}, keys_top, false);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pose().fade);
    const auto row = [&](ImFont* font, float size, float cx, float width, float y, ImVec4 ink,
                         const char* text) {
        return glowing_row(k, dl, font, size, cx - width * 0.5f, cx + width * 0.5f, y,
                           LabelAlign::Centre, ink, text);
    };
    const float middle = display.x * 0.5f;
    const float grid_top =
        row(k.bold, type.big, middle, display.x, y0, col::kText, head_.c_str()) + type.line;
    for (int i = 0; i < shown; ++i) {
        const std::size_t at = medals_.size() - 1 - static_cast<std::size_t>(i);
        const etude::NewMedal& m = medals_[at];
        const int r = i / columns;
        const int in_row = std::min(columns, shown - r * columns); // a short last row stays centred
        const float cx =
            middle +
            (static_cast<float>(i % columns) - static_cast<float>(in_row - 1) * 0.5f) * cell;
        const float top = grid_top + static_cast<float>(r) * row_h;
        draw_medal(k, dl, m, {cx, top + d * wall_tok::kLargeAbove}, d, true);
        float y = row(k.bold, named, cx, cell, top + d * wall_tok::kLargeH + type.line,
                      tier_colour(m.tier), etude::tier_material_name(m.tier).data());
        for (const std::string& said : wrapped_lines(
                 k.regular, named, etude::achievement_info(m.achievement).name, cell - type.line)) {
            y = row(k.regular, named, cx, cell, y, col::kText, said.c_str());
        }
        for (const std::string& said :
             wrapped_lines(k.regular, type.small, briefs_[at], cell - type.line)) {
            y = row(k.regular, type.small, cx, cell, y, col::kText2, said.c_str());
        }
    }
    const char* hint = style_.animate && t_ < celebration_seconds(lead().tier) ? "Tap to skip"
                                                                               : "Tap to close";
    char foot[64];
    if (n > shown) {
        std::snprintf(foot, sizeof foot, "and %d more \xC2\xB7 %s \xC2\xB7", n - shown, hint);
    } else {
        std::snprintf(foot, sizeof foot, "%s \xC2\xB7", hint);
    }
    // The hint, a dead gap, then the pill, the two centred together.
    const float gap = k.s(tok::kHitGap);
    const float hint_w = label_width(k.regular, type.small, foot);
    const float pill_w = see_all_width(k, type);
    const float x = std::floor(middle - (hint_w + gap + pill_w) * 0.5f);
    const float foot_y = grid_top + static_cast<float>(rows) * row_h;
    glowing_row(k, dl, k.regular, type.small, x, x + hint_w,
                foot_y + (foot_h - lines_height(type.small, 1)) * 0.5f, LabelAlign::Left,
                col::kText2, foot);
    draw_see_all(k, dl, type,
                 {x + hint_w + gap, foot_y, x + hint_w + gap + pill_w, foot_y + foot_h});
    ImGui::PopStyleVar();
}

void MedalCelebration::draw_corner_group(Kit& k, ImDrawList* dl, ImVec2 display, float top,
                                         float keys_top) {
    const CelebrationType type = celebration_type(k, display.x);
    const float named = type.member;
    const float d =
        k.s(celebrate_tok::kRowMedal) * (type.step > 0 ? celebrate_tok::kWideGrow : 1.0f);
    const float y0 = std::floor(top + k.s(tok::kS2) + type.pad);
    const int n = static_cast<int>(medals_.size());
    const int most = std::min(n, celebrate_tok::kCornerRows);
    const auto at = [&](int i) { return medals_.size() - 1 - static_cast<std::size_t>(i); };
    const float gap = k.s(tok::kS2);
    const float foot_h = k.s(tok::kHit);
    const float pill_w = see_all_width(k, type);
    char more[48];
    const auto count_the_rest = [&](int shown) {
        std::snprintf(more, sizeof more, "and %d more \xC2\xB7", n - shown);
        return label_width(k.regular, named, more) + k.s(tok::kHitGap);
    };
    float inner =
        std::max(label_width(k.bold, type.big, head_.c_str()), count_the_rest(0) + pill_w);
    for (int i = 0; i < most; ++i) {
        const etude::NewMedal& m = medals_[at(i)];
        const float names =
            label_width(k.bold, named, etude::tier_material_name(m.tier).data()) + gap +
            label_width(k.regular, named, etude::achievement_info(m.achievement).name.data());
        inner = std::max(
            inner,
            d + gap + std::max(names, label_width(k.regular, type.small, briefs_[at(i)].c_str())));
    }
    inner = std::ceil(std::min(inner, display.x - 4.0f * type.pad));
    // Each row: the medal beside its names over what it was for.
    const float words_w = inner - d - gap;
    const auto words_h = [&](int i) {
        return lines_height(named, 1) +
               lines_height(type.small,
                            wrapped_count(k.regular, type.small, briefs_[at(i)], words_w));
    };
    const auto row_h = [&](int i) { return std::max(d, words_h(i)) + type.line; };
    const float head_h = lines_height(type.big, 1) + type.line;
    // The pill's own hit area is the room left under it, so it may end at the keys.
    const float room = keys_top - y0 - head_h - foot_h;
    // Only rows that fit, the first too: the heading already says how many there are.
    int shown = 0;
    float rows_h = 0.0f;
    while (shown < most && rows_h + row_h(shown) <= room) {
        rows_h += row_h(shown++);
    }
    const float h = head_h + rows_h + foot_h;
    const ImVec2 a{std::floor(display.x - 2.0f * type.pad - inner), y0};
    shadow(k, dl, {a.x, a.y, a.x + inner, a.y + h}, display.y, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pose().fade);
    const auto words = [&](ImFont* font, float size, float x, float y, ImVec4 ink,
                           const char* text) {
        return glowing_row(k, dl, font, size, x, a.x + inner, y, LabelAlign::Left, ink, text);
    };
    float y = words(k.bold, type.big, a.x, a.y, col::kText, head_.c_str()) + type.line;
    for (int i = 0; i < shown; ++i) {
        const etude::NewMedal& m = medals_[at(i)];
        draw_medal(k, dl, m, {a.x + d * 0.5f, y + row_h(i) * 0.5f}, d, false);
        const char* tier = etude::tier_material_name(m.tier).data();
        const float x = a.x + d + gap;
        const float text_y = y + (row_h(i) - words_h(i)) * 0.5f;
        words(k.bold, named, x, text_y, tier_colour(m.tier), tier);
        float line = words(k.regular, named, x + label_width(k.bold, named, tier) + gap, text_y,
                           col::kText, etude::achievement_info(m.achievement).name.data());
        for (const std::string& said :
             wrapped_lines(k.regular, type.small, briefs_[at(i)], words_w)) {
            line = words(k.regular, type.small, x, line, col::kText2, said.c_str());
        }
        y += row_h(i);
    }
    float pill_x = a.x;
    if (shown > 0 && n > shown) {
        const float more_w = count_the_rest(shown);
        words(k.regular, named, a.x, y + (foot_h - lines_height(named, 1)) * 0.5f, col::kText2,
              more);
        pill_x += more_w;
    }
    draw_see_all(k, dl, type, {pill_x, y, pill_x + pill_w, y + foot_h});
    ImGui::PopStyleVar();
}

} // namespace etude::app::ui
