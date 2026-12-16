// SPDX-License-Identifier: GPL-3.0-or-later
// The card that asks before Close Etude closes the app: "Close Etude?", a line about the playing
// that stops only while a song or a recording is on, and Cancel and Close Etude (the destructive
// colour). It dims the screen under it; a tap on the dimmed screen is Cancel.
#pragma once

#include "kit_core.hpp"

namespace etude::app::ui {

enum class CloseChoice { None, Cancel, Close };

// Draws the card centred in the window and returns what was tapped. `playing`: a song or a
// recording is on.
CloseChoice close_confirm(Kit& k, bool playing);

} // namespace etude::app::ui
