// SPDX-License-Identifier: GPL-3.0-or-later
// How a newly earned medal is shown (medal_celebration.hpp).
#pragma once

namespace etude::app::ui {

struct CelebrationStyle {
    bool corner = false;        // at the top right, else in the middle
    bool animate = true;        // false: the medal stands still
    float frozen_s = -1.0f;     // developer: hold the moment here (--medal-at)
    float close_after_s = 0.0f; // closes by itself this long after the motion; 0: on a tap
};

} // namespace etude::app::ui
