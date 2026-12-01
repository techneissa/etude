// SPDX-License-Identifier: GPL-3.0-or-later
// Text: measuring and labels placed by their ink.
#pragma once

#include "face_layout.hpp"
#include "ink_measure.hpp"
#include "kit_core.hpp"

#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace etude::app::ui {

// Where the ink of one character lies, from the pen position the text is drawn at (`min` the top
// left, `max` the bottom right), at the font size `size`: measured from the glyph's bitmap, so a
// letter can be placed by its ink. False when the font has no such glyph.
bool font_ink(ImFont* font, float size, char c, ImVec2* min, ImVec2* max);
// `text` as the screen shows it: a note named in it ("Prelude in Bb", "C#4") carries the signs ♭
// and ♯, never the letter b or a number sign (core `accidental_display_text_into`), a Japanese,
// Cyrillic or Greek letter stored apart from its mark is one letter (core
// `join_split_letters_into`), and Arabic letters take their joined shapes (core
// `shape_arabic_into`), still in the order written. Text with none of these comes back as it was
// (no copy). Arabic is shaped once and kept until `trim_wrapped_lines`; the rest is written into
// one of a few strings kept between calls, valid until the eighth call after it. Every text the kit
// draws or measures goes through it (`text_at`, `text_size`, `label_at`, `label_stack`, `fit`), so
// the same words measure, wrap and draw alike; text drawn another way calls it first and draws with
// `put_text`.
const char* screen_text(const char* text);
std::string_view screen_text(std::string_view text);
// `shown` (one line, as `screen_text` answered it) with its glyphs in the order they are drawn from
// the left: Arabic runs turned round (core `visual_order_into`). The same view when there is none,
// else a string made once and kept until `trim_wrapped_lines`. For the drawer only: never wrap it
// or pass it here again.
std::string_view drawn_order(std::string_view shown);
// `AddText` of `shown` (as `screen_text` answered it) in `drawn_order`; wrapped at `wrap` wide when
// that is over 0, each line broken where `CalcTextSizeA` breaks it, then ordered on its own.
void put_text(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 colour,
              std::string_view shown, float wrap = 0.0f);
void text_at(const Kit& k, ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImVec4 colour,
             const char* text);
ImVec2 text_size(ImFont* font, float size, const char* text);
// `text` in the regular font wrapped at `wrap` wide: between words, and inside a word or an address
// longer than a line. The height it takes, and the same drawn from `at`.
float wrapped_height(const Kit& k, float wrap, float size, const char* text);
float wrapped_text(const Kit& k, ImDrawList* dl, ImVec2 at, float wrap, float size, ImVec4 ink,
                   const char* text);
// `text_size(...).x`, kept per font, size and words until the fonts are rebuilt (`forget_fonts`), for
// text measured every frame that seldom changes.
float text_width(ImFont* font, float size, const char* text);
// A label placed by its ink, never by its font's line box (which holds room for descenders: a
// word without them, "All" or a number, would sit high). Vertical: the capitals' band is centred
// on the slot's middle. Horizontal, by `align`: `Left` starts the pen at the slot's left edge,
// `Centre` centres the visible letters (the advance less the side bearings of the first and last
// letter), `Right` puts their right edge at the slot's right edge. Every text in a control goes
// through this; the icon audit leaves these labels out of its second frame and measures where they
// were (icon_audit.hpp).
// `slot` is the control's face (or a row's, or one line's box), in ImGui points.
LabelMetrics label_metrics(ImFont* font, float size, const char* text);
// The size `label_at` draws `size` at (under 40 pt a whole point), and the width of `text` at it:
// what is placed against the end of a label (an info button) or must hold it on one line measures
// with these, not `text_size`.
float label_size(float size);
float label_width(ImFont* font, float size, const char* text);
void label_at(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& slot,
              LabelAlign align, ImVec4 colour, const char* text);
