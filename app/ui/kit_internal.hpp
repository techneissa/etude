// SPDX-License-Identifier: GPL-3.0-or-later
// What the files of kit.cpp share. Not part of the app's interface.
#pragma once

#include "kit_core.hpp"
#include "kit_state.hpp"
#include "tokens.hpp"

#include "clef_icon.hpp"
#include "etude/accidental_text.hpp"
#include "etude/note_style.hpp"
#include "font_ink.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "pressed_fade.hpp"
#include "row_layout.hpp"
#include "sections_port.hpp"
#include "transport.hpp"

#include <imgui_internal.h> // ClearActiveID

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace etude::app::ui {

// A row whose control goes under its label keeps the label in a line this tall (design points).
inline constexpr float kStackedLabelH = 26.0f;
// The same for a row whose label has an (i) button: its hit square (`kHit`, reaching up from the
// face) is a line of its own, and a dead gap below it keeps it clear of the track (design points).
inline constexpr float kStackedInfoLabelH = tok::kCell;

inline ImVec2 row_start(float* w) {
    *w = ImGui::GetContentRegionAvail().x;
    return ImGui::GetCursorScreenPos();
}

// Ends a row whose parts were placed by hand: one item covering it, so the cursor moves on.
inline void end_row(ImVec2 pos, ImVec2 size) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(size);
}

// The width a row's label may take from `x` to a control starting at `control_x`: what the column's
// label side was measured to need, which the label itself fills exactly, so a pixel of slack keeps
// rounding from cutting it.
inline float label_room(const Kit& k, float control_x, float x) {
    return control_x - k.s(kZoneGap) - x + 1.0f;
}

// A row's label whole, on as many lines as `room` points take, broken between words (inside one
// only where a word is wider than a line). `lines` stays good for the frame.
struct WrappedLabel {
    const std::vector<std::string>* lines = nullptr;
    float width = 0.0f;  // the widest line's
    float height = 0.0f; // all the lines'
};
WrappedLabel wrap_label(ImFont* font, float size, std::string_view label, float room);
// The row a label takes: `kHit`, which holds two lines of the body size, and taller for more.
inline float row_height(const Kit& k, const WrappedLabel& label) {
    return std::max(k.s(tok::kHit), label.height + k.s(tok::kS2));
}

// Where a row's label line sits: `h` tall from the row's top, its words and (i) centred on `cy`;
// `info_up` moves the (i)'s hit square up from `cy`. In a stacked row (the control under the label)
// the line is short, taller where the words wrap.
struct RowLine {
    float h = 0.0f;
    float cy = 0.0f;
    float info_up = 0.0f;
};
inline RowLine row_line(const Kit& k, float top, const WrappedLabel& label, bool stacked,
                        bool info) {
    if (!stacked || !info) {
        const float h =
            stacked ? std::max(k.s(kStackedLabelH), label.height) : row_height(k, label);
        return {h, top + h * 0.5f, 0.0f};
    }
    // The words and the (i)'s face keep to the line's foot, a dead gap above the control.
    const float foot = std::max(k.s(tok::kChip), label.height);
    const float h = std::max(k.s(kStackedInfoLabelH), foot + k.s(tok::kHitGap));
    const float cy = top + h - k.s(tok::kHitGap) - foot * 0.5f;
    const float hit_cy =
        std::max(cy - (k.s(tok::kHit) - k.s(tok::kChip)) * 0.5f, top + k.s(tok::kHit) * 0.5f);
    return {h, cy, cy - hit_cy};
}

// The info button sits `kInfoOffset` right of where its row's label ends, its hit square (`kHit`)
// centred there; a row that has one reserves `kInfoReserve` for it, so the control after it starts a
// dead gap past the button's hit area.
inline constexpr float kInfoOffset = 16.0f;
inline constexpr float kInfoReserve = tok::kHit;
// `hit_up` moves the hit square up from the face (a stacked row's, whose line has room above only).
// `art` (may be null) is drawn over the bubble's words and names the button.
bool info_button(Kit& k, const char* text, ImVec2 centre, const char* icon_glyph = nullptr,
                 const ImVec4* ink = nullptr, float glyph_size = 0.0f, float hit_up = 0.0f,
                 const InfoArt* art = nullptr);

// A slider's or a stepper's reset button (reset_to.hpp) for the row `frame` plans, centred on the
// control's line `cy`: its hit area is the plan's `reset_span`, its face a `tok::kChip` square with
// the reset glyph. True when it was tapped. The row always draws it and reports it
// (`row_report_reset`), so its column keeps the gutter: `active` (the value is not the default) makes
// it a pressable item with a face; greyed it is only the dim glyph, no item, so a tap does nothing
// and the touch audit counts no target, while the gutter keeps its 12 mm and 2 mm.
bool reset_button(Kit& k, const RowFrame& frame, float cy, bool active, const char* label);

// The tap area of a settings row. The whole row, or with an info button in it (`info`, its hit
// square) two parts either side of the button and a dead gap clear of it, both of which press the
// row: a row's area never reaches over the button. `state` is the row's: the hover and press of
// whichever part the pointer is on. The first part is named `id` (`id` + "-r" for the second).
struct RowTap {
    bool pressed = false;
    State state;
};
RowTap row_tap(Kit& k, const char* id, const Box& row, const Box* info);

// A compact control at a row's right edge: tells the column probe where it went.
void note_compact(const Kit& k, ImVec2 pos, float w, float natural_w);
// A switch's track and knob, with its top left at `a`, easing to `on` by `id`. `width` and `height`
// (points; 0 for the token's) size a switch the page makes bigger than a row's.
void switch_knob(Kit& k, ImDrawList* dl, ImVec2 a, bool on, ImGuiID id, float width = 0.0f,
                 float height = 0.0f);

inline float chevron_x(const Kit& k, ImVec2 pos, ImVec2 size) {
    return pos.x + size.x - k.s(tok::kS3) - k.s(tok::kIconSm) * 0.5f;
}

} // namespace etude::app::ui
