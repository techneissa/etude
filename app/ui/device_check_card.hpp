// SPDX-License-Identifier: GPL-3.0-or-later
// The device check card: a small card centred in the note area that shows the keyboard plugged in
// and waits for a note. Its steps and words are core's (device_check.hpp, device_check_text.hpp);
// this draws one step and says what was tapped.
//
//   waiting   a plug, "Plug in your keyboard", and a keyboard icon that leaves with the on-screen
//             keys
//   found     the keyboard's name, "Recognised", its range, "play a key"; a cross leaves
//   note      the note's name and "looks right" with Done, or, off the keys, the octave the
//             keyboard may be shifted by
// With a keyboard found (found and note) the card also draws the keyboard at its key count and
// range and the rows that change them (keyboard_setup.hpp), so the player sees at once whether it
// matches.
// It sits in the note area only, never over the keys it tests.
#pragma once

#include "device_check_choice.hpp"
#include "keyboard_setup_view.hpp"
#include "kit_core.hpp"
#include "ui_model.hpp"

#include "etude/device_check.hpp"

namespace etude::app::ui {

class DeviceCheckCard {
  public:
    // Draws `check` (null: none) centred in `area`, the note area in ImGui points, and returns what
    // was tapped this frame. `allowed` false (a panel, a popover or a card of the run is up) hides
    // it without ending the check. `setup` is the keyboard's range and shift, and the look's note
    // numbering; the rows edit `model` and ask for an octave shift through `k`. The card keeps
    // clear of `keep_clear` (the sheet-music button, ImGui points; empty: none) by a dead gap.
    DeviceCheckChoice draw(Kit& k, UiModel& model, const etude::DeviceCheck* check,
                           const RectF& area, const KeyboardSetupView& setup,
                           const RectF& keep_clear, bool allowed);
    bool shown() const { return shown_p_ > 0.0f; }
    // Drawn and wanted: a card fading out, or hidden by play or a panel, is not up.
    bool up() const { return wanted_ && shown_p_ > 0.0f; }
    // Where it was drawn in the last frame (points), empty when it is not shown.
    const RectF& rect() const { return rect_; }

  private:
    RectF rect_;
    float shown_p_ = 0.0f;
    bool wanted_ = false;
};

} // namespace etude::app::ui
