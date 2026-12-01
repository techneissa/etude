// SPDX-License-Identifier: GPL-3.0-or-later
// More than three medals at once: they stand together, the highest tier first, each with its tier's
// name and the achievement's. What does not fit is counted, never cut.
#include "medal_celebration.hpp"

#include "kit_colour.hpp"
#include "kit_text.hpp"
#include "medal_celebration_paint.hpp"
#include "medal_draw.hpp"
#include "medal_wall_layout.hpp"
#include "tokens_celebration.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace etude::app::ui {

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
    // Two rows at most, their medals shrunk to the room; where two still do not fit, one row and
    // the rest counted. A few stand in one.
    for (int most_rows = 2; most_rows >= 1; --most_rows) {
        const int wanted = n <= 4 || most_rows == 1 ? n : (std::min(n, 8) + 1) / 2;
        columns = std::min({fit, 4, wanted});
        shown = std::min(n, columns * most_rows);
        rows = (shown + columns - 1) / columns;
        cell = std::min((display.x - 2.0f * type.pad) / static_cast<float>(columns),
                        k.s(celebrate_tok::kGroupCell) *
                            (type.step > 0 ? celebrate_tok::kWideCellGrow : 1.0f));
        const float around =
            lines_height(type.big, 1) + type.line + lines_height(type.small, 1);
        // Each cell holds the tier's name and the achievement's, on as many lines as the longest
        // takes.
        std::size_t name_lines = 1;
        for (int i = 0; i < shown; ++i) {
            const etude::NewMedal& m = medals_[medals_.size() - 1 - static_cast<std::size_t>(i)];
            name_lines = std::max(
                name_lines,
                wrapped_count(k.regular, named, etude::achievement_info(m.achievement).name,
                              cell - type.line));
        }
        words_h = lines_height(named, 1 + name_lines) + type.line;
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
        const etude::NewMedal& m = medals_[medals_.size() - 1 - static_cast<std::size_t>(i)];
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
    }
    const char* hint = style_.animate && t_ < celebration_seconds(lead().tier) ? "Tap to skip"
                                                                               : "Tap to close";
    char foot[64];
    if (n > shown) {
        std::snprintf(foot, sizeof foot, "and %d more \xC2\xB7 %s", n - shown, hint);
    } else {
        std::snprintf(foot, sizeof foot, "%s", hint);
    }
    row(k.regular, type.small, middle, display.x, grid_top + static_cast<float>(rows) * row_h,
        col::kText2, foot);
    ImGui::PopStyleVar();
}

void MedalCelebration::draw_corner_group(Kit& k, ImDrawList* dl, ImVec2 display, float top,
                                         float keys_top) {
    const CelebrationType type = celebration_type(k, display.x);
    const float named = type.member;
    const float d =
        k.s(celebrate_tok::kRowMedal) * (type.step > 0 ? celebrate_tok::kWideGrow : 1.0f);
    const float row_h = std::max(d, lines_height(named, 1)) + type.line;
    const float y0 = std::floor(top + k.s(tok::kS2) + type.pad);
    const int n = static_cast<int>(medals_.size());
    const float room =
        keys_top - y0 - lines_height(type.big, 1) - lines_height(named, 1) - 2.0f * type.pad;
    const int most_rows = std::clamp(static_cast<int>(room / row_h), 1, celebrate_tok::kCornerRows);
    const int shown = std::min(n, most_rows);
    const auto medal_at = [&](int i) -> const etude::NewMedal& {
        return medals_[medals_.size() - 1 - static_cast<std::size_t>(i)];
    };
    const float gap = k.s(tok::kS2);
    float inner = label_width(k.bold, type.big, head_.c_str());
    for (int i = 0; i < shown; ++i) {
        const etude::NewMedal& m = medal_at(i);
        inner = std::max(
            inner,
            d + gap + label_width(k.bold, named, etude::tier_material_name(m.tier).data()) + gap +
                label_width(k.regular, named, etude::achievement_info(m.achievement).name.data()));
    }
    inner = std::ceil(std::min(inner, display.x - 4.0f * type.pad));
    const float h = lines_height(type.big, 1) + type.line + static_cast<float>(shown) * row_h +
                    (n > shown ? lines_height(named, 1) : 0.0f);
    const ImVec2 a{std::floor(display.x - 2.0f * type.pad - inner), y0};
    shadow(k, dl, {a.x, a.y, a.x + inner, a.y + h}, display.y, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pose().fade);
    const auto words = [&](ImFont* font, float size, float x, float y, ImVec4 ink,
                           const char* text) {
        return glowing_row(k, dl, font, size, x, a.x + inner, y, LabelAlign::Left, ink, text);
    };
    float y = words(k.bold, type.big, a.x, a.y, col::kText, head_.c_str()) + type.line;
    for (int i = 0; i < shown; ++i) {
        const etude::NewMedal& m = medal_at(i);
        draw_medal(k, dl, m, {a.x + d * 0.5f, y + row_h * 0.5f}, d, false);
        const char* tier = etude::tier_material_name(m.tier).data();
        const float text_y = y + (row_h - lines_height(named, 1)) * 0.5f;
        const float x = a.x + d + gap;
        words(k.bold, named, x, text_y, tier_colour(m.tier), tier);
        words(k.regular, named, x + label_width(k.bold, named, tier) + gap, text_y, col::kText,
              etude::achievement_info(m.achievement).name.data());
        y += row_h;
    }
    if (n > shown) {
        char more[32];
        std::snprintf(more, sizeof more, "and %d more", n - shown);
        words(k.regular, named, a.x, y, col::kText2, more);
    }
    ImGui::PopStyleVar();
}

} // namespace etude::app::ui
