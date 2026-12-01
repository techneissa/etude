// SPDX-License-Identifier: GPL-3.0-or-later
// The fonts of the UI, added to Dear ImGui's atlas when the Ui is made: Atkinson Hyperlegible regular and
// bold, each with the icon font, the music font's flat and sharp signs and the script font (Greek,
// Cyrillic, Japanese) merged in, and the music font alone for the title medals' notes and clef.
#pragma once

#include "kit_core.hpp"

namespace etude::app::ui {

// Adds the fonts to the current ImGui context and names them in `kit` (regular, bold, music), and
// keeps the glyph atlas within the textures `kit.renderer` takes.
void add_ui_fonts(Kit& kit);

} // namespace etude::app::ui
