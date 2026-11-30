// SPDX-License-Identifier: GPL-3.0-or-later
// Two lines of text, one over the other.
#pragma once

#include "face_layout.hpp"
#include "kit_core.hpp"

#include <imgui.h>

#include <string_view>

namespace etude::app::ui {

// Two lines, one over the other, left at `slot.x0`, as one block centred vertically in `slot` (a
// title over its detail). `bottom` may be null for one line.
struct StackLine {
    ImFont* font = nullptr;
    float size = 0.0f;
    ImVec4 colour;
    const char* text = "";
};
// `extra_gap` opens the two lines further apart. `bands`, when given, gets the middle of each line's capital band (what an icon beside the line
// centres on).
struct StackBands {
    float top = 0.0f;
    float bottom = 0.0f;
};
// `label_stack` for words that may be long: each of the two wraps to the box's width, and where the
// lines are taller than the box both sizes step down, no further than a caption (`face_lines`'
// rule). One line each is drawn at its size.
void face_stack(const Kit& k, ImDrawList* dl, const Box& box, const StackLine& top,
                const StackLine* bottom);
// How tall a box `width` wide must be for `face_stack` to hold the two at the floor: 0 where each
// takes one line there (drawn whatever the box's height). A layout that can grow asks this first.
float floor_height(const Kit& k, ImFont* top_font, std::string_view top, ImFont* bottom_font,
                   std::string_view bottom, float width);
void label_stack(const Kit& k, ImDrawList* dl, const Box& slot, const StackLine& top,
                 const StackLine* bottom, StackBands* bands = nullptr, float extra_gap = 0.0f);

} // namespace etude::app::ui
