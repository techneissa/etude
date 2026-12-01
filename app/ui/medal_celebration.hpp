// SPDX-License-Identifier: GPL-3.0-or-later
// The moment a medal tier is earned: the medal of the wall's own atlas appearing under a shine
// (medal_celebration_motion.hpp), floating with its words in the middle of the screen or smaller at
// the top right. Up to three show one after another, more show together, each with a few words of
// what it was for and a way to the Medals page ("See all in Medals"). A tap skips to the end of
// the moment, the next one goes on, and so does the time to close once the motion has ended. It
// draws only while it is up, and a frame allocates nothing.
#pragma once

#include "celebration_style.hpp"
#include "face_layout.hpp"
#include "kit_core.hpp"
#include "medal_celebration_motion.hpp"
#include "medal_celebration_paint.hpp"

#include "etude/medal_unlock.hpp"

#include <span>
#include <string>
#include <utility>
#include <vector>

namespace etude::app::ui {

inline constexpr std::size_t kCelebrationOneByOne = 3; // more than this stand together

class MedalCelebration {
  public:
    // `medals` lowest tier first, as core gives them.
    void show(std::span<const etude::NewMedal> medals, const CelebrationStyle& style);
    bool up() const { return !medals_.empty(); }
    bool moving() const; // something moves: keep drawing
    void tap();          // to the end of the moment, then on to the next medal or away
    // Takes it away at once and returns the medals the player has not seen yet.
    std::vector<etude::NewMedal> close();
    // "See all in Medals" was tapped (once): the moment is over and the Medals page is asked for.
    bool take_see_all() { return std::exchange(see_all_, false); }
    // Draws it over everything, and closes it when its time is over. `top` is where the top row and
    // any bar under it end; `names_end` where the strip of chord names ends (0 where none shows), and `keys_top`
    // where the keyboard starts (the screen's height where none shows): the soft darkening stays
    // off the keys.
    void draw(Kit& k, ImVec2 display, float top, float names_end, float keys_top);

  private:
    bool grouped() const { return medals_.size() > kCelebrationOneByOne; }
    const etude::NewMedal& lead() const; // whose tier times the moment
    CelebrationPose pose() const;
    // Counts the time the finished moment has stood, on the frame's clock; true once it is over.
    bool time_up(double now_s);
    void restart(); // a new moment: neither the motion nor the time to close has run
    void words();
    void draw_medal(const Kit& k, ImDrawList* dl, const etude::NewMedal& m, ImVec2 centre, float d,
                    bool large) const;
    // The soft shadow behind a placement's `content`, kept off the keys where the content ends
    // above them.
    void shadow(const Kit& k, ImDrawList* dl, const Box& content, float keys_top,
                bool corner) const;
    void draw_middle(Kit& k, ImDrawList* dl, ImVec2 display, float top, float names_end,
                     float keys_top);
    // `ceiling` is where the bars and the chord names end: no word of a group stands above it.
    void draw_middle_group(Kit& k, ImDrawList* dl, ImVec2 display, float ceiling, float keys_top);
    void draw_corner(Kit& k, ImDrawList* dl, ImVec2 display, float top);
    void draw_corner_group(Kit& k, ImDrawList* dl, ImVec2 display, float top, float keys_top);
    // The "See all in Medals" pill's width at this window.
    float see_all_width(const Kit& k, const CelebrationType& type) const;
    // The pill in `hit`, its own touch target; the tap anywhere keeps a dead gap off it.
    void draw_see_all(Kit& k, ImDrawList* dl, const CelebrationType& type, const Box& hit);

    std::vector<etude::NewMedal> medals_;
    CelebrationStyle style_;
    std::size_t at_ = 0;
    float t_ = 0.0f;
    double stood_s_ = 0.0;
    double counted_at_s_ = -1.0; // the frame last counted; negative: not counting
    // The words of what shows, built when it changes.
    std::string rule_;
    std::string count_; // "2 of 3", empty with one
    std::string head_;  // "5 new medals"
    std::vector<std::string> briefs_; // what each medal was for, in a few words (a group's)
    Box see_all_hit_{};               // the pill's hit area this frame; empty where none shows
    bool see_all_ = false;
};

} // namespace etude::app::ui
