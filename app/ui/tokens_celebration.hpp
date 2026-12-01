// SPDX-License-Identifier: GPL-3.0-or-later
// The new-medal celebration's sizes (`celebrate_tok`), in design points.
#pragma once

#include "tokens.hpp"

namespace etude::app::ui::celebrate_tok {

inline constexpr float kMiddleW = 380.0f; // the middle placement's words (grown by the popup rule)
inline constexpr float kCornerMaxW =
    320.0f; // the top-right placement at most; it is as wide as its words
inline constexpr float kMedal = 140.0f;      // the disc in the middle, at most
inline constexpr float kMedalMin = 72.0f;    // and at least, on a short window
inline constexpr float kCornerMedal = 60.0f; // the disc at the top right
inline constexpr float kGroupCell = 130.0f;  // a medal's column in a group, in the middle, at least
inline constexpr float kGroupMedal = 96.0f;  // a disc in a group, at most
inline constexpr float kGroupMedalMin = 40.0f; // and at least
inline constexpr float kRowMedal = 28.0f;      // the disc in a group's row at the top right
inline constexpr int kCornerRows = 6;          // a group's rows at the top right, at most
// The achievement's name and what it asks, under the big name; the wide sizes from a window 1366
// wide.
inline constexpr float kName = 19.0f;
inline constexpr float kNameWide = 24.0f;
inline constexpr float kRule = 18.0f;
inline constexpr float kRuleWide = 21.0f;
inline constexpr int kCornerRuleLines = 3;   // what it asks wraps to these before the corner widens
inline constexpr float kShineHalf = 0.42f;   // half the shine's width, in disc radii
inline constexpr float kWideGrow = 1.25f;    // a medal, from a window 1366 wide
inline constexpr float kWideCellGrow = 1.4f; // and a group's column
inline constexpr float kShadow = 0.93f;      // how dark the soft shadow behind medal and words is
inline constexpr float kCornerRound = 28.0f; // its corners at the top right
inline constexpr float kCornerFeather = 44.0f; // and how far it fades out
inline constexpr float kMiddleRound = 96.0f;   // the same in the middle, where it is larger
inline constexpr float kMiddleFeather = 96.0f;
inline constexpr float kTextGlow = 0.07f; // a word's glow, in its type size

} // namespace etude::app::ui::celebrate_tok
