// SPDX-License-Identifier: GPL-3.0-or-later
// What the files of sheet_view.cpp share. Not part of the app's interface.
#pragma once

#include "sheet_view.hpp"

#include "../gfx.hpp"
#include "../touch_device.hpp"
#include "sheet_name_fit.hpp"

#include "etude/hands_present.hpp"
#include "etude/note_colours.hpp"
#include "etude/screen_layout.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace etude::app {

// The paper and what is drawn on it, light or dark (Settings > Sheet music: Paper).
struct SheetInks {
    SDL_FColor paper;
    SDL_FColor ink;      // the page, and a note still to play
    SDL_FColor played;   // a note played
    SDL_FColor faded;    // ... with Played notes fade: still 3:1 on the paper, names too
    SDL_FColor missed;   // a soft amber, never red: a miss is not a wrong key
    SDL_FColor cursor;   // the thick blue playhead and a loop on the score
    SDL_FColor section;  // a section's name
    float section_shade; // a section's tint, darkened by this much for its bar and cut
};

inline constexpr SheetInks kLightInks{
    {1.0f, 0.996f, 0.973f, 1.0f},   {0.0f, 0.0f, 0.0f, 1.0f},
    {0.098f, 0.588f, 0.243f, 1.0f}, {0.56f, 0.56f, 0.55f, 1.0f},
    {0.851f, 0.549f, 0.200f, 0.9f}, {0.165f, 0.435f, 0.941f, 0.78f},
    {0.12f, 0.14f, 0.18f, 1.0f},    0.60f,
};
inline constexpr SheetInks kDarkInks{
    {0.110f, 0.122f, 0.153f, 1.0f}, {0.855f, 0.871f, 0.902f, 1.0f},
    {0.302f, 0.800f, 0.451f, 1.0f}, {0.455f, 0.475f, 0.529f, 1.0f},
    {0.949f, 0.671f, 0.298f, 0.9f}, {0.360f, 0.600f, 1.0f, 0.82f},
    {0.902f, 0.914f, 0.937f, 1.0f}, 1.0f,
};

// How faint a note of the hand not practised is, as on the falling notes.
inline constexpr float kOtherHandAlpha = 0.38f;

// What a note mark shows: still to play, still to play by the hand not practised (faint), played,
// missed.
enum Colour : std::uint8_t { kInk, kOtherHand, kPlayed, kMissed };

} // namespace etude::app
