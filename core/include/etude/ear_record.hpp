// SPDX-License-Identifier: GPL-3.0-or-later
// The Ear card's answers as the practice history keeps them, and what they add up to: the streak,
// the best streak and the counts the Ear medals read (medal_eval.hpp). Pure.
#pragma once

#include "etude/session_state.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace etude {

inline constexpr std::size_t kEarModeCount = 4; // LearnEarMode: Note, up, down, Chord

// One answer to one question.
struct EarAnswer {
    std::int64_t at_utc_ms = 0; // when it was given; with the profile, the answer's identity
    LearnEarMode mode = LearnEarMode::Note;
    bool correct = false;
    bool hinted = false; // a hint was shown before the answer

    friend bool operator==(const EarAnswer&, const EarAnswer&) = default;
};

// A profile's answers added up, in the order they were saved.
struct EarTally {
    // Right answers in a row without a hint, as the card counts them: a hinted right answer
    // neither adds nor breaks it, a wrong one breaks it.
    int streak = 0;
    int best = 0;
    std::int64_t right = 0;                                  // right answers, hinted ones too
    std::array<std::int64_t, kEarModeCount> right_in_mode{}; // by LearnEarMode, hinted ones too
    std::int64_t chords = 0;                                 // chords found without a hint

    void add(const EarAnswer& a) {
        if (!a.correct) {
            streak = 0;
            return;
        }
        ++right;
        ++right_in_mode[std::min(static_cast<std::size_t>(a.mode), kEarModeCount - 1)];
        if (!a.hinted) {
            best = std::max(best, ++streak);
            chords += a.mode == LearnEarMode::Chord ? 1 : 0;
        }
    }

    friend bool operator==(const EarTally&, const EarTally&) = default;
};

} // namespace etude
