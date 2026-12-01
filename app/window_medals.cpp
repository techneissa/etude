// SPDX-License-Identifier: GPL-3.0-or-later
// New medals: what a run, a drill, an Ear session or a practice list earned is shown once nothing
// is being played any more, never in the middle of it.
#include "window_state.hpp"

#include "etude/medal_unlock.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace etude::app {
namespace {

// Quiet for this long after the last key, run or answer before a medal comes.
constexpr std::int64_t kMedalQuietNs = 1'000'000'000;

} // namespace

void WindowBase::note_medal_play(std::int64_t at_utc_ms) {
    medals_since_ms = medals_since_ms == 0 ? at_utc_ms : std::min(medals_since_ms, at_utc_ms);
    medals_ready_ns = midi_clock_ns() + kMedalQuietNs;
}

void WindowState::update_medals(std::int64_t now) {
    const std::int64_t profile = history.active_profile();
    if (profile != medals_profile) { // another player: what waited was not theirs
        medals_profile = profile;
        medals_since_ms = 0;
        medals_waiting.clear();
        ui.close_celebration();
    }
    for (const NewMedalsAnswer& answer : history.take_new_medals()) {
        if (answer.profile_id == profile) {
            etude::merge_new_medals(medals_waiting, answer.medals);
        }
    }
    const bool song_going = songs.playing() || songs.counting_down();
    if (ui.celebrating()) {
        // Playing takes it away at once; what was not seen yet waits for the next quiet.
        if (song_going || last_activity_ns > medals_shown_ns) {
            etude::merge_new_medals(medals_waiting, ui.close_celebration());
        }
        return;
    }
    const etude::RunPhase list = shown_run().phase();
    const bool busy = song_going || list == etude::RunPhase::Playing ||
                      list == etude::RunPhase::CheckIn || sections.view().plan_running ||
                      ui.ear_open() || replay.viewing() || device_check.open() ||
                      crash.view() != nullptr || whats_new_up;
    if (busy || session.keys.held_count() > 0 || now < medals_ready_ns ||
        now - last_activity_ns < kMedalQuietNs) {
        return;
    }
    if (medals_since_ms != 0) {
        library_view.request_new_medals(model.app.daily_goal_minutes, medals_since_ms);
        medals_since_ms = 0;
        return;
    }
    if (!medals_waiting.empty()) {
        ui.celebrate(medals_waiting, {model.app.medal_corner,
                                      model.app.medal_animation && !model.look.reduced_effects,
                                      -1.0f, static_cast<float>(model.app.medal_close_s)});
        medals_waiting.clear();
        medals_shown_ns = now;
    }
}

bool WindowState::medal_key(const SDL_KeyboardEvent& key) {
    if (!ui.celebrating()) {
        return false;
    }
    if (!key.repeat && (key.scancode == SDL_SCANCODE_SPACE || key.scancode == SDL_SCANCODE_RETURN ||
                        key.scancode == SDL_SCANCODE_KP_ENTER)) {
        ui.tap_celebration();
    }
    return true;
}

void WindowState::show_medal_demo() {
    if (opt.medal_demo.empty() || frame_index != 8) {
        return;
    }
    // One achievement a tier, so the shots show different medals.
    constexpr std::array<etude::Achievement, etude::kTierCount> kShown{
        etude::Achievement::Runs,     etude::Achievement::Minutes,
        etude::Achievement::Sharp,    etude::Achievement::Explorer,
        etude::Achievement::Streak,   etude::Achievement::Repertoire,
        etude::Achievement::Mastered, etude::Achievement::SteadyHands};
    std::vector<etude::NewMedal> medals;
    for (const char c : opt.medal_demo) {
        if (c >= '1' && c <= '8') {
            medals.push_back({kShown[static_cast<std::size_t>(c - '1')], c - '0'});
        }
    }
    ui.celebrate(medals,
                 {opt.medal_corner || model.app.medal_corner,
                  !opt.medal_still && model.app.medal_animation && !model.look.reduced_effects,
                  opt.medal_at_ms < 0 ? -1.0f : static_cast<float>(opt.medal_at_ms) / 1000.0f,
                  static_cast<float>(model.app.medal_close_s)});
}

} // namespace etude::app
