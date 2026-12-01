// SPDX-License-Identifier: GPL-3.0-or-later
// "Recently earned", the row at the top of the Medals page: the medals of the last seven days,
// newest first, each with its tier, name, what it was for and when. One row that scrolls sideways;
// nothing in it is pressed. A medal reached since the page's last visit reads "New" for this visit.
#pragma once

#include "chip_strip.hpp"
#include "face_layout.hpp"
#include "kit_core.hpp"

#include "etude/progress_view.hpp"
#include "etude/session_state.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace etude::app::ui {

class MedalRecent {
  public:
    // Once a frame the Medals page shows `view`, before the others. A frame that follows one
    // without it starts a visit; once the view has the recent medals, what was new is judged by
    // `app.medals_seen`, which then takes the tiers held now.
    void update(const etude::ProgressView& view, etude::AppSettings& app);
    // The row's height in a body `width` wide, with the gap under it; 0 with nothing recent.
    float height(const Kit& k, float width) const;
    // Draws it from the top of `area`, inside `clip`. `up_down_wheel`: the page does not scroll, so
    // the wheel moves the row.
    void draw(Kit& k, const Box& area, const Box& clip, bool up_down_wheel);

  private:
    struct Card {
        std::string title; // "Gold \xC2\xB7 Streak"
        std::string brief; // "30 days in a row"
        std::string when;  // "Today", "3 days ago"
        std::string dated; // `when` with the dot before "New"
        bool fresh = false;
        etude::Achievement achievement = etude::Achievement::Streak;
        int tier = 1;
    };
    void refresh();

    std::vector<Card> cards_;
    std::vector<etude::RecentMedal> medals_; // what `cards_` was built from
    std::int32_t today_ = 0;
    std::string seen_;     // the setting as this visit found it
    std::string seen_now_; // the tiers of `held_`, as the setting keeps them
    etude::MedalSet held_;
    std::int64_t profile_ = 0;
    int frame_ = -2;
    bool started_ = false; // this visit has read the setting
    ChipStrip strip_;
};

} // namespace etude::app::ui
