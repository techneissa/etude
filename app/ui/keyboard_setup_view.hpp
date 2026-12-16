// SPDX-License-Identifier: GPL-3.0-or-later
// What the keyboard setup rows (keyboard_setup.hpp) need from the app each frame, as plain values.
#pragma once

#include "etude/keyboard.hpp"

namespace etude::app::ui {

struct KeyboardSetupView {
    // The keys the keyboard sends now: its range with the session's octave shift in it.
    etude::KeyRange range = etude::kRange88;
    // The keyboard's own octave shift as the player set it for this session, in octaves (positive:
    // it sends higher notes than it shows). Never saved.
    int shift_octaves = 0;
    bool can_shift_up = false;   // one octave more would still fit MIDI's 0..127 and the reach
    bool can_shift_down = false;
    int octave_offset = 0;       // the look's note numbering, for the names of the end keys
};

} // namespace etude::app::ui
