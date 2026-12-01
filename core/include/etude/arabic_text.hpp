// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace etude {

// Arabic, and the Persian and Urdu letters that have ready-made shapes, for a drawer that puts one
// glyph beside the next from the left. Two steps, both for text on its way to the screen only:
//
// 1. Shaping, in reading order: each letter becomes the Unicode presentation form for its place in
//    its word, and lam with a following alef one ligature. Measure and break lines on this text.
// 2. Visual order, one line at a time, just before it is drawn: the right-to-left runs are turned
//    round. A line is read from the side its first letter says (the Unicode default). Parts set
//    apart by " · " are fields of their own: each is ordered alone, and they keep their places.

// Whether `text` holds an Arabic letter that is not shaped yet. No allocation. False for shaped
// text, so shaping twice is harmless.
bool needs_arabic_shaping(std::string_view text);
// `text` with its Arabic letters shaped, written into `out` (cleared first). The invisible joiners
// and direction marks are used and dropped: a font would draw them as missing letters.
void shape_arabic_into(std::string_view text, std::string& out);

// Whether `text` holds an Arabic letter, shaped or not. No allocation.
bool has_right_to_left(std::string_view text);
// Whether the end of `line` as written stands at its left edge: it is read from the right and its
// last letter is Arabic. No allocation.
bool ends_at_left(std::string_view line);
// `line` (one line, shaped) with its glyphs in the order they stand from the left, written into
// `out` (cleared first). Not harmless twice: for the text handed to the drawer, and only that.
void visual_order_into(std::string_view line, std::string& out);

} // namespace etude
