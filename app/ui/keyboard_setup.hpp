// SPDX-License-Identifier: GPL-3.0-or-later
// The keyboard setup the device check's card and the top row's keyboard control share: the
// keyboard drawn at its key count and range with its end notes named, and the rows that change the
// number of keys, the octave shift and the input. Keys and input edit the model (the settings'
// own, as Settings > Input does); the octave shift is only asked for (`Kit::keyboard_shift_asked`)
// and the app applies it for the session, never saving it.
#pragma once

#include "bar.hpp"
#include "face_layout.hpp"
#include "keyboard_setup_view.hpp"
#include "kit_core.hpp"
#include "tap.hpp"
#include "ui_model.hpp"

#include <string>

namespace etude::app::ui {

inline constexpr int kSetupRowsMax = 3; // keys, octave shift, input: the order they give way in

// What fits a room: how many rows (keys, then octave shift, then input), and whether the drawn
// keyboard is the short one. A short room keeps the rows and shortens the keyboard first.
struct KeyboardSetupPlan {
    int rows = kSetupRowsMax;
    bool short_keys = false;
    bool model_row = false; // the keyboard model's row, after the keys (the popover's only)
};
// The height of the setup: the drawn keyboard with its names, and the rows.
float keyboard_setup_height(const Kit& k, const KeyboardSetupPlan& plan);
// The richest setup that fits `room` points of height (the keys row and the short keyboard when
// none does). `allow_model` lets the model row in when it fits.
KeyboardSetupPlan plan_keyboard_setup(const Kit& k, float room, bool allow_model = false);

// Draws the setup in the current window, its top left at `pos`, `w` wide. `scope` tells two
// copies apart (the card's and the popover's).
void keyboard_setup(Kit& k, UiModel& model, const KeyboardSetupView& view, ImVec2 pos, float w,
                    const KeyboardSetupPlan& plan, const char* scope, bool* model_tapped = nullptr);

// The keyboard choice in words: "Auto", the model's name, or "Manual".
std::string keyboard_choice_words(const SessionState& session);
// The choice list as rows in the current window: Auto, the models grouped by maker in name order
// (the table's own, whatever its size), Manual. True when a row was picked. `bring_into_view` (the
// frame the list opens) scrolls the window to the current choice, which a long list may hide.
bool keyboard_choice_list(Kit& k, UiModel& model, bool bring_into_view = false);

// The octave shift's words: "Normal", "Up 1", "Down 2".
const char* octave_shift_words(int octaves, char* out, std::size_t n);

// The keyboard control in the top row: the keyboard's name as a pill over the status label, and
// the popover it opens, hung under the row (the scale pill's way).
class KeyboardControl {
  public:
    // Draws the pill over the label that fills `label` (the row's y range is the row's), in a
    // layer of its own. `live` false (the device check card is up and has the same rows) draws it
    // without taking a tap. A label wrapped onto two lines has no face of its own (its words would
    // not fit one): only the hover and press show. False when it is drawn nowhere.
    bool control(Kit& k, const Frame& f, const Box& label, bool live, bool wrapped);
    // The popover under the row, down to the keyboard. Draws nothing while shut.
    void popover(Kit& k, UiModel& model, const Frame& f, const KeyboardSetupView& view);
    // The model's list, shown in the popover in place of its rows.
    bool list_open() const { return list_open_; }

    bool contains(ImVec2 p) const {
        return p.x >= area_.x0 && p.x < area_.x1 && p.y >= area_.y0 && p.y < area_.y1;
    }
    bool open() const { return open_; }
    void close() {
        open_ = false;
        list_open_ = false;
    }
    void forget() { area_ = {}; }

    // The room the pill wants around a label `label_w` wide, each side, so the status text starts
    // after it.
    static float pad(const Kit& k);

  private:
    bool open_ = false;
    bool list_open_ = false;
    bool list_fresh_ = false; // the list opened this frame: it scrolls to the current choice
    float open_p_ = 0.0f;
    float pill_x_ = 0.0f;
    Box area_;
    OutsideTap outside_;
};

} // namespace etude::app::ui
