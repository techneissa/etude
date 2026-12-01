// SPDX-License-Identifier: GPL-3.0-or-later
// What the new-medal celebration paints besides the medal: the shine on its metal, the soft
// darkening the medal and its words float over, and words that read over whatever is behind them.
#pragma once

#include "face_layout.hpp"
#include "kit_core.hpp"
#include "kit_text.hpp"

#include <imgui.h>

#include <array>

namespace etude::app::ui {

// The sizes of a placement's words at this window (the popup rule's, and `celebrate_tok`'s).
struct CelebrationType {
    int step = 0;
    float pad = 0.0f;
    float line = 0.0f;   // between two blocks of words
    float small = 0.0f;  // "New medal", the hint, the count
    float big = 0.0f;    // the tier
    float named = 0.0f;  // the achievement
    float asks = 0.0f;   // what it asks
    float member = 0.0f; // a medal's words in a group
};
CelebrationType celebration_type(const Kit& k, float display_w);

// The tier's colour, for its name and its shine (the name always stands beside it).
ImVec4 tier_colour(int tier);

// Light passing over the metal: a soft slanted band across the disc of radius `r`, `p` (0..1) of
// the way over, the tier's colour at its edges and near white in the middle.
void medal_shine(ImDrawList* dl, ImVec2 centre, float r, int tier, float p, float strength);

// A soft shadow with no edge behind `content`, which has corners `round`: full over all of it, gone
// `feather` past it. The screen around stays as it is.
void soft_shadow(ImDrawList* dl, const Box& content, float round, float feather, float strength);

// One line of words over a soft dark glow of its own letters, from `x0` to `x1` with its top at
// `y`. Returns where the next line goes.
float glowing_row(const Kit& k, ImDrawList* dl, ImFont* font, float size, float x0, float x1,
                  float y, LabelAlign align, ImVec4 colour, const char* text);

} // namespace etude::app::ui