// A wrapped line's height over its type size.
inline constexpr float kWrapLead = 1.2f;
// The height of `lines` wrapped lines of `size`, one under the other.
inline float lines_height(float size, std::size_t lines) {
    return static_cast<float>(lines) * size * kWrapLead;
}
// The same from the top of the first line's type to the foot of the last's: what a pill or a card
// pads round (0 for no lines).
inline float lines_ink_height(float size, std::size_t lines) {
    return lines == 0 ? 0.0f : lines_height(size, lines) - (kWrapLead - 1.0f) * size;
}
// One cache key for lines of `text` at (font, size) in a first line `first_w` and later lines
// `rest_w` wide; widths to an eighth of a pixel.
std::uint64_t lines_key(ImFont* font, float size, std::string_view text, float first_w,
                        float rest_w);
// `text` whole, on as many lines as it takes at `width` as `label_at` draws it, broken between
// words (inside one only where a word is wider than a line): for text that is never cut. `first_w`
// is the room of the first `narrow` lines, where they are narrower (a corner holds a button).
// Cached by (font, size, widths, text); the reference stays good until the next
// `trim_wrapped_lines` or `forget_fonts`.
const std::vector<std::string>& wrapped_lines(ImFont* font, float size, std::string_view text,
                                              float width, float first_w = 0.0f,
                                              std::size_t narrow = 1);
// How many lines `wrapped_lines` would answer, without wrapping (or allocating) words that take one
// line or two: for sizing many rows at once.
std::size_t wrapped_count(ImFont* font, float size, std::string_view text, float width,
                          float first_w = 0.0f, std::size_t narrow = 1);
// The widest of `lines` as `label_at` draws them.
float widest_line(ImFont* font, float size, const std::vector<std::string>& lines);
// Words for a box that cannot grow: one line at the largest whole size from `size` down to `floor`
// that holds them in `width`, else wrapped at `floor`. The caller says how many lines it has room
// for. Both sizes are in ImGui points, as is the answer's.
struct SteppedLines {
    float size = 0.0f;
    const std::vector<std::string>* lines = nullptr;
};
SteppedLines stepped_lines(ImFont* font, float size, float floor, std::string_view text,
                           float width);
// The widest word of `text` as `label_at` draws it at `size`: a width under it breaks that word.
float widest_word(ImFont* font, float size, std::string_view text);
// Words for a face `height` tall: at `size` where they take one line (drawn whatever the face's
// height) or lines that fit it; else at the largest whole size down to `floor` that holds them
// without breaking a word, or `floor` itself. Never smaller and never cut: a face its words do not
// fit at `floor` is a fault of its layout, which the log names once, and which a layout that can
// grow avoids by asking `floor_height` first.
SteppedLines face_lines(ImFont* font, float size, float floor, std::string_view text, float width,
                        float height);
// A label of a face: `text` in `box` as `label_at` places it, on more lines where it is too wide,
// in smaller type down to a caption where those are too tall (`face_lines`' rule). Nothing is cut
// and nothing is allocated once the words have been broken.
void face_label(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& box,
                LabelAlign align, ImVec4 colour, std::string_view text);
// Empties that cache, and the Arabic kept by `screen_text` and `drawn_order`, once they have grown
// large. Call it only while no reference from them is held.
void trim_wrapped_lines();
// `lines` as one block centred vertically in `slot`, each placed by `label_at`.
void label_lines(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& slot,
                 LabelAlign align, ImVec4 colour, const std::vector<std::string>& lines);
// The pen position `label_at` would draw at, for text drawn another way (a gradient's).
ImVec2 label_pen(ImFont* font, float size, const Box& slot, LabelAlign align, const char* text);
// Empties the caches keyed by a font's address (ink, capital band, fitted and wrapped lines,
// label metrics): a
// new UI's fonts may land at an address an old one had, and its text must be measured, and its
// glyphs baked, as a first run does. Called as the fonts are built (`add_ui_fonts`) and when the UI
// goes.
void forget_fonts();

} // namespace etude::app::ui
