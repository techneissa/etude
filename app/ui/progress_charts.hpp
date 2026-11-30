// SPDX-License-Identifier: GPL-3.0-or-later
// What the Progress page draws inside its cards: the practice calendar, the accuracy and speed
// graph, the best run of each song, the goal ring and the tiles. Each takes the card it fills (its
// box from progress_layout.hpp) and the numbers (core ProgressView); none presses anything.
#pragma once

#include "face_layout.hpp"
#include "kit_core.hpp"
#include "kit_scroll.hpp"
#include "progress_layout.hpp"

#include "etude/progress_view.hpp"

#include <span>

namespace etude::app::ui {

namespace progress_col {
inline constexpr ImVec4 kTeal{0.17f, 0.78f, 0.69f, 1.0f};  // practice done, the goal met
inline constexpr ImVec4 kGold{1.0f, 0.80f, 0.30f, 1.0f};   // first place
inline constexpr ImVec4 kFlame{1.0f, 0.60f, 0.24f, 1.0f};  // a streak
} // namespace progress_col

// Where a best run's columns stand in row `r`: the points, the "1st" pill, the accuracy, the speed
// and the trend from the right (the last two only while the title keeps its room), and the song's
// title in what is left. An empty box is a column not shown.
struct BestColumns {
    Box points;
    Box pill;
    Box acc;
    Box speed;
    Box trend;
    Box title;
};
BestColumns best_columns(const Kit& k, const Box& r, const etude::ProgressView& view,
                         const etude::SongBestRow& b);

// A card's face: the surface, the corner radius of cards, and its title in the card's top left.
void progress_card(Kit& k, ImDrawList* dl, const Box& box, const char* title);

// "Practice calendar": a column a week, Monday at the top, the cells shaded by their level against
// the goal, today ringed.
void draw_calendar(Kit& k, ImDrawList* dl, const Box& box, const etude::ProgressView& view);
// "Accuracy and speed": the accuracy of the latest counting runs as a line over its area, the speed
// of each as a grey tick under it.
void draw_graph(Kit& k, ImDrawList* dl, const Box& box, const etude::ProgressView& view);
// A card's rows from here to `end_card_rows`: drawn in place, or, where names made them taller
// than the card, scrolling in `scroll.view`. `begin_card_rows` gives the draw list to use and how
// far to move each row's box down.
struct CardRows {
    ImDrawList* list = nullptr;
    float by = 0.0f;
};
inline CardRows begin_card_rows(ImDrawList* dl, const char* id, const CardScroll& scroll) {
    if (!(scroll.view.h() > 0.0f)) {
        return {dl, 0.0f};
    }
    ImGui::SetCursorScreenPos({scroll.view.x0, scroll.view.y0});
    // The scrollbar stands past the rows, in the card's padding.
    ImGui::BeginChild(id, {scroll.view.w() + ImGui::GetStyle().ScrollbarSize, scroll.view.h()},
                      ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
    return {ImGui::GetWindowDrawList(), -ImGui::GetScrollY()};
}
inline void end_card_rows(Kit& k, const CardScroll& scroll, const CardRows& rows) {
    if (!(scroll.view.h() > 0.0f)) {
        return;
    }
    ImGui::SetCursorScreenPos({scroll.view.x0, scroll.view.y0 + rows.by});
    ImGui::Dummy({1.0f, scroll.end - scroll.view.y0});
    drag_scroll(k);
    ImGui::EndChild();
}
inline Box moved_down(const Box& b, float by) { return {b.x0, b.y0 + by, b.x1, b.y1 + by}; }

// "Best per song": a row for each song the layout has one for.
void draw_best(Kit& k, ImDrawList* dl, const Box& box, std::span<const Box> rows,
               const CardScroll& scroll, const etude::ProgressView& view);
// The time practised: a ring against the goal, the week's time and the month's.
void draw_ring(Kit& k, ImDrawList* dl, const Box& box, const etude::ProgressView& view);
// A small card with an icon, a bold line and a caption under it (songs, rank).
void draw_tile(Kit& k, ImDrawList* dl, const Box& box, const char* icon, const char* bold,
               const char* caption);

} // namespace etude::app::ui
